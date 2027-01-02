# fxModules - the effects of the x0x reproductions

Stand-alone C modules for the effects of 303Alike, 101Alike, 808Alike and 909Alike. Each is plain C with no
globals: its own struct, `init` / `set_rate` / `reset` / setters / `process`, and nothing from the plug-in layer, so
any engine can run it at any rate it chooses. They are voiced by ear and measurement: the structure of each is our
own, and a handful of voicing values in each was fitted to how the instruments sound.

| Module | What it is | Used by |
|---|---|---|
| `fxDrive` | Six drive types with Tone and Depth | 303Alike |
| `fxDelay` | Six delay types: echo, ping-pong, chorus, stereo chorus, flanger, echo with chorus | 303Alike, 101Alike (echo) |
| `fxTone` | A two-way tone control | 101Alike, and inside `fxDrive` |
| `fxCrusher` | Sample-and-hold with coarse steps | 101Alike |
| `fxReverb` | A small plate-like reverb | 101Alike |
| `fxVoiceDrive` | A drum voice's gain into a soft ceiling | 808Alike, 909Alike (one per voice) |
| `fxFilters.h` | The small filters and helpers the others share | all |

Every knob is the panel's 0..255, so a panel passes its value straight through.

## Shared parts

`fxFilters.h`: a trapezoidal one-pole, a transposed direct-form biquad with the usual low-pass, high-pass and peak
designs, a cubic and a linear read from a power-of-two ring, a one-pole glide, a triangle, a noise source.

**§S1 Two-pole low-pass.** `fx_biquad_two_pole()` has no zeros: its poles sit where an analogue two-pole's land at
the running rate (matched pole placement) and its gain is one at DC. Unlike the bilinear design it does not pin the
response to zero at half the rate, which is what the echo's darkening needs.

**§S2 Shelves.** The shelves are first order with a fixed pole; the gain moves the zero. A low shelf has the gain at
DC and one above, a high shelf one at DC and the gain above. A tone control built from them, whose gain is linear in
the knob, has a corner that moves with the amount, as a passive tone stage's does.

**§S3 Ramp.** `tFxRamp`: a gain on its way to another in a set number of samples, evenly in decibels (from or to a floor of
-80 dB when one end is silence), then exactly there. Two gains in series that change together and take the same time
keep their product between its two ends; a pair of one-pole glides, one up and one down, swells between them.

## fxDelay

`fx_delay_set(type, time, level, sync)`, `fx_delay_set_tempo(bpm)`, `fx_delay_set_voice()`,
`fx_delay_set_smooth()`. Mono in, stereo out, dry included. The lines are allocated at `init` for `maxSeconds`
(4 s covers a whole note at 60 BPM); `set_rate` reallocates if they grow, so neither belongs on the audio thread.

**§D1 Echo.** Time 0..255 runs a decade from 10 to 800 ms: `floor(10 + 790 (10^(t/255) - 1) / 9)` whole
milliseconds. The echo returns through a loop that loses 7.4 dB a pass, with a gentle high-pass (56 Hz) and a
first-order all-pass (79 Hz) in it; the all-pass turns the bass of each repeat round, so repeats thin out the way a
tape loop's do rather than just getting quieter. The loop reads two samples (at 96 kHz) later than the echo. What
is heard of the line goes through the two-pole low-pass of §S1 (3.38 kHz, Q 0.77), outside the loop: each repeat is
equally dark, the first included. Level scales the echoes linearly; 255 is unity.

**§D2 Sync.** With Sync on, Time picks one of 16 note values, 1/32 at 0 and then one per 17 steps: 1/32, 1/16T,
1/32., 1/16, 1/8T, 1/16., 1/8, 1/4T, 1/8., 1/4, 1/2T, 1/4., 1/2, 1/1T, 1/2., 1/1. The time is taken from the
host's tempo. Sync applies to the echo types only; the chorus types read Time as a rate.

**§D3 Pan Delay.** The left side hears the line at the set time, the right at 255/512 of it, both at twice the
echo type's level. The loop is the echo's.

