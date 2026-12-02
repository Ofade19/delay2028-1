# MONE – a dual-engine reverb / effects plugin after the TC Electronic M•ONE XL

VST3 (Windows, Linux) and Standalone, built with JUCE 8. Made for Audacity 4, but it loads in any VST3 host.

## What it is

* **Two engines**, each with any of 27 effect types: Hall, Room, Small Room (XL), Plate 1, Plate 2, Spring, Live, Ambience, Delay, Dual Delay, Ping-Pong (XL), Chorus (Classic / 4-voice), Flange (Classic / 4-voice), Detune, Pitch Shift, Parametric EQ, Compressor, Limiter, Gate, De-esser, Tremolo (Hard / Soft), Phaser (Vintage / Smooth).
* **Six routings**: Dual Send/Return, Parallel, Parallel/Serial, Serial, Stereo Linked, Dual Mono.
* **200 factory presets** with the names printed in the manual (1–100 the M•ONE XL list, 101–200 the M•ONE list). They are the host's program list, and a browser sits at the top right of the panel.
* **Every parameter of every effect is adjustable**, in the manual's own units and ranges (Decay 0.02–20 s, Predelay, Size, Hi Cut, Hi/Lo Colour, Reflect/Reverb level, Mod, delay times, feedback, EQ bands, compressor threshold/ratio/knee/attack/release, and so on). Each engine has 16 knobs whose names, ranges and read-outs follow the selected effect.
* Tap tempo with the 17 subdivisions of the unit (1 … 1/32T), the Tap Function (Eng 1 / Eng 2 / both) and an option to follow the DAW's tempo.
* Bypass modes **0 % Mix**, **FX Input** (tails ring out) and **FX Output**, per engine.
* MIX and EFFECT BAL as front-panel knobs (the real unit does not store them in presets), 8 memories of your own, gain-reduction meters.

The reverbs use a 12-line feedback delay network with three-band decay, modulated lines, input diffusion and early reflections. The engine is double precision in the plugin.

## Please read: how the presets were made

The manual lists the preset **names only**, not their values. The names are exact (typing errors of the manual, such as "Ahort" or "Termolo", are kept as printed, and can be corrected on request). The **values behind each name are my own reconstruction**, made to fit what the name says, so they will not be identical to the factory sound of a real M•ONE. Use them as starting points. Because everything is adjustable, you can set the parameters to match your physical unit, and that is exactly what the later hardware version needs.

The standard M•ONE list (101–200) does not use the XL-only algorithms (Small Room, Ping-Pong), as on the real unit.

## Install (Windows)

1. Build it on GitHub (see `github-workflow/build-mone.yml`) or in a local CMake build.
2. Copy the `MONE.vst3` folder to `C:\Program Files\Common Files\VST3`.
3. In Audacity 4: Effects → Add / Remove Plugins → rescan, then use MONE as a real-time or as a normal effect.

## Using it

* **Insert on a track**: set MIX to taste. **Aux send/return**: set MIX to 100 %.
* The preset menu, the arrows and your host's program list all choose presets. *R.LOCK* keeps your routing and *HOLD MIX* keeps your MIX/BAL positions when a preset is recalled.
* Choosing an effect type loads that effect's default values. Double-click a knob to return to the effect's default.
* **Stereo Linked** makes engine 2 follow engine 1, as on the unit. In **Dual Send/Return** and **Parallel/Serial** the hardware sends L to engine 1 and R to engine 2; set *Input Mode* to "Sum to both" for a mono track.
* Memories: click to recall, hold 3 seconds to store. They are saved with the project.

## Folder layout

| Path | What |
| --- | --- |
| `Source/dsp/` | the engine: plain C++17, header only, no framework |
| `Source/PluginProcessor.*`, `PluginEditor.*` | the JUCE plugin |
| `tests/core_test.cpp` | 291 automated checks (reverb time vs Decay, pitch accuracy, EQ, dynamics, routing, all 200 presets, stability, speed) |
| `tools/gen_presets.py` | writes `Source/dsp/MonePresets.h` from the preset designs |
| `tools/xl_preset_names.txt` | the 200 names as printed |
| `github-workflow/build-mone.yml` | GitHub build, tests and pluginval |

## For the hardware version (Raspberry Pi / Daisy)

`Source/dsp` has no dependency on JUCE. Compile it with `-DMONE_REAL=float` for single precision and `-DMONE_LINES=8` for a lighter reverb (8 delay lines instead of 12); both variants pass the same test suite (`core_test_float`, `core_test_lines8`).

Local tests: `cmake -S . -B build -DMONE_BUILD_PLUGIN=OFF && cmake --build build && ./build/core_test -v`

Not verified by ear yet: the sound, the look of the panel, and the first real GitHub build. Please send any error text from the build.
