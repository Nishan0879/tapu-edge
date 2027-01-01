#!/bin/sh
# Makes release/Tapu-Edge-Mac.zip on a Mac with the Xcode command line tools. One app for Apple chips and Intel.
set -e
cd "$(dirname "$0")/.."
A="build/Tapu Edge.app/Contents"; rm -rf build; mkdir -p "$A/MacOS" "$A/Resources" build/i.iconset release
clang++ -std=c++17 -fobjc-arc -O2 -Wall -Wno-deprecated-declarations -arch arm64 -arch x86_64 -mmacosx-version-min=13.0 -framework Cocoa -framework Carbon -framework CoreAudio -framework AudioToolbox -framework ServiceManagement -framework QuartzCore -o "$A/MacOS/TapuEdge" mac/main.mm
cp mac/Info.plist "$A/Info.plist"
for s in 16 32 128 256 512; do sips -z $s $s tapu-edge.png --out build/i.iconset/icon_${s}x$s.png >/dev/null; sips -z $((s*2)) $((s*2)) tapu-edge.png --out build/i.iconset/icon_${s}x$s@2x.png >/dev/null; done
iconutil -c icns build/i.iconset -o "$A/Resources/icon.icns"
# The signature is ad hoc (no Apple account), so macOS asks each user to allow the app one time.
codesign --force --sign - "build/Tapu Edge.app"
cp "mac/Read me first.txt" build/; rm -f release/Tapu-Edge-Mac.zip
(cd build && zip -qry -9 ../release/Tapu-Edge-Mac.zip "Tapu Edge.app" "Read me first.txt")
