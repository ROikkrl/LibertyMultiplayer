"""Build the standalone Windows x64 Free Roam launcher with PyInstaller."""

import argparse
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


PORT = Path(__file__).resolve().parents[1]
ROOT = PORT.parent


def build(binary, loader, loader_license, redistributable, output):
    if sys.platform != "win32" or struct.calcsize("P") != 8:
        raise ValueError("Run the launcher build with 64-bit Python on Windows.")

    output = output.resolve()
    with tempfile.TemporaryDirectory(prefix="liberty-ce-build-") as temporary:
        staging = Path(temporary)
        bundle = staging / "ce_bundle"
        (bundle / "game").mkdir(parents=True)
        (bundle / "licenses").mkdir()
        sources = {
            "game/IVMP.CE.asi": binary / "Client.Core.dll",
            "game/Network.Core.dll": binary / "Network.Core.dll",
            "game/bass.dll": binary / "bass.dll",
            "game/dinput8.dll": loader,
            "licenses/LICENSE": PORT / "LICENSE",
            "licenses/UPSTREAM-COPYRIGHT": PORT / "UPSTREAM-COPYRIGHT",
            "licenses/Ultimate-ASI-Loader-LICENSE.txt": loader_license,
            "vc_redist.x86.exe": redistributable,
        }
        for name, path in sources.items():
            shutil.copy2(path, bundle / name)
        subprocess.run([
            sys.executable, "-m", "PyInstaller", "--onefile", "--windowed", "--noconfirm", "--noupx",
            "--name", "LibertyMultiplayer-IVMP-CE-Launcher-Windows-x64",
            "--distpath", str(output), "--workpath", str(staging / "build"), "--specpath", str(staging),
            "--paths", str(ROOT), "--exclude-module", "niko_assets",
            "--add-data", f"{bundle}:ce_bundle", str(PORT / "launcher.py"),
        ], cwd=ROOT, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, help="Win32 IV:MP Binary directory")
    parser.add_argument("--loader", type=Path, required=True, help="32-bit Ultimate ASI Loader dinput8.dll")
    parser.add_argument("--loader-license", type=Path, required=True)
    parser.add_argument("--vc-redist", type=Path, required=True, help="Microsoft vc_redist.x86.exe")
    parser.add_argument("--output", type=Path, default=ROOT / "outputs")
    args = parser.parse_args()
    try:
        build(args.binary, args.loader, args.loader_license, args.vc_redist, args.output)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{error}\n")
