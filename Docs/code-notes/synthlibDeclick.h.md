# synthlibDeclick - notes

## 1. Declicking a jump

An oscillator whose phase is set back while its voice still sounds jumps from one value to another within a
sample: a step, heard as a click, which an oscillator band-limited only at its own wrap does nothing to soften. The
declick takes the step out and lets it back in slowly: at the sample after `synthlib_declick_mark()`, an offset
makes the output equal the last one put out, and the offset then decays by `exp(-1 / (seconds x rate))` a sample,
1 ms by default (`SYNTHLIB_DECLICK_SECONDS`). What is left of the jump is a smooth exponential, below the band a
click lives in. It costs a multiply and an add a sample.

Run it on each oscillator's output (or on a voice's oscillator mix where nothing between reads the oscillators
apart), at the rate that signal runs at - an oversampled oscillator at its oversampled rate. Run it on every sample,
not only after a jump, so `last` is always the output just made. A jump from silence needs no declick, but marking
one costs nothing: the offset decays under an amplifier that is still closed.

First users: the Osc Reset switch of ProphAlike, Z1Alike, Pulse2Alike and VoyAlike (2026-12-19), which restarts a
sounding voice's oscillators on a new note.
