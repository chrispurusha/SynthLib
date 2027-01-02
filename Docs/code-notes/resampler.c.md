# resampler.c notes

The longer comments from `resampler.c`, moved here 2026-09-12 so the code reads cleanly. The code points at each as `// notes §k`. Verbatim and in file order; each is titled by what it documents.

## 1. in `resampler_process()`

Compact: discard input the filter can no longer reach, keeping HALF_TAPS - 1 frames of
history behind the read point. The memmove is a few hundred frames per callback, which is
nothing beside the filter itself, and it keeps the buffer a plain linear array - the taps
can then be indexed directly with no wrap test in the innermost loop.

## 2. `stereo_sum()` (2027-01-02)

Two channels are nearly every use, and the general loop left the compiler unable to keep both sums in registers. Written
for two, and allowed to add in any order, it takes 16 ns a frame in place of 57 on Apple silicon and 29 in place of 56 on
Intel, with the same error (-103.7 dB on the test signal).
