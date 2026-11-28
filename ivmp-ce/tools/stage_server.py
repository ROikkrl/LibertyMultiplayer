"""Stage the standalone IV:MP Free Roam server from a Windows build."""

import argparse
import shutil
from pathlib import Path


PORT = Path(__file__).resolve().parents[1]


def stage(binary, destination, configuration):
    suffix = ".Debug" if configuration == "Debug" else ""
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
    for path in (*binaries, PORT / "LICENSE", PORT / "UPSTREAM-COPYRIGHT"):
        shutil.copy2(path, destination / path.name)
    shutil.copy2(PORT / "server/freeroam.nut", scripts / "freeroam.nut")

    settings = destination / "settings.xml"
    if not settings.exists():
        shutil.copy2(PORT / "server/settings.xml", settings)
    print(f"Free Roam server: {destination / binaries[0].name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, help="IV:MP build's Binary directory")
    parser.add_argument("destination", type=Path, help="Separate Free Roam server directory")
    parser.add_argument("--configuration", choices=("Release", "Debug"), default="Release")
    args = parser.parse_args()
    try:
        stage(args.binary.resolve(), args.destination.resolve(), args.configuration)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
