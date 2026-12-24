# OpenMOSAIC

Open-source firmware for the **Livtra MOSAIC** pedal (ArtInChip **D13x**, RISC-V), in C and C++, on the vendor's Luban-lite / RT-Thread SDK. Modular: any effect, any number of times, in any order. The default chain follows the stock order. The effects are our own; they do not reproduce Livtra's amp and effect models.

New modules and VST ports: see [PORTING.md](PORTING.md).

## Controls
Named as printed on the case.

| Control | What it does |
|---|---|
| MASTER turn | **master volume**, on every page |
| MASTER push | chain: selected module on/off. Elsewhere: back (cancels a value being edited) |
| MASTER hold | presets |
| SELECTOR turn | select, or change the value being edited (faster turn = bigger steps) |
| SELECTOR push | open; in lists of settings: start / finish editing |
| SELECTOR hold | chain: menu (add, move, replace, duplicate, footswitch, reset, remove, save preset, presets, system). Presets: save / delete |
| A, B, C | STOMP: switch modules. PRESETS: load that preset of the bank |
| A+B, ▼ STOMP | short: bank down. Hold: change A B C between STOMP and PRESETS (shown at the bottom right) |
| B+C, ▲ TUNER | short: bank up. Hold: tuner; any switch or push leaves it |

STOMP: a module gets a footswitch in its menu (Footswitch: none, A, B, C); the letter shows on its tile and several modules can share one. A switch without modules does: A = all effects off, B = tap tempo, C = selected module on/off.

Presets: 24, in 8 banks of A, B, C (1A ... 8C). The bank arrows only show the three names; A, B or C then loads. A `*` after the name means changed since loading; loading another preset drops those changes. The chain, volume and system settings are saved by themselves about 1.5 s after the last change and return at power-on.

Tuner: A4 = 440 Hz, about 28-900 Hz, output muted while it is open.

LEDs above A, B, C:

| | |
|---|---|
| STOMP | lit in the module's color while a module assigned to that switch is on |
| STOMP, nothing assigned | A red: all effects off. B amber: blinks with the tempo. C: selected module is on |
| PRESETS | loaded preset bright blue, other saved ones dim, empty ones off |
| Tuner | A: flat, B green: in tune, C: sharp |
| Charging screen, update mode | off |

Colors and brightness: `om_app_leds()` and `LED_ON` / `LED_DIM` in src/ui/om_app.c.

Master volume acts on the output only, not on the USB recording. 100% = unchanged, 50% = -12 dB.

MIDI control works over USB. The same control over Bluetooth ("Mosaic Midi"; Bluetooth must be on under System) is built in but paused and unproven: no MIDI message has yet been received wirelessly. Any channel, except for the knobs. "On" or "pressed" means 64 or more.

| Message | Does |
|---|---|
| Program change 0-23 | load preset 1A-8C |
| CC 7 | master volume |
| CC 20-35 | module 1-16 on / off |
| CC 36 | all effects on / off |
| CC 50-79 | setting 1-30 of a module; the MIDI channel is the module's place in the chain |
| CC 80 | tuner on / off |
| CC 81, 82 | previous, next saved preset |
| CC 83, 84 | same switch, previous or next bank |
| CC 85, 86, 87 | press A, B, C |
| CC 88 | tap tempo |

Chain and settings changed by MIDI are saved after 30 s without changes (1.5 s otherwise) or at power-off, to spare the flash. Firmware update and debug commands are ignored over Bluetooth. Numbers: `include/om_midi.h`; try them with `om midi 176 20 127`.

Power button: hold 2 s to switch off. Everything is saved first. With a charger or computer connected the pedal cannot lose power, so it shows the charge instead; press the button to switch on again. Plugging in while the pedal is off leads to the same screen; unplugging there leaves it off. On battery it warns at about 10% and switches off after 20 s at 0% (3.5 V). `om off` on the serial port does the same as the button. While it only shows the charge, the pedal is not visible to the computer, so switch it on for audio, MIDI or a firmware update.

Hold SELECTOR while switching on to start with the basic chain. This also happens after two failed starts in a row. Saved presets stay.

Main page: the chain as pedals on a cable, with a strip below that shows every module's level in and out at once. System > *Main page* switches to *Grid*: all modules as named tiles with the same two levels. Red bars mean the module clipped. The settings page shows its knobs, eight at a time, the module's levels, and gain reduction for Compressor, Band Comp and Gate.

