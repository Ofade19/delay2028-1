# PHASE ALIGN  (VST3 + Standalone)

The phase-reading part of a stereo-image processor (correlation meter, 0 - 180 degrees, as the EDISON EX-1 manual describes it),
plus a phase rotator of -180 .. +180 degrees on the right channel to phase-align two channels. No brand or logo on the panel.

- **PHASE knob**: the phase of R against L, the same angle at every frequency (not a delay). Positive = R leads. +-180 = polarity flip. Double-click = 0.
  Made with a 90-degree all-pass pair (error under 0.1 degree, 20 Hz - 20 kHz), no latency, no pre-ringing. Preset buttons: -90, 0, +90, 180, -180.
- **Phase meter**: 0 degrees = identical (mono), 90 = nothing in common, 180 = identical but inverted. Green up to 90, red beyond. Level independent. Also shows the number and r.
- **Input meters** L and R (-60 .. 0 dBFS, with peak hold readout).
- **IN / OUT**: IN = correction active and the meter reads the output (green). OUT = bypass, the inputs pass untouched and are measured (red), as the EDISON in bypass.
- **KEY**: until it is typed and UNLOCK is pressed, the signal passes untouched. Built-in key `PHASE-1800-MIASS`; new key: `python tools/make_key.py "NEW-KEY"`.
- A constant phase angle fixes polarity and phase between two mics at one frequency range; a time offset between channels (distance) needs a delay, not a phase rotation.

## Build
`github-workflow/build-phasealign.yml` -> `.github/workflows/`. Change `PA_TAG` in `CMakeLists.txt` for each redo.
Engine tests: `g++ -std=c++17 tests/core_test.cpp` (`-DPA_REAL=float` for single precision). `Source/dsp/PhaseCore.h` + `PhaseCoefs.h` have no framework dependency (Daisy / Raspberry Pi).
