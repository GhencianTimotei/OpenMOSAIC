# OpenMOSAIC app

Controls a pedal running OpenMOSAIC over USB: build the chain, turn the knobs, see every level, manage presets, tune. macOS now; the iPhone version shares all the code but has not been compiled yet.

Build and test (Flutter 3.50, Xcode, no other tools or packages):

```bash
flutter build macos --release
```

```bash
flutter test
```

The app ends up in `build/macos/Build/Products/Release/OpenMOSAIC.app`. It is signed for this Mac only. On another Mac, build it there.

- Drag a knob or slider up or down (Shift = fine), use the wheel, or Tab to it and use the arrow keys. Double-click for the default. Click the value to type one (`1.2k` works) or to pick from a list.
- Drag a module to move it. Green bars: level in (left) and out (right); red: it clipped. White bar on top: gain reduction. The switch on a pedal turns it on and off.
- Left/right arrow: other module. Space: on/off. Cmd-D: duplicate. Backspace: remove. Cmd-S: save. Esc: close the tuner.
- *Cab IR*: choose a cabinet in the list on the right. *Load WAV* puts an impulse response of your own into the pedal (8 places).
- *NAM*: *Load NAM* puts a Neural Amp Modeler capture into the pedal (8 places). Only A2 files work: they contain a version small enough for it.
- *Pedal settings > All presets*: *Back up* saves all presets to a `.mosaicbackup` file, *Restore* puts them back into their places; presets in other places and the chain you hear stay. Settings, impulse responses and captures are not in the file. Needs firmware from 27 December 2026 or newer.
- No pedal? The start screen offers a demo. *Leave demo* ends it, and so does plugging in the pedal. `--dart-define=DEMO=true` starts with it.

| | |
|---|---|
| `lib/protocol.dart` | messages, the counterpart of `openmosaic/include/om_remote.h` |
| `lib/pedal.dart` | state of the pedal; everything on screen comes from here |
| `lib/transport.dart`, `apple/Midi.swift` | USB-MIDI (CoreMIDI), same file for macOS and iOS |
| `lib/demo.dart`, `assets/demo.txt` | demo pedal, recorded from a real one |
| `lib/wav.dart` | impulse responses from WAV files |
| `lib/nam.dart` | captures from .nam files |
| `lib/backup.dart` | the backup file: JSON, each preset byte for byte as the pedal stores it (`om_preset.c`) |
| `tool/record_demo.py` | renews `assets/demo.txt` from the connected pedal after modules changed |
| `lib/ui/` | screens; `face.dart` has the look of every module, `hardware.dart` the knobs, sliders and switches |
| `tool/icon.py` | draws the app icon (needs Pillow) |

New modules in the firmware appear in the app by themselves: a painted pedal, or a rack unit if settings are named `1 Freq`, `1 Gain` ..., in the color of their category (`Look.category`). To give one its own look, add it to `_design` in `lib/ui/face.dart`: a `_Skin` for paint, lettering and knobs, or a `Face` of its own, like Bass Pre and Bass Synth. Lettering uses fonts that macOS and iOS bring along. All faces in one picture:

```bash
flutter test tool/sheet_test.dart --dart-define=OUT=/tmp/sheet.png
```
