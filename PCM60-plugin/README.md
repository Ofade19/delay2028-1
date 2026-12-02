# PCM60 - digital reverb plugin (VST3)

A reverb plugin built from the Lexicon PCM 60 owner's manual, with a deliberately lush engine and an
optional "vintage" switch. Windows 11 / Audacity 4 first; macOS and Linux build from the same code.
Mono and stereo tracks. Zero latency.

## Controls (same as the front panel)

| Control | What it does |
|---|---|
| **Program** | Room or Plate |
| **Size 1-4** | Apparent size: sets the pre-delay and scales the reverb time (the manual's chart) |
| **Reverb Time 1-4** | Four reverb times; the exact seconds are shown in the read-out |
| **Contour Bass / Treble** | Low-frequency and high-frequency reverb time, with the rules from the manual's Specifications page (below) |
| **Input Level / Mix / Output Level** | Input gain, dry-wet, output gain |
| **Headroom meter** | 24 / 18 / 12 / 6 / 0 dB below clipping, with a clip flash |
| **Bypass** | Input goes straight to the outputs |
| **Vintage** | Reverb limited to 10 kHz, 80 dB noise floor, almost no modulation (the quoted figures) |
| **Factory settings** | The eight "Representative Settings" printed in the manual (Figs 13-20). Also in the host's program list |
| **Memories 1-4** | Click = recall, hold 3 seconds = store. Saved with the project |

Every setting is a real, automatable parameter, shown in the unit's own terms (seconds, ms, %, dB).

## What comes straight from the manual

* **Reverb times** for all 32 Program / Size / Time combinations (Room 0.3 - 3.8 s, Plate 0.2 - 4.5 s).
* **Pre-delay** per size: Room 6 / 9 / 16 / 37 ms, Plate 1 / 2 / 7 / 46 ms.
* **Contour rules** (below / above 800 Hz, relative to the chart time):

  | Room | Bass out | Bass in |
  |---|---|---|
  | Treble out | flat | low x1.5 |
  | Treble in | high x0.75, roll-off above 2 kHz | low x1.5, high x0.75, roll-off |

  | Plate | Bass out | Bass in |
  |---|---|---|
  | Treble out | low x0.5 | low x1.5 |
  | Treble in | flat | high x0.75, roll-off |

  (The Plate rows are copied as printed, including the odd "low x0.5" with both buttons out.)
* **Vintage figures**: reverberant signal 20 Hz - 10 kHz (+-1 dB), 80 dB dynamic range.

## What is my own design

The manual does not describe the reverb's insides, so the sound is my own: a 12-line feedback delay
network with modulated delay lines, frequency dependent decay in every line (24 dB/octave splits at
800 Hz and 6.5 kHz, built so the loop can never gain energy), input diffusers, stereo early
reflections, and an energy-preserving mixing matrix. It is meant to be smoother and denser than the
1984 hardware. It is **not** a measured copy of the real unit.

Two assumptions to be aware of: the chart times are treated as RT60 measured in the mid band, and the
Mix pointer positions in the factory settings were read by eye from small pictures, so treat the mix
values as a starting point.

## Test results (tests/core_test.cpp, runs on GitHub, no JUCE needed)

132 checks, all pass in double precision and in single precision (`-DPCM_REAL=float`):

* Measured reverb time at 2 kHz vs the chart, all 32 settings: within about 6 % (Room within 4 %),
  except Plate size 1 / time 1 (chart 0.20 s, measured 0.25 s). `core_test -v` prints the full table.
* 125 Hz decay follows the contour factors; pre-delay onset correct for all 8 sizes.
* Left/right tail correlation about 0; tail spectral ripple 5.9 - 6.1 dB (a perfectly dense random tail is 5.6).
* Stable at maximum level for 15 s, then silent after 30 s; wet level within about 2 dB across all settings.
* Output identical for block sizes 1, 37 and 512; no clicks when buttons are pressed during playback.
* Same reverb time at 44.1, 88.2, 96 and 192 kHz; mono works; mix 0 and bypass are exactly transparent.
* Speed: about 2 % of one core for a stereo instance at 48 kHz.

The plugin shell (Processor, Editor, CMake) was syntax-checked against the real JUCE 8.0.6 headers, but
the first real build is the GitHub run: if a step fails, the log tells where.

## Build

On GitHub: put this folder in the repository next to `SDE2028-plugin` and add
`github-workflow/build-pcm60.yml` as `.github/workflows/build-pcm60.yml`. Download the plugin from the
run's "Artifacts".

Locally: `cmake -S . -B build && cmake --build build --config Release --target PCM60_VST3`
(needs CMake and a C++ compiler; JUCE is downloaded automatically). Engine tests only:
`cmake -S . -B build -DPCM_BUILD_PLUGIN=OFF && cmake --build build --target core_test core_test_float`.

Install: copy `PCM60.vst3` to `C:\Program Files\Common Files\VST3`.

Audacity applies effects only to the selected audio, so leave a few seconds of silence after the part
you select to let the reverb tail ring out.

## Later: Raspberry Pi / Daisy

`Source/dsp/PcmCore.h` is plain C++17 with no framework. Compile with `-DPCM_REAL=float` for single
precision and `-DPCM_LINES=8` for a lighter reverb (a little less dense; the wet level re-calibrates
itself). Both variants pass the same tests. A Daisy Seed (480 MHz Cortex-M7, 64 MB RAM) has plenty of
room for the 12-line version; a Pi 1 B+ would use the 8-line version.

## Notes

* "PCM 60" and "Lexicon" are trademarks of their owners. This is for personal use; if you ever share
  or sell it, give it a name of your own (it is set in `CMakeLists.txt` and in the panel text).
* JUCE is used under its own licence (GPLv3 or a commercial licence); see juce.com/juce-8-licence.
