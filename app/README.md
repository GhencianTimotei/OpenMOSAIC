# OpenMOSAIC app

Controls a pedal running OpenMOSAIC over USB or Bluetooth: build the chain, turn the knobs, see every level, manage presets, tune. macOS now; the iPhone version shares all the code but has not been compiled yet.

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
- *Pedal settings > Firmware > Update from file* writes an `.itb` file to the pedal. With the original firmware, or with a pedal that waits in update mode, the start screen offers *Install firmware* instead. The file's checksums, size and origin are checked first, and the written image is read back and compared before the pedal starts it. Mac only.
- *Pedal settings > All presets*: *Back up* saves all presets to a `.mosaicbackup` file, *Restore* puts them back into their places; presets in other places and the chain you hear stay. Settings, impulse responses and captures are not in the file. Needs firmware from 27 December 2026 or newer.
- Without a cable: *Connect over Bluetooth* on the start screen. Bluetooth must be on in the pedal's System page. macOS asks twice the first time: whether the app may use Bluetooth, and whether to pair with "Mosaic Midi". The app connects by itself from then on, until *Pedal settings > Disconnect*. The cable wins when both are there. The first time with a new firmware takes about 10 s, later 2 to 6. Firmware updates need the cable. If it does not connect: unplug the cable and switch the pedal off and on. With the cable in, its Bluetooth chip keeps running while the pedal is off.
- No pedal? The start screen offers a demo. *Leave demo* ends it, and so does plugging in the pedal. `--dart-define=DEMO=true` starts with it.

| | |
|---|---|
| `lib/protocol.dart` | messages, the counterpart of `openmosaic/include/om_remote.h` |
| `lib/pedal.dart` | state of the pedal; everything on screen comes from here |
| `lib/transport.dart`, `apple/Midi.swift` | USB-MIDI (CoreMIDI), same file for macOS and iOS |
| `lib/ble_midi.dart`, `apple/Ble.swift` | Bluetooth: packets, and finding and keeping the pedal (CoreBluetooth) |
| `lib/demo.dart`, `assets/demo.txt` | demo pedal, recorded from a real one |
| `lib/wav.dart` | impulse responses from WAV files |
| `lib/nam.dart` | captures from .nam files |
| `lib/firmware.dart`, `lib/ui/update.dart` | checks a firmware file, runs the update and shows it |
| `apple/Dfu.swift` | writes to the bootloader over USB (macOS). Uses IOUSBLib, because the sandbox does not allow the newer IOUSBHost |
| `lib/backup.dart` | the backup file: JSON, each preset byte for byte as the pedal stores it (`om_preset.c`) |
| `tool/record_demo.py` | renews `assets/demo.txt` from the connected pedal after modules changed |
| `lib/ui/` | screens; `face.dart` has the look of every module, `hardware.dart` the knobs, sliders and switches |
| `tool/icon.py` | draws the app icon (needs Pillow) |

To test Bluetooth with the cable plugged in, `open OpenMOSAIC.app --args -noCable YES -bluetoothLog YES`: ignores the cable and writes every packet with its time to `bluetooth.log` in the app's temporary folder.

New modules in the firmware appear in the app by themselves: a painted pedal, or a rack unit if settings are named `1 Freq`, `1 Gain` ..., in the color of their category (`Look.category`). To give one its own look, add it to `_design` in `lib/ui/face.dart`: a `_Skin` for paint, lettering and knobs, or a `Face` of its own, like Bass Pre and Bass Synth. Lettering uses fonts that macOS and iOS bring along. All faces in one picture:

```bash
flutter test tool/sheet_test.dart --dart-define=OUT=/tmp/sheet.png
```
