# Tapu Edge

**The edges of your touchpad become controls.** One small program for Windows and Mac. Its first name was Kinara.

![Tapu Edge demo](docs/demo.gif)

[Watch the demo with sound](docs/demo.mp4)

## Download

**Windows:** Get [Tapu-Edge-Setup.exe](release/Tapu-Edge-Setup.exe) and open it. It does not need administrator rights. If you do not want to install, get [Tapu-Edge.zip](release/Tapu-Edge.zip). The program is not signed, so Windows can show a warning.

**Mac** (macOS 13 or newer, Apple chip and Intel): get [Tapu-Edge-Mac.zip](release/Tapu-Edge-Mac.zip) and follow "Read me first" in it. The Mac version is new. It was tested on real Macs, but not yet with a real trackpad.

If you have Kinara, Tapu Edge closes it and keeps your settings.

You need Windows 10 or 11 and a **precision touchpad**. To check, open Settings, Bluetooth & devices, Touchpad.

## Use it

Hold the `` ` `` key (below Esc) and slide one finger along an edge.

| Edge | Default |
| --- | --- |
| Right | Volume |
| Left | Screen brightness |
| Bottom | Position in a video or song |
| Top | Browser tabs |
| Top right corner, double-tap | Mute |
| Top left corner, double-tap | Open [Tapu](https://github.com/Nishan0879/tapu) |

- Hold Shift for fine control.
- A quick tap on `` ` `` still types the character.
- An edge can also zoom or switch desktops. A corner can also play or pause, take a screenshot or show the desktop.
- Slides show at the edge of the screen. If you use Tapu, you can show them in its island instead.
- You can change every edge and corner, the edge width and the speed, or turn off the trigger key.

## Updates (Windows, from version 0.4.0)

Tapu Edge asks GitHub for the newest version number 20 seconds after it starts and then every 12 hours. If there is a new version, it tells you. It downloads and installs it only after you click "Update". Before it runs the file, it compares the SHA-256 in `release/latest.txt`. This is the only thing it uses the internet for. To stop it, right-click the icon near the clock and clear "Tell me about new versions".

If you have version 0.3.1 or older, get the installer one more time. The copy from the zip file opens the download page.

## How it works

Tapu Edge reads finger positions from the touchpad with Windows Raw Input. `gesture.h` decides if a touch is a slide on an edge. A mouse hook holds the pointer still during a slide, and a keyboard hook finds the trigger key. It does not save or send key presses.

## Build it

On any system with Python:

```
pip install ziglang
sh build.sh
```

If [NSIS](https://nsis.sourceforge.io) is there, `build.sh` also makes the installer and `latest.txt`.

`test.cpp` tests the finger logic and `hidtest.cpp` tests the touchpad decoder.

## Status

Windows 0.4.0 and Mac 0.3.1, early releases. The finger logic, the decoder and the windows were tested automatically. More testing on real laptops is needed. If an edge does not work, click "Copy details" in the window and paste the text in an issue.

## Credit

The idea comes from [Brink](https://chatgate.ai/post/brink), a Mac app. Tapu Edge is a separate project with its own code and design.

## License

MIT
