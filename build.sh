#!/bin/sh
# Builds TapuEdge.exe on any system: pip install ziglang, then run this file.
Z="python3 -m ziglang"; $Z rc app.rc app.res 2>&1 && $Z c++ -target x86_64-windows-gnu -std=c++17 -O2 -s -fno-exceptions -fno-rtti -municode -Wl,--subsystem,windows -Wall -Wno-missing-braces -o TapuEdge.exe main.cpp app.res -lgdiplus -lhid -lcomctl32 -lole32 -loleaut32 -lgdi32 -luser32 -lshell32 -ladvapi32
