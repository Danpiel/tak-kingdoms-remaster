#!/usr/bin/env bash
# build.sh: the renderer (32-bit, like the game), the launcher and the key library of the texture tools -> build/
# Needs the packages of requirements.txt; the compiler is Zig from the package ziglang. PYTHON=... chooses another Python.
set -e; cd "$(dirname "$0")"; Z="${PYTHON:-python} -m ziglang"; mkdir -p build
$Z rc -- src/glide3x.rc build/glide3x.res
$Z c++ -target x86-windows-gnu -O2 -fno-omit-frame-pointer -std=c++17 -shared -fno-exceptions -fno-rtti -fno-sanitize=undefined -Wno-everything src/glide3x.cpp src/glide3x.def build/glide3x.res -o build/glide3x.dll -luser32 -lwinmm -lgdi32 -ldxguid -s
$Z rc -- src/launcher.rc build/launcher.res
$Z c++ -target x86_64-windows-gnu -O2 -std=c++17 -static -municode -fno-exceptions -fno-rtti -Wno-everything src/launcher.cpp build/launcher.res -o "build/TAK Remaster.exe" -lgdiplus -lole32 -luser32 -lgdi32 -lshell32 -ladvapi32 -lwinhttp -Wl,--subsystem,windows -s
$Z cc -target x86_64-windows-gnu -O2 -shared src/hash64.c -o build/hash64.dll -s
ls -la build
