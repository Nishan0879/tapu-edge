# Kinara

**The edges of your touchpad become controls.** Kinara (किनारा) means "edge" in Nepali. One small Windows program, no installer, no internet use.

![Kinara demo](docs/demo.gif)

[Watch the demo with sound](docs/demo.mp4)

## Download

Get [Kinara-Windows.zip](release/Kinara-Windows.zip), extract it and start `Kinara.exe`. The program is not signed, so Windows can show a warning.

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

- Hold Shift for fine control.
- A quick tap on `` ` `` still types the character.
- You can change every edge, the edge width and the speed, or turn off the trigger key.

## How it works

Kinara reads finger positions from the touchpad with Windows Raw Input. `gesture.h` decides if a touch is a slide on an edge. A mouse hook holds the pointer still during a slide, and a keyboard hook finds the trigger key. It does not save or send key presses.

## Build it

On any system with Python:

```
pip install ziglang
sh build.sh
```

`test.cpp` tests the finger logic and `hidtest.cpp` tests the touchpad decoder.

## Status

Version 0.2, an early release. The finger logic, the decoder and the windows were tested automatically. More testing on real laptops is needed. If an edge does not work, click "Copy details" in the window and paste the text in an issue.

## Credit

The idea comes from [Brink](https://chatgate.ai/post/brink), a Mac app. Kinara is a separate project with its own code and design.

## License

MIT
