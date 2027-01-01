#!/bin/sh
# Builds TapuEdge.exe on any system: pip install ziglang, then run this file.
# Makes the installer too if NSIS (makensis) is there. EXTRA gives more compiler options.
V=$(sed -n 's/^#define EDGE_VER "\(.*\)"/\1/p' version.h)
Z="python3 -m ziglang"; $Z rc app.rc app.res 2>&1 && $Z c++ -target x86_64-windows-gnu -std=c++17 -O2 -s -fno-exceptions -fno-rtti -municode -Wl,--subsystem,windows -Wall -Wno-missing-braces $EXTRA -o TapuEdge.exe main.cpp app.res -lgdiplus -lhid -lcomctl32 -lole32 -loleaut32 -lgdi32 -luser32 -lshell32 -ladvapi32 -lwinhttp -lbcrypt || exit 1
if command -v "${NSIS:-makensis}" >/dev/null; then "${NSIS:-makensis}" -V2 -DVER="$V" installer.nsi && echo "$V" > latest.txt && { sha256sum Tapu-Edge-Setup.exe 2>/dev/null || shasum -a 256 Tapu-Edge-Setup.exe; } | cut -c1-64 >> latest.txt && cat latest.txt; fi
