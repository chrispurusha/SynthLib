# sampleSets.c

Sample sets: a drum's hits rendered ahead on a worker thread, held in memory, and played at random in place of a costly
voice. First users the x0x drum machines' circuit voices (2026-12-21), after OneShot's
renders from memory.

## 1. The worker

One thread per instance, made by `sset_create()` and stopped by `sset_free()`. It renders what the audio thread asks for
(§2), adds renders to the sets taken most lately (§4), renders afresh a set whose voice's settings have moved, evicts
the least recently taken sets over the budget (§5), and frees what no hit can still reach (§3). Idle it waits on a
condition the audio thread signals when it asks for a set, without taking the lock: a signal lost in the gap before the
wait costs at most that wait. The wait is 3 ms after work and doubles to 50 ms, since a voice's settings moving (§4) signals
nothing; with the sets off it is 0.5 s. Until 2026-12-23 it slept 3 ms always, 265 wakes a second and 0.9% of a core for an
idle kit; now about 20 and under 0.1%.

## 2. Taking a hit

`sset_take()` looks up the set for a voice, alternate and velocity (a key each, 2 x 128 per voice). With a set whose
signature is the caller's it counts a reference and hands back one render at random from those ready, never `avoid`
(the one just played) while there are two or more. Otherwise it returns false, and the caller plays its live voice;
the key goes into a lock-free ring for the worker, once until the worker answers. `sset_release()` gives the hold
back when the hit ends. Nothing on the audio thread allocates, locks or waits.

## 3. Freeing safely

A set leaves the table by an atomic exchange and goes on the worker's retired list, stamped with the epoch:
`sset_block()` counts up at the start and end of every render, so an odd epoch means the audio thread was inside one.
A set is freed once no hit holds it and either it left between renders or the render it left during has ended: any
`sset_take()` that could still have read the old pointer lies inside that render, and has counted its reference by its end.

## 4. Building a set

The first render is published at once, so a voice stops costing as soon as one render is ready; the worker then adds
renders one at a time, up to the set's size, to the set taken most lately. A render's count is stored
with release order after its data, so a reader sees only whole renders. A second render identical to the first marks
the set as one-only (a voice with no noise or free-running oscillator). The render callback returns the signature of
the settings it rendered with; a render whose signature differs from its set's makes a fresh set.

## 5. Memory

`budget` bytes at most; over it, the least recently taken sets go first. A busy drum kit at two
velocities holds about 42 MB.

## 6. A voice's record (2026-12-21)

`tSsetRow` holds what a voice's circuit was last given: up to `SSET_ROW` numbers, the caller's bits saying which kinds were
given, and a signature (FNV-1a over both). The engine writes it with `sset_row_put()` wherever it sets the live circuit
up, on that one thread; the worker reads a whole row or none through its sequence count (`sset_row_read()`), and
`sset_row_sig()` is the signature a set is filed under. Where in the row each value goes, and what the bits mean, is the
engine's: it replays them into its own shadow circuit.

## 7. A sound's playback (2026-12-21)

`tSsetSound` is one sound playing from a set and the one it cut, which fades out (the caller's `cutFade`, 5 ms in the
drum engines) rather than stopping dead. `sset_sound_start()` takes a render (false: play the circuit instead),
`sset_sound_step()` gives one sample and says whether it still sounds, `sset_sound_fade()` makes both fade from now (a closed hat
choking an open one) and `sset_sound_cut()` stops both at once (hats that are one circuit). The engine keeps its own
bit of which voices are playing, and its own rules for which hits may come from a set.

## 8. A machine too slow for the voice itself (2026-12-25)

On an Akai MPC the circuits cannot be played live at all: with several sounding they cost more than half a core of a fast Mac. There the caller
asks for `sset_nearest()`: a hit whose set is not ready is still asked for, and meanwhile takes the nearest set there is for the same sound -
the closest velocity, whatever settings it was rendered with. `sset_ask()` has sets made before the first hit. Until a sound's first render
is ready `sset_take()` returns false, and the caller plays nothing. Off, nothing changes: a render whose settings moved is never used.
