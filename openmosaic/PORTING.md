# Adding modules and porting VSTs

Everything in the audio path is a module. Drop a `.c` or `.cpp` file into `modules/`, build, and it appears under **Add module** on the pedal. Any module can be used several times (16 places in the chain). No other file needs changing. Keep large arrays off the stack (more than about 1 KB): `open` and the first `reset` also run in small threads.

**What can be ported:** plugins whose *source code* you have and may use. A `.vst`, `.dll` or `.vst3` file cannot run here: it contains Mac or PC machine code, and the pedal has a RISC-V processor.

| You have | Use | Effort |
|---|---|---|
| VST 2 style C++ source without its own window (Airwindows is written this way) | `vst2/om_vst2.hpp` | one wrapper file |
| JUCE, iPlug2, DPF or VST 3 project | `om_plugin.hpp` around its DSP class | copy the DSP code, connect the parameters |
| Your own effect | `om_module.h` (C) or `om_plugin.hpp` (C++) | one file |

## VST 2 style source
Put the untouched source in a subfolder and add one wrapper, as in `modules/warmth.cpp`:

```cpp
#define createEffectInstance create_density      // a different name per plugin
#include "vst2/om_vst2.hpp"
#include "density/Density.cpp"
#include "density/DensityProc.cpp"
OM_VST2_PLUGIN(create_density, "airwindows.density", "Density", "Drive")
```

Names, defaults and value texts of the parameters come from the plugin. Supported: `processReplacing`, parameters, sample rate, suspend/resume, tempo (`getTimeInfo`), MIDI (`processEvents`). Not supported: editor windows, `processDoubleReplacing` only plugins, presets/chunks, more than 2 channels.
Only the included example (`warmth`) has been compiled this way so far; a third-party plugin may need functions the header does not have yet.

## Your own C++ module
See `modules/gain.cpp`. Derive from `om::Plugin`, implement `param()` and `process()`, end with `OM_PLUGIN(...)`. For JUCE code: call the DSP class's prepare in `prepare()` and hand it the `in`/`out` pointers in `process()`.

## Rules
- 48 kHz, stereo float, at most 48 frames per call. `in` and `out` never overlap.
- `process`, `param` and `reset` run in the audio thread: no `new`, files, printing or waiting there. Allocate in the constructor or `prepare()`.
- No exceptions or RTTI. `std::vector`, `std::string`, `std::set` work.
- Objects over 8 KB go to the external RAM (4 MB), smaller ones to fast SRAM (about 450 KB free). In C, choose with `host->alloc(size, OM_MEM_FAST or OM_MEM_BIG)`.
- One delay takes 1 MB, so a chain holds at most 3. When memory runs out, adding a module says "Not enough memory".
- `printf` has no `%f`; the engine formats values itself.
- A block lasts 1000 us. Above 85% load the most expensive module is switched off and shown in red.

## Measured cost (us per 1000 us block)
gate 8, comp 8, drive 51, amp 47, cab 32, eq 19, warmth (VST, double precision) 20, chorus 14, flanger 12, phaser 33, tremolo 3, delay 18, reverb 104, gain 6.

## Test before flashing
`sh host/test.sh` runs every module on your computer: silence decay, extreme settings, on/off, 1500 random chain edits, and the on-screen interface. `SHOTS=folder` saves the screens as pictures. On the pedal, `om` in the serial shell lists the chain with each module's time.

Check each plugin's licence before you share a build: the firmware is under the GPL version 3, so the plugin's licence must be compatible with it.

## Its picture on the pedal
A new module works at once: the main page draws a plain pedal in the colour of its category. For a picture of its own, give it a face in the app (`app/lib/ui/face.dart`) and run `tools/make_assets.py` (its first lines say how).

## Meters and the app

Input and output level of every module are measured by the engine; nothing to do. A dynamics module can also report how far it turns down: set `reduction` in `om_module_t` to a function returning dB (>= 0). It runs in another thread, so only return a value `process` stored. See `modules/comp.c`.

The Mac app reads names, ranges and units from the pedal, so a new module shows up there without changing the app.