**§D4 Chorus, Stereo Chorus, Flanger.** A triangle sweeps a modulated delay. Chorus: 10.02 ms plus a swing of
up to 7.5 ms (Level) each side of its centre, the two sides in opposite phase; rate `0.0637 x 2^(11 t / 255)` Hz.
Stereo Chorus: the left is the dry signal and the right the swept one, each at +3 dB. Flanger: mono, the delay
`depth x (0.505 + 8.29 u^1.63)` ms over the triangle's travel u, rate `0.0040 x 2^(12 t / 255)` Hz, with strong
positive feedback (0.78) and the dry signal slightly lowered as the wet rises. In all three the effect fades in over
Level 0..8, and Level 0 is a bypass whose lines keep running, so turning it back up does not click.

**§D5 Delay+Chorus.** The echo of §D1, then a fixed slow chorus (0.285 Hz, 3.8 ms swing) over the dry signal and
the echoes together, in stereo.

**§D6 Smooth.** On (the default), a change of time glides over 60 ms instead of jumping, so turning Time while a
line rings bends its pitch instead of clicking. Off jumps. The time is a 64-bit number while it glides: in 32 bits
the steps near the end were too small to register, and the echo stopped short of its setting, by up to 5.6 samples at 48 kHz and 22.5 at 96 kHz.

**§D8 The mono synthesizer's echo.** `eFxDelayVoiceMono` is 101Alike's Delay: the same line, loop and time law,
with more repeats (4.5 dB a pass, no all-pass), a darker read (a bilinear low-pass at 3.15 kHz, Q 0.7) and the time
taken exactly as the knob says. Mono; use the echo type only.

## fxDrive

`fx_drive_set(type, tone, depth)`, `fx_drive_set_antialias()`, `fx_drive_set_input_scale()`. Mono, in place.

**§R1 The stage.** Every type is the same chain with its own values: a first-order high-pass, a peak filter that
sets what the clipper hears, a gain, a clipper with a bias (its asymmetry, which is where the even harmonics come
from), a clean path summed back in, a second peak filter and a first-order low-pass, the type's level, the tone, and
the dry mix. Overdrive, Fuzz, Drive and Compressor clip hard and round the corners with a cubic
(`1.5c - 0.5c^3`); Distortion and Metal use a softer knee whose hardness is part of their voicing.

**§R2 Depth.** Depth raises the gain on a curve that is steep towards the top
(`ln gain = a + b u + c u^4`) and sets the level a little (a quadratic). Over its first quarter it also fades the dry
signal out: the driven share is `ln(1 + 10 v) / ln 11`, v = 4 x Depth / 255 at most 1, so Depth 8 is mostly clean
and Depth 64 fully driven. Depth 0 is a bypass. The Compressor reaches its full setting at Depth 64.

**§R3 Tone.** After the level, a crossfade toward one of two shelves, the knob signed about its centre
((t - 127)/127 below 128, (t - 128)/127 from 128 up): a bass shelf with its pole at 256 Hz below the centre, a
treble shelf with its pole at 4.07 kHz above it, each up to +12 dB at the end. It is `fxTone` with these values.

**§R4 Units.** The module's unit is the instrument's output at full Volume with no drive (a note-36 saw with the
filter open peaks near 0.49). The drive sits before the Volume, so a caller whose voice is louder or quieter than
that sets `fx_drive_set_input_scale()` to the ratio; the default is the one measured.

**§R5 Anti-alias.** On (the default), the whole stage runs at twice the caller's rate, between two half-band
filters (a 31-tap windowed sinc computed at `init`), so the harmonics the clipper makes above the caller's half rate
are filtered rather than folded back. It adds `fx_drive_latency()` samples. Off runs at the caller's rate with no
latency.

**§R6 Type changes** clear the filters and take the new gain at once.

## fxTone

