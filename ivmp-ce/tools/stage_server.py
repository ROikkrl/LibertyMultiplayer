"""Stage the standalone IV:MP Free Roam server from a Windows build."""

import argparse
import shutil
import xml.etree.ElementTree as ET
from pathlib import Path
from tempfile import NamedTemporaryFile


PORT = Path(__file__).resolve().parents[1]


def update_settings(settings):
    if not settings.exists():
        shutil.copy2(PORT / "server/settings.xml", settings)
        return

    parser = ET.XMLParser(target=ET.TreeBuilder(insert_comments=True))
    config = ET.parse(settings, parser=parser)
    root = config.getroot()
    if root.tag != "settings":
        raise ValueError(f"Expected an IV:MP settings document: {settings}")
    resources = [entry for entry in root
                 if entry.tag in ("script", "clientscript", "clientresource", "module")]
    if len(resources) == 1 and resources[0].tag == "script" and resources[0].text == "freeroam.nut":
        return
    for entry in resources:
        root.remove(entry)
    ET.SubElement(root, "script").text = "freeroam.nut"
    ET.indent(config)
    with NamedTemporaryFile(dir=settings.parent, delete=False) as staged_settings:
        temporary = Path(staged_settings.name)
    try:
        config.write(temporary, encoding="utf-8")
        temporary.replace(settings)
    finally:
        temporary.unlink(missing_ok=True)


def stage(binary, destination, configuration, platform="windows"):
    suffix = ".Debug" if configuration == "Debug" else ""
    if platform == "linux":
        if configuration != "Release":
            raise ValueError("The Linux build produces Release binaries.")
        binaries = [binary / name for name in ("ivmp-svr", "Server.Core.so", "Network.Core.so")]
    else:
        binaries = [binary / f"ivmp-svr{suffix}.exe",
                    binary / f"Server.Core{suffix}.dll",
                    binary / f"Network.Core{suffix}.dll"]
    for path in binaries:
        if not path.is_file():
            raise FileNotFoundError(f"Missing server build output: {path}")

    if destination == binary or destination in binary.parents:
        raise ValueError("Use a separate directory for the Free Roam server.")

    scripts = destination / "scripts"
    scripts.mkdir(parents=True, exist_ok=True)
    update_settings(destination / "settings.xml")
    for path in (*binaries, PORT / "LICENSE", PORT / "UPSTREAM-COPYRIGHT"):
        shutil.copy2(path, destination / path.name)
    shutil.copy2(PORT / "server/freeroam.nut", scripts / "freeroam.nut")

    print(f"Free Roam server: {destination / binaries[0].name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, help="IV:MP build's Binary directory")
    parser.add_argument("destination", type=Path, help="Separate Free Roam server directory")
    parser.add_argument("--configuration", choices=("Release", "Debug"), default="Release")
    parser.add_argument("--platform", choices=("windows", "linux"), default="windows")
    args = parser.parse_args()
    try:
        stage(args.binary.resolve(), args.destination.resolve(), args.configuration, args.platform)
    except (OSError, ValueError, ET.ParseError) as error:
        parser.exit(1, f"{error}\n")