Mac app: `../app`. It talks to the pedal over USB-MIDI SysEx, described in `include/om_remote.h`; anything else that can send SysEx can use the same messages. Not available over Bluetooth.

System page: guitar input channel, computer sound (direct to the output, or through the effects), Bluetooth (off, direct, through the effects) and its volume, tempo, what A B C do, main page (pedals or grid), firmware update (DFU).

Bluetooth: sound from a phone or computer to the pedal, about 0.1 s late, so for backing tracks, not for playing live through it. *Direct* is not in the USB recording, *Through FX* is. The top line of the System page shows whether something is connected. `om bt [0-2 [volume]]` on the serial port sets and shows it. The pedal cannot send sound over Bluetooth.

## Bass modules

**Bass Pre** (Amp), in the style of the Aguilar Tone Hammer: bass +-18 dB at 40 Hz, mid +-17 dB from 180 Hz to 1 kHz, treble +-18 dB at 4 kHz, as in its manual. *Drive* tightens the bass, smooths the treble and focuses the mids as it goes up.

**Bass Synth** (Synth), after the Electro-Harmonix Bass Micro Synth, rebuilt from the 1978 circuit drawing. *Input* is the trim pot inside the original, *Level* is ours.

| | |
|---|---|
| Trigger | how small a jump in loudness starts the sweep. 0 = never, the filter stays at *Stop freq*. Too high stutters |
| Bass | your string, through the filter |
| Sub octave | half the phase of the string's fundamental, as loud as the string, opened by a little of the pluck itself. Smooth and round; fades out below -48 dB input, where hum takes over. Single notes |
| Octave | the string's own even overtones, which are the note an octave up. Clean. Single notes |
| Square | clipped sine of that same phase; fades with the string (the original holds its level until the note ends) |
| Attack | fades every note in |
| Resonance | peak at the filter frequency (Q 3 to 24); there is always some |
| Start / Stop freq | the sweep, in a straight line in Hz. Above a third of the frequency it already gets darker: 12000 = open |
| Rate | time from Start to Stop |
| Poly | off: sub and octave follow one note, tight and solid. On: every note of a chord gets its own, smoother and slower to speak on low strings. Best with fifths, octaves and spread chords; close intervals low on the neck stay muddy. The square always follows one note. Costs about 150 µs |

Ours: the voices, made so that nothing is triggered or reset when a note begins, the clean octave (the original rectifies the string, which distorts), more headroom in filter and output, the ranges of Start, Stop and Rate, and an attack that also restarts on notes without a gap. Bass Pre's gain curves are ours too; its manual gives none. `include/om_poly.h` is the chord-proof octave shifter, usable by other modules. `host/test_bass.c` checks both with simulated bass notes.

## Parametric EQ

**Param EQ** (Tone): four bands, each with frequency 20 Hz to 20 kHz, gain +-18 dB and Q 0.3 (wide) to 10 (narrow). Bands 1 and 4 can be shelves (default) or bells. *Low cut* and *High cut*, 12 dB per octave, are off at the end of their range. Settings glide, so turning a knob while playing does not click. Bands at 0 dB cost nothing and leave the sound untouched; everything in use costs about 30 µs. `host/test_peq.c` checks curves and clicks.

## Band compressor

**Band Comp** (Dynamics): three bands, each with its own frequency, Q (0.3 wide to 10 narrow), threshold and ratio (1 = off). A band is turned down only while that band itself is too loud; the rest stays as it is. *Attack* and *Release* are shared. *Listen* plays one band alone, to find the spot. About 25 µs with one band, 55 µs with three. `host/test_bandcomp.c` checks it.

## Cabinets from impulse responses

**Cab IR** (Amp) plays impulse responses of up to 42 ms (2016 samples at 48 kHz), without added delay. *Mix* blends in the dry signal, *Low cut* and *High cut* trim it, all responses are brought to about the same loudness. Changing one fades out and in.