**§T1** `fx_tone_set(t)`: 0..255, flat at 127 and 128. Below the centre a bass shelf, above it a treble shelf, the
gain rising linearly with the distance from the centre (§S2). Voiced as the mono synthesizer's tone: bass pole
253 Hz, up to +11.8 dB; treble pole 3.9 kHz, up to +11.6 dB. `fx_tone_voice()` sets other corners and gains.
Mono, in place.

**§T2** The drive's tone (§R3) is the same stage with 256 Hz and 4.07 kHz, 12 dB each.

## fxCrusher

**§C1** `fx_crusher_set(amount)`: 0 is off. The signal is held at a rate that falls with the amount,
`exp(8.839 - 0.00749 v - 5.74e-6 v^2)` Hz (about 6.9 kHz at 1 to 690 Hz at 255), and each held value is rounded to
1/128 of full scale. The held steps go through two gentle one-poles (14 kHz). Below 32 the crushed signal is mixed
in proportionally, so the first steps of the knob are a blend.

**§C2** `fx_crusher_set_full_scale()`: the level the 128 steps are counted from, in the caller's units.

## fxReverb

`fx_reverb_set(amount)`, `fx_reverb_set_decay()`, `fx_reverb_set_rich()`. Mono in, stereo out, dry included.

**§RV1** A 52 ms pre-delay, a low-pass (13 kHz) and a high-pass (40 Hz), four series all-pass diffusers, then
eight delay lines (32..67 ms) mixed by an 8-point Hadamard matrix. Each line's loss is set from its length so the
tail falls 60 dB in 2.6 s at every frequency. The knob sets only the wet level, on a curve that is gentle at the
bottom and steep at the top (`0.15 (0.076 u + 0.544 u^3.54)`).

**§RV2** The two outputs are different sign patterns of the eight lines, mixed with a little of each other (0.05)
for a correlation near zero but not below it.

**§RV3** Rich (off by default): two lines are swept slowly (0.31 Hz, 0.45 ms) in opposite directions, which
breaks up the metallic ring a fixed network has on long sustained notes. It does not change the level or the decay.

## fxVoiceDrive

**§V1** `fx_voice_drive_set(gain)`: the panel's Gain 0..255. The gain applied is twice the dB the panel shows:
`(g - 128) x 80/128` dB below the centre and `(g - 128) x 40/128` above, so +39.7 dB at 255; 0 is silence. Then
a soft ceiling: linear up to 0.7 of it, a quadratic knee to 1.3, flat above. Static, so it is cheap enough for
eleven voices. A new gain is reached over 10 ms
(`FX_VOICE_DRIVE_GLIDE_S`, §S3); a level after it that can change with it should take the same time.

**§V2** `fx_voice_drive_set_ceiling()`: the ceiling in the caller's units. Measured, it is 0.351 of full scale at
the plug-in's output with the voice's Level at 255 and centre pan (0.210 at the default Level): the stage sits
before Level and Pan, so set the ceiling to the level in the voice's own units that comes out as 0.351 at Level 255.

**§V3** Anti-alias (on by default): the ceiling is evaluated in its first-order antiderivative form, which removes
most of the folding of a hard-driven voice at no extra rate. By itself it averages neighbouring samples even where the
curve is straight, -2 dB at 20 kHz at 96 kHz, so a one-pole inverse (`TOP_POLE`) puts the top back there: within 0.16 dB to
20 kHz. It fades out over the knee, and the result is held at the ceiling, which the inverse would otherwise overshoot by up to
6 dB on a hard-driven edge. Folding of a 5 kHz sine at Gain 255: -34.6 dB, against -15.2 dB with it off (the plain curve).

## Order and rates

- 303Alike: voice, `fxDrive` (mono, before the Volume), Volume, `fxDelay` (mono in, stereo out).
- 101Alike: voice, `fxTone`, `fxCrusher`, Level, `fxDelay` (mono echo voice), `fxReverb` (it hears the echoes).
- 808Alike, 909Alike: each voice, `fxVoiceDrive`, Level, Pan.

All of them run at the engine's rate. The voicing values are rate-independent (corners in hertz, times in ms) and
were measured at 96 kHz.
