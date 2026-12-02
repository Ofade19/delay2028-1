# SDE2028 delay plugin (VST3, Windows 11 first)

The SDE2028 web delay as a plugin. Mono and stereo, tempo sync you can switch on and off, built for sound quality.

**Status:** the delay engine (`Source/dsp/SdeCore.h`) is compiled and tested. The JUCE plugin and editor
(`Source/Plugin*.cpp/h`) were written without access to JUCE, so they have **not been compiled yet**. The first
GitHub build may show a few typing errors to fix. Send the build log and they are quick to correct.

## What it contains

| Part | File | Notes |
|---|---|---|
| Engine | `Source/dsp/SdeCore.h` | Plain C++17, no framework. 64-bit processing, 64-tap windowed-sinc fractional delay, smoothed controls. Reusable on the Raspberry Pi. |
| Plugin shell | `Source/PluginProcessor.*` | Parameters, tempo sync, state, memories, tail length. |
| Editor | `Source/PluginEditor.*` | The rack panel (scales to any window size), 7-segment readout, modulation sweep bar. |
| Engine test | `tests/core_test.cpp` | Checks accuracy, stability, ping-pong, sync maths. |
| Cloud build | `.github/workflows/build.yml` | Builds Windows, macOS and Linux, runs the engine test and **pluginval** on every push. |

## Engine test results (48 kHz)

* whole-sample delay: bit-exact
* fractional delay error: below -97 dB from 1 kHz to 19.5 kHz
* modulated delay (+-6 ms at 2, 5 and 10 Hz): error against the ideal result about -100 dB
* maximum feedback with the distance filters, 30 seconds: stable, decays
* ping-pong echo order, zero latency, smooth time changes, tempo maths: pass
* CPU: about 1% of one core for stereo with modulation and feedback

## Build it with GitHub (no programs to install)

1. Make a free account at github.com and create a **new repository** (public repositories get free build time).
2. Upload everything in this folder, including the hidden `.github` folder, to the repository.
3. Open the **Actions** tab. The "Build and validate" job starts by itself. It takes roughly 10 to 20 minutes the first time.
4. When it turns green, open the run and download **SDE2028-VST3-Windows** under *Artifacts*.
5. Unzip. Copy the `SDE2028.vst3` folder to `C:\Program Files\Common Files\VST3\`.
6. In Audacity 4, rescan or enable plug-ins (see Audacity's plug-in manager in the Effect menu) and look for **SDE2028**.

If a job fails, open it, copy the red part of the log and send it to me.

### Build it on your own PC instead
Install Visual Studio 2022 (Desktop C++), CMake and Git, then:
```
cmake -S . -B build
cmake --build build --config Release --target SDE2028_VST3
```
Test the engine alone, with no JUCE: `cmake -S . -B t -DSDE_BUILD_PLUGIN=OFF && cmake --build t --target core_test --config Release`

## Controls

Same as the web SDE2028: TIME (and TIME x2), INPUT ATT, FEEDBACK (+ on/off), DELAY OUT, DRY, RATE, DEPTH (+ MOD on/off),
DISTANCE (+ bypass), REPEATS away/toward, DELAY PHASE, DELAY ON/OFF, POWER, four memories (click = recall, hold 3 s = store, saved with the project).

Added for the plugin: **TEMPO SYNC**, **USE HOST**, BPM, TAP, NOTE (1/1 to 1/32 with dotted and triplet), and the stereo mode **Dual Mono / Ping-Pong**.

* **Insert on a track:** leave DRY up (default 7). **Aux send or return:** set DRY to 0.
* **Tempo sync:** with SYNC on, the time = 60000 / BPM x note. USE HOST takes the BPM from the host when it supplies one; otherwise (or with USE HOST off) the BPM box is used. The status line shows `HOST` or `MANUAL`. Times longer than 4.5 s are halved to fit.
* **Mono tracks** run one delay. **Stereo tracks** run two (Dual Mono) or bounce left and right (Ping-Pong).
* Changing the delay time glides (tape-style, limited to about +-30% pitch change) instead of clicking.
* The plugin reports its **tail length** to the host from the time and the feedback. In Audacity, effects only process the selection, so leave some silence after a clip to hear the echoes finish.

## Licensing

JUCE is dual-licensed (AGPLv3 or a paid commercial licence). Using it for yourself under the AGPL is fine. Check JUCE's current terms before you give the plugin to other people or sell it.

## Next steps (not done yet)

* Fix anything the first real build reveals, then run pluginval's report through.
* LV2 build: `cmake -S . -B build -DSDE_LV2=ON` (JUCE 8 supports it; untested here).
* Raspberry Pi: wrap `SdeCore.h` in a small JACK or ALSA program. The engine needs no changes.
