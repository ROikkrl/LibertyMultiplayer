import configparser
import uuid
import hashlib
import os
import shutil
import struct
import subprocess
import tempfile
import urllib.request
from pathlib import Path

from installer import ensure_game_closed, install_files, locate_game, run_redistributable


DX_URL = ("https://download.microsoft.com/download/8/4/a/"
          "84a35bf1-dafe-4ae8-82af-ad2ae20b6b14/directx_Jun2010_redist.exe")
DX_SHA256 = "053f76dcbb28802e23341b6a787e3b0791c0fa5c8d4d011b1044172dbf89c73b"
X86 = 0x14c


def pe_machine(path):
    with path.open("rb") as binary:
        header = binary.read(64)
        if len(header) != 64 or header[:2] != b"MZ":
            return None
        binary.seek(struct.unpack_from("<I", header, 60)[0])
        signature = binary.read(6)
    if len(signature) == 6 and signature[:4] == b"PE\0\0":
        return struct.unpack_from("<H", signature, 4)[0]


def connection(host, port, nickname, key):
    host, nickname = host.strip(), nickname.strip()
    if not host or not nickname or any(
        character in value for value in (host, nickname, key) for character in '\0\r\n"'
    ):
        raise ValueError("Укажи адрес сервера и ник. Кавычки и переносы строк в полях недопустимы.")
    host = host.encode("idna").decode("ascii")
    if len(host) > 253 or any(not part or not all(c.isalnum() or c == "-" for c in part)
                             for part in host.rstrip(".").split(".")):
        raise ValueError("Введи IPv4-адрес или имя сервера.")
    if not port.isascii() or not port.isdecimal() or len(port) > 5 or not 1 <= int(port) <= 65535:
        raise ValueError("Порт должен быть числом от 1 до 65535.")
    if len(nickname.encode("utf-8")) > 18 or len(key.encode("utf-8")) > 127:
        raise ValueError("Ник слишком длинный (до 18 байт UTF-8) или пароль длиннее 127 байт.")
    return host, int(port), nickname, key


def ensure_directx(game, staging):
    system = Path(os.environ["SystemRoot"]) / "SysWOW64"
    dll = "d3dx9_38.dll"
    if (game / dll).is_file() and pe_machine(game / dll) != X86:
        raise ValueError("В папке GTA IV находится d3dx9_38.dll другой разрядности.")
    if any(path.is_file() and pe_machine(path) == X86 for path in (game / dll, system / dll)):
        return

    installer = staging / "directx_Jun2010_redist.exe"
    with urllib.request.urlopen(DX_URL, timeout=30) as response, installer.open("wb") as output:
        shutil.copyfileobj(response, output)
    with installer.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != DX_SHA256:
            raise ValueError("Контрольная сумма установщика Microsoft DirectX не совпала.")
    directx = staging / "directx"
    directx.mkdir()
    subprocess.run([str(installer), "/Q", "/C", "/T:" + str(directx)], check=True)
    result = run_redistributable(directx / "DXSETUP.exe", "/silent")
    if not (system / dll).is_file():
        raise ValueError(f"Microsoft DirectX не установил d3dx9_38.dll. Код установщика: {result.returncode}.")


def install(selected, bundle, options):
    game = locate_game(selected)
    ensure_game_closed()
    if pe_machine(game / "GTAIV.exe") != X86:
        raise ValueError("Эта сборка рассчитана на 32-битный GTAIV.exe из Steam Complete Edition.")
    host, port, nickname, password = options
    required = ("IVMP.CE.asi", "Network.Core.dll", "bass.dll", "dinput8.dll")
    files = {name: bundle / "game" / name for name in required}
    if any(not path.is_file() or pe_machine(path) != X86 for path in files.values()):
        raise ValueError("В лаунчере отсутствует полный комплект файлов Free Roam x86.")
    existing_loader = game / "dinput8.dll"
    if existing_loader.is_file() and pe_machine(existing_loader) == X86:
        del files["dinput8.dll"]
    for notice in ("LICENSE", "UPSTREAM-COPYRIGHT", "Ultimate-ASI-Loader-LICENSE.txt"):
        files["LibertyMultiplayer-CE-licenses/" + notice] = bundle / "licenses" / notice
    # Migrate our old script and the temporary ASI name used in earlier tests.
    for legacy in ("scripts/LibertyFriends.net.dll", "000_IVMP_CE_Core.asi"):
        if (game / legacy).is_file():
            files[legacy] = None

    with tempfile.TemporaryDirectory(prefix="liberty-ce-") as temporary:
        staging = Path(temporary)
        ensure_directx(game, staging)
        settings = staging / "ivmp-ce.ini"
        settings.write_text(
            f'[session]\nhost={host}\nport={port}\nnickname={nickname}\npassword="{password}"\n'
            "auto_connect=0\nrender_peers=1\nrender_vehicles=1\nserver_spawn=0\n",
            encoding="utf-16",
        )
        files[settings.name] = settings
        ensure_game_closed()
        return install_files(game, bundle, files)


def request_connection(selected, options, enabled):
    game = locate_game(selected)
    if not (game / "IVMP.CE.asi").is_file() or not (game / "Network.Core.dll").is_file():
        raise ValueError("Сначала установи мод в выбранную папку GTA IV.")
    host, port, nickname, password = options
    path = game / "ivmp-ce.ini"
    settings = configparser.ConfigParser(interpolation=None)
    if path.exists():
        raw = path.read_bytes()
        settings.read_string(raw.decode("utf-16" if raw.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig"))
    if not settings.has_section("session"):
        settings.add_section("session")
    settings["session"].update(host=host, port=str(port), nickname=nickname,
                               password='"' + password + '"', auto_connect=str(int(enabled)),
                               request=uuid.uuid4().hex)
    for key in ("render_peers", "render_vehicles"):
        settings["session"].setdefault(key, "1")
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-16", dir=game, delete=False) as output:
        temporary = Path(output.name)
        settings.write(output, space_around_delimiters=False)
    try:
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)
    return game
