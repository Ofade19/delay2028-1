# RoomAnalyzer (standalone)

Dual-channel (mic vs. reference) room analyzer with pink periodic noise, RTA overlay,
transfer function + coherence, and a stereo 10-band parametric EQ with auto-set and HOLD AUTO.

KEY (unlock): ROOM-2028-MIASS      Version tag: change RA_TAG in CMakeLists.txt

## Build (GitHub Actions)
1. Drag the INNER folder (the one containing CMakeLists.txt) into the repo. Put build-roomanalyzer.yml in .github/workflows/.
2. Run the workflow. Download the WINDOWS artifact (RoomAnalyzer-windows-run<N>). The Linux ARM64 (Raspberry Pi) artifact is optional.

## Pages
- MEASURE: RTA overlay (mic + ref), TF/coherence strip, noise, delay (AUTO), AVG, RES, weighting, mic cal, positions.
- LIVE (program material, gate), SAVE EMPTY / COMPARE (audience change vs the empty room), MEASURE RT60 (interrupted pink noise, 125 Hz - 8 kHz).
- ROOMS (top bar): named room files in Documents/MIASS/RoomAnalyzer Rooms - EQ, auto-set + hold, delay, noise, auto-EQ settings, mic cal, positions, EMPTY reading + RT60. No limit but disk space.
- EQ: curve plot, 10 bands per side, AUTO EQ, HOLD AUTO, BACK TO AUTO.
- Settings: audio device + channel map (MIC, REF, L in, R in, L out, R out, NOISE OUT).

Windows note: WASAPI may expose only 2 channels of a multichannel interface. For all channels, use ASIO
(configure with -DRA_ASIO_SDK=<path to Steinberg ASIO SDK>).
