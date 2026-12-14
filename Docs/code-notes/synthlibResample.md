# synthlibResample.c - fixed-ratio resampling

For an engine that runs at one rate of its own, whatever the host asks for.

## 1. The filter
A Kaiser-windowed sinc, 48 input samples either side of the output point, widened in proportion when converting down. 512 phases, the output blended between the two nearest, each phase normalised to unity at DC. The passband ends at 0.952 of the lower Nyquist, with the images about 90 dB down by that Nyquist. Latency is the half width, in output samples. The ring holds its samples twice, so the window is contiguous wherever it starts.

## 2. A cheaper build (2026-12-14)
Two build options, for a machine short of time (AllAlike's MPC build sets both). `SYNTHLIB_RESAMPLE_HALF_WIDTH`
narrows the filter: at 24, half the work and half the latency; from 39062 Hz to 44100 Hz flat to 17 kHz (-0.13 dB),
-2.2 dB at 18 kHz, images 91 dB down or more except a 19 kHz tone's at 20 kHz (-32 dB). `SYNTHLIB_RESAMPLE_EQUAL_PASSES`
copies when the two rates are the same, with no latency, where the filter would only have delayed the signal (within
0.06 dB to 19 kHz). Without either, nothing changes.

## 3. Counting while passing through (2026-12-14)
`synthlib_resample_needed()` stepped through the block frame by frame to count the input it takes, even when the
resampler passes through (§2), where the answer is the block's own length; it now returns that at once. The count is
the same either way (a step of 1 and a phase of 0 take one frame each). Nl3Alike's and TiAlike's MPC builds go
through it every block.
