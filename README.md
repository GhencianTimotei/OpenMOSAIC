# OpenMOSAIC

Open-source firmware for the **Livtra MOSAIC** pedal, and a Mac app to control it. Any effect, any number of times, in any order.

Not made, supported or approved by Livtra. Flashing replaces the original firmware, at your own risk.

![Four screens of the pedal: the chain, the knobs of a module, the overview and the tuner](docs/pedal.png)

*The pedal's display, drawn by the firmware's own code: chain, module, overview, tuner.*

![The Mac app with the Bass Synth module open](docs/app.png)

*The Mac app, here in its demo mode, which needs no pedal.*

| | |
|---|---|
| [openmosaic/](openmosaic/README.md) | the firmware: controls, modules, layout |
| [openmosaic/PORTING.md](openmosaic/PORTING.md) | writing modules and porting VST source |
| [app/](app/README.md) | the Mac app (Flutter) |

## Features

**Sound**
- Up to 16 modules in one chain, in any order, the same one as often as you like
- 19 modules:

| | |
|---|---|
| Amp | Amp, Bass Pre, Cabinet, Cab IR (impulse responses), NAM (captures) |
| Drive | Drive, Warmth |
| Dynamics | Compressor, Band Comp (three bands), Gate |
| Tone | EQ, Param EQ (four bands), Gain |
| Modulation | Chorus, Flanger, Phaser, Tremolo |
| Synth | Bass Synth, with sub octave, octave, square and filter sweep, also for chords |
| Time | Delay, Reverb |

- 8 built-in cabinets and 8 places for your own impulse responses, up to 42 ms, without added delay
- 8 places for Neural Amp Modeler captures (`.nam`, A2 files), without added delay
- A module that needs too much processor time is switched off instead of making the sound drop out

**On the pedal**
- Levels in and out of every module, gain reduction for the dynamics
- 24 presets with names, in 8 banks of A, B, C
- Footswitches assignable to any module, or used to load presets; tap tempo
- Tuner, master volume, battery level
- The last chain and settings return at power-on

**With a computer or phone**
- USB audio: record the pedal, or play the computer through the effects
- MIDI over USB: presets, switches, all knobs, tap tempo
- Bluetooth audio in, for backing tracks
- Mac app: drag modules, turn knobs, watch levels, name and save presets, back up and restore all of them, load impulse responses and captures

**For developers**
- One C or C++ file per module; a VST 2 style layer compiles the source of simple plugins
- Tests that run on the computer, without a pedal

Not included: Livtra's own amp and effect models, control with ToneCommand, a looper, an expression pedal, sending sound over Bluetooth, MIDI over Bluetooth (built in, but unproven).

## Update the pedal

You need a Mac and a USB cable. The pedal must be switched on; if it only shows the charge, press the power button first.

**Once**, get this repository and two Python packages ([Homebrew](https://brew.sh) needed for `libusb`):

```bash
git clone https://github.com/GhencianTimotei/OpenMOSAIC.git && cd OpenMOSAIC
```

```bash
brew install libusb && python3 -m venv .venv && .venv/bin/pip install pyusb pyserial
```

**Every update:**

1. Download `OpenMOSAIC-firmware.itb` from the newest [release](https://github.com/GhencianTimotei/OpenMOSAIC/releases).
2. Quit ToneCommand and the OpenMOSAIC app.
3. Run this, with the path to the file. It takes about a minute; leave the cable in.

```bash
PATH="$PWD/.venv/bin:$PATH" zsh openmosaic/tools/usb_flash.sh ~/Downloads/OpenMOSAIC-firmware.itb
```

The pedal goes to update mode, the image is written, read back and compared, and the pedal restarts. `=== OpenMOSAIC ready ===` at the end means it worked. If the comparison fails, the pedal stays in update mode: run the command again.

This works from the original firmware too. From OpenMOSAIC to a newer one, presets, impulse responses and captures stay. Still, a backup of the presets is quickly made: *Pedal settings > Back up* in the Mac app.

**If it does not start:** after three failed starts the pedal goes to update mode by itself. Then run the same command again. The bootloader is never touched. If only the saved chain makes trouble, hold SELECTOR while switching on.

**If the pedal is not found:** choose System > *Firmware update* on the pedal, then run the command.

**Back to the original firmware:** use ToneCommand, Livtra's own app. This erases your impulse responses and captures.

**Mac app:** download `OpenMOSAIC-mac.zip`, unzip, open. It is not signed by Apple, so the first time allow it under System Settings > Privacy & Security > *Open Anyway*.

## Hardware

What is inside the pedal, as far as the firmware shows it. The marking on the main processor is removed; the datasheet lists no part with exactly this memory, so only the series is certain.

| | Chip | Datasheet |
|---|---|---|
| Main processor | ArtInChip **D13x** series: 32-bit RISC-V (E907) with floating point, running at 600 MHz, 1 MB SRAM, 4 MB PSRAM | [D13x datasheet](https://whycan.com/files/members/13307/D13x_Datasheet_V1_7-20231204.pdf) (Chinese), [SDK](https://github.com/artinchip/luban-lite) |
| Bluetooth | JieLi **AC696** series, with its own firmware, which OpenMOSAIC leaves alone | no public one from the maker |
| Audio codec | Nuvoton **NAU88L21** | [datasheet](https://lcsc.com/datasheet/lcsc_datasheet_2401230924_Nuvoton-Tech-NL-NAU88L21_C17403323.pdf), [product page](https://direct.nuvoton.com/de/nau88l21yg) |
| Display | 320 x 170 visible (driven as 320 x 240), Sitronix **ST7789** | [datasheet](https://dl.espressif.com/dl/schematics/LCD_ST7789.pdf) |
| Flash | 2 MB | |

## Build

Firmware (git, git-lfs, Docker; the first run downloads the chip vendor's SDK):

```bash
sh openmosaic/tools/build.sh
```

App (Flutter 3.50, Xcode):

```bash
cd app && flutter build macos --release
```

Tests that need no pedal: `sh openmosaic/host/test.sh` and, in `app`, `flutter test`.

## Nightly releases

[.github/workflows/nightly.yml](.github/workflows/nightly.yml) runs every night at 02:17 UTC, or by hand from the Actions page. It builds and tests firmware and app, and publishes both as one pre-release, only if there is at least one commit since the last one. If anything fails, nothing is published.

## Licence

Copyright (C) 2026 Timotei Ghencian

OpenMOSAIC is free software under the [GNU General Public License, version 3](LICENSE) (GPL-3.0-only), without any warranty. Parts by others keep their own licences, see [THIRD_PARTY.md](THIRD_PARTY.md).

**Commercial use:** you may use and sell OpenMOSAIC, changed or not, as long as you follow the GPL: whoever gets it from you must also get the complete source, including your changes, under the same licence. **To use it in a closed product, or in any other way the GPL does not allow, you need the author's written permission first.** Open an [issue](https://github.com/GhencianTimotei/OpenMOSAIC/issues) to ask for a separate licence.

**Contributions:** by sending changes you agree that they are published under the GPL, and that the author may also include them in such separate licences.

Versions up to commit `fe7cdaa` were published under the MIT licence.
Product names belong to their owners and only describe what a module is modelled on or works with.
