#!/usr/bin/env bash
set -euo pipefail

port=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
checkout=${1:-"$port/../work/ivmp-ce-ubuntu"}
destination=${2:-"$checkout/FreeRoam-Ubuntu22.04"}
jobs=${JOBS:-$(nproc)}

python3 "$port/tools/prepare.py" "$checkout"

# Keep the layout of the IV:MP structures that the Windows x86 client sends.
flags="-m32 -fPIC -c -D_SERVER"
cxx="$flags -O1 -std=gnu++14 -fpermissive"
linux="$cxx -D_LINUX -I../../Shared -I."
make -C "$checkout/Vendor/sqlite" -j "$jobs" CFLAGS="$flags"
make -C "$checkout/Vendor/tinyxml" -j "$jobs" CFLAGS="$cxx"
make -C "$checkout/Vendor/Squirrel" sq32 DEFS="-fPIC -std=gnu++14"
make -C "$checkout/Server/Core" -j "$jobs" \
    CFLAGS="$linux -I../../Vendor -I../../Vendor/Squirrel -I../../Vendor/libcurl"
make -C "$checkout/Server/Launcher" -j "$jobs" CFLAGS="$linux"
make -C "$checkout/Network/Core" -j "$jobs" \
    CFLAGS="$linux -I./RakNet -I../../Shared/Network"

python3 "$port/tools/stage_server.py" "$checkout/Binary" "$destination" --platform linux
