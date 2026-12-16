# meterView.c

## 1. The meter's reading (2026-12-12)

Peak, in dBFS from -48 to 0. It rises at once to any peak and falls at 24 dB a second; a held peak sits for 1.2
seconds, then follows the reading down. The plug-in's clip lamp stays as it was: the meter shows level, the lamp
what crossed full scale.

A meter is usually zeroed memory, and zero is 0 dBFS: before 2026-12-15 a panel opened with every meter at full scale,
falling for a second or so. The first update now starts it from the floor.

## 2. The drawing

Upright LED segments of 2.5 points in a sunk frame, as the envelope drawing's: green, amber from -12 dB, red from
-3 dB. Unlit segments show their colour dimmed; lit ones carry a highlight at the upper left, the one light source
the knobs and buttons have.

## 3. The oscilloscope

One cycle, steady. Its height is in proportion to the level (2026-12-15, owner: "when the output gets quieter, we
should be able to see that"): the trace is scaled to a level held per tap, which rises at once to any louder cycle
and falls by 2 dB a second, so the loudest cycle lately fills the height and a note fading away shrinks, while a
sound held steady still fills it and a quiet sound alone grows to fill it within a few seconds. Before, every
cycle was scaled to fill the height, and a release looked the same as a held note. The cycle's length is
found by autocorrelation of the newest 1024 samples, searched within 8 % of the held note's period and, failing a
good match (0.8), of its multiples up to four - so a detuned, octave-down or synced sound still repeats. The cycle
drawn starts at the newest rising zero crossing one cycle back, interpolated between samples, which is what keeps it
still from frame to frame. With no note to go by (period 0 - G2Alike, whose patches need not follow the keys) the search is free: the
correlation over the newest 512 samples, every second lag from 16 to 3000, and the cycle is the first peak above
0.8 after the correlation has once gone negative, refined to the sample at full width. The check for a peak comes
before the dip is noted, or a high note whose first lag is already past its dip takes the starting value for a peak
(found 2026-12-12: 1 kHz read as 12 samples). Checked on sines, detuned saws, a pulse with a third and two partials
from 55 Hz to 1 kHz. With silence only the centre line is drawn. With sound but no cycle found - a chord on a
poly pad, noise, a sweep, a note's first moments - it draws a free-running window of the newest 1024 samples,
started on a rising zero crossing, rather than nothing: before 2026-12-12 it blanked, and on a pad (CT's Chris Pad,
held chords) the scope came and went with every frame where the correlation missed.

The tap read is 4096 samples, so the lowest cycle found is about 800 samples (below 60 Hz at 48 kHz) four times
over, or one cycle of about 3000 samples.

## 4. Levels

`tSynthLibLevels` is one output as a panel owns it: the tap and the left and right meters that read it.
`synthlib_levels_draw()` takes the peaks, moves the meters and draws the oscilloscope with the two meters at its
right, in the rectangle given. G2Alike's top bar uses it; the Alikes, which have a voices meter too, draw the parts.

## 5. Worth another frame (2026-12-12)
`synthlib_levels_moving()` is true while the tap has had sound since its peaks were last taken, or either meter or
held peak still stands above the floor. A panel that draws only on demand asks for a frame while it is true, so the
scope keeps moving and the meters fall back to the floor after the sound stops, then the frames stop.
