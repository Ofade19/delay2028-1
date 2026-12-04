# RMS AMX1600  (VST3 + Standalone)

A reverberation system modeled on the AMS RMX 16 (User Manual, Issue 3): the same programs, controls, display and keypad.
The AMS reverb algorithms were never published, so the sound is my own reconstruction built to each program's description.
The names, ranges and key operation follow the manual. No AMS name or logo is on the panel.

## The KEY
The unit passes only the dry signal until the key is typed into the panel and UNLOCK is pressed.
Built-in key: `RMX-1600-MIASS` (not case sensitive). New key: `python tools/make_key.py "NEW-KEY"` and paste the line into `Source/KeyCheck.h`.
The key is saved with the project / preset.

## Operating it (as the manual)
- Press a function key (its lamp lights), type digits on the keypad, press `#`. Nudge DOWN/UP step the value.
- PROGRAM: 1-9 factory, 10-18 the bar-code programs. 1 Ambience, 2 Room A1, 3 Hall C1, 4 Plate A1, 5 Hall B3, 6 Chorus, 7 Echo, 8 Nonlin 2, 9 Reverse 1,
  10 Delay, 11 Freeze, 12 Hall A1, 13 Nonlin 1, 14 Image P1, 15 Plate B1, 16 Reverse 2, 17 Room A0, 18 Room B1.
- PREDELAY in ms (nudge 10 ms, Chorus 1 ms). DECAY TIME 0.0-9.9 s (`*` = decimal point, e.g. `2*5#`, or `25#`). DECAY LOW -9..+9, DECAY HIGH -9..0 (`*` before the digit = minus).
- E on the display = value not allowed. NONE = the program has no such filter.
- STORE/SAVE then 1-9 then `#`; CONTROL/RECALL then 1-9 then `#`. `t` = temporary (edited) setting.
- POT key hands the decay time to the rotary knob. A / B choose output A / B in Echo; in other programs they monitor output 1 / 2, C = both.
- Level lamps (-18 / -12 / -6 dB below clipping, OVR). Double-click a level knob = 7 (normal).

## Build
GitHub Actions: `github-workflow/build-rmsamx1600.yml` -> `.github/workflows/`. Change `RM_TAG` in `CMakeLists.txt` for each redo (file name and panel carry the tag).
`engine tests`: `g++ -std=c++17 tests/core_test.cpp` (add `-DRMX_REAL=float` for single precision). `Source/dsp/RmxCore.h` has no framework dependency, for a Daisy or Raspberry Pi port.