- 8 are built in. They are calculated from box, speaker and microphone data by `tools/make_irs.py`, not recorded. Presets store the number, so new ones only go at the end of the list.
- 8 places for your own. Load WAV files with the Mac app, or `python3 tools/pedal.py ir cab.wav 1 "My cab"` (16 or 24 bit). The first channel is used; silence in front is cut, longer files are faded out.
- Cost: 90 to 120 µs for a built-in one, 140 µs for the full 42 ms, 230 µs if left and right differ (behind a stereo effect), out of 1000.
- They are in flash at 0xE0000-0xE7FFF (`src/engine/om_ir.c`), one 4 KB sector each, so **the firmware image must stay below 753,664 bytes**. Firmware updates keep them; going back to the stock firmware overwrites them.

`host/test_ir.c` compares with plain convolution and checks switching, loading and a failing flash. The simpler *Cabinet* module (filters only, about 10 µs) is still there.

## Captures of amps and pedals

**NAM** (Amp) plays captures made with [Neural Amp Modeler](https://www.neuralampmodeler.com), without added delay. *Input* is how hard the capture is driven, *Blend* mixes in the dry signal; all captures are brought to about the same loudness. It is mono. Changing the capture fades out and in.

- 8 places. Load `.nam` files with the Mac app, or `python3 tools/pedal.py nam amp.nam 1 "My amp"`. Only **A2** files work: they contain a small network ("A2 Lite", 1871 weights) next to the full one, and the small one is used. The full one and older captures are far too large for this processor.
- Cost: about 490 to 550 µs out of 1000, so one per chain, next to modules that need no more than about 300.
- Saving takes 2 to 10 s: the pedal plays test tones through the network, unheard, to find its loudness and the best number ranges, then turns it into integers (`src/engine/om_nam.c`). They are in flash at 0xE8000-0xEFFFF, one sector each.

`host/test_nam.c` compares with the plain calculation in floating point: the error is 60 to 85 dB below the sound for random networks at playing level.

## Debugging over USB

SysEx `F0 7D 44 42 47 01 F7` ("DBG" 1) adds a USB serial port with the shell and the log, next to audio and MIDI; `... 00 F7` removes it. USB reconnects for a moment, and it is off after every start. The stock firmware ignores this message. The newest 8 KB of the log are kept until a program opens the port. `tools/usb_sh.py "om"` runs commands (it switches the port on by itself), `tools/usb_sh.py log` prints the log, `tools/usb_flash.sh <image>` flashes and shows the start, all without the UART.

## Layout
```
modules/            the effects, one file each; modules/warmth* = VST-style example
include/om_module.h module interface (C)    om_plugin.hpp  the same for C++
include/vst2/       compiles VST 2 style plugin source
include/om_dsp.h    filters, delay lines, smoothing, LFO    om_os2.h  2x oversampling
src/engine/         module registry, chain, parameters, overload protection; om_store.c flash store, om_preset.c presets, om_ir.c impulse responses (om_irs.c: made by tools/make_irs.py), om_nam.c captures, om_tuner.c tuner, om_shutdown.c when to switch off, om_bt_stream.c Bluetooth sound
src/io/             controls, NAU88L21 codec, audio thread, memory, flash, battery
src/ui/om_app.c     the screens (no hardware access)    om_ui.c  display, thread, serial commands
src/ui/om_gfx.c     drawing: shapes, smooth text, pictures, knobs
src/ui/om_faces.c, om_fonts.c   pictures of the modules and lettering (Roboto, Apache License 2.0), made by tools/make_assets.py
src/usb/            USB audio + MIDI    src/control/  SysEx, watchdog, DFU
tools/              build, flash, shell over USB, presets, impulse responses
host/               tests that run on the computer: sh host/test.sh
sdk-patches/        changes to the vendor SDK
```

## Build
`sh tools/build.sh` gets the vendor SDK, applies `sdk-patches/` and builds in Docker. Result: `../dist/OpenMOSAIC-firmware.itb` (flashable FIT, same format as stock).

## Status
Limit: the pedal has 4 MB of external RAM and a delay takes 1 MB, so at most 3 delays fit in a chain.

Works on the pedal: boot, watchdog and DFU fallback, display, codec, 19 modules, USB and Bluetooth audio and MIDI on macOS, DFU from the menu.
Confirmed by the user on 2026-12-23: knobs, footswitches, guitar in and sound out.
Starting on battery without a computer works too.
Missing: looper, expression pedal, ToneCommand control.
