# synthlibSynthParts.h

Small functions that several synthesizer plug-ins had each written out word for word (gathered 2026-12-24). All are
`static inline`, with no state of their own.

## 1. The clock
`synthlib_now_seconds()` is seconds on the monotonic clock, for measuring how long ago something was. Its zero means
nothing.

## 2. Counting silence
`synthlib_count_quiet()` is given the count so far and one block of output, and returns the new count: the block's
frames are added when its peak stayed under `quietBelow`, and any louder block starts it again from 0. A plug-in with
nothing sounding can stop rendering once the count is longer than any echo's gap.

## 3. A control's glide
`tSynthLibSmooth` takes a control to its new value in a straight line over `SYNTHLIB_SMOOTH_S`, 43.7 ms (2048 samples at
46875 Hz), so a stepped dial or controller is not heard as steps. The first value is taken at once. `toward` sets the
target, each time it is known; `advance` moves on by a block and returns the value. All zero is the state at rest.

## 4. Noise
`synthlib_next_random()` is a 32-bit xorshift (13, 17, 5) scaled to -1 to 1. The caller owns the seed, one for each
voice or use; 0 would stay 0 for ever.

## 5. Velocity
`synthlib_velocity_level()` is the level a velocity gives at a bipolar amount, 64 being none. Upwards, the level
fades from 1 to the curve, 0.0157 + 0.98 v³; downwards, the curve is taken from 1, so a hard note is the quiet one.

## 6. Values as text
Each keeps about three figures and changes unit where the shorter form would round up into the next: 999.5 ms is
"1.00 s". `synthlib_db_text()` takes a gain, not decibels, and gives "0.0 dB", never "-0.0 dB"; `synthlib_signed_text()`
always shows a sign, but on zero.
