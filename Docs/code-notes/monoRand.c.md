# monoRand.c

The randomizer of 303Alike's and 101Alike's sequencer: GEN, MODIFY and UNDO, written for these plug-ins.
It runs on the editor's thread, on the editor's copy of the pattern
(monoSeq.c.md §6). The code points here as `// notes §k`.

## 1. Settings, parameters and the generator

`MRAND_PARAM_ROWS(f)` gives a plug-in its rows, ids `f + eMrand*`:

| Parameter | Default | |
|---|---|---|
| Root | E1 (40) | where the notes centre; also the keys' transpose origin (monoSeq.c.md §6) |
| Low Key, High Key | E0 (28), E3 (64) | the notes allowed lie between them, either way round |
| Density | 70 % | the chance a step plays |
| Accent | 25 % | the chance a sounding step is accented |
| Slide | 20 % | the chance a sounding step slides |
| Ties | 10 % | the chance a sounding step after a sounding one is a tie |
| Octave | 15 % | the chance a note jumps an octave |
| Spread | 40 % | how far from the root the notes wander |
| Pitch, Gate, Accent, Slide | On | which parts of a step GEN and MODIFY may change |
| Scale C .. B | E minor | the twelve pitch classes allowed |

Notes are named with C3 = 60 (`mrand_note_name`). `mrand_settings` reads all of these from the panel's values.

The generator is SplitMix64, seeded per instance from its address and the time, so two instances do not make the
same patterns. Nothing here needs repeatability.

## 2. GEN

GEN writes the variation shown, or the steps selected (any run, across variations), step by step:

- Gate: the first step of a variation plays whenever Density is above 0, so a pattern never starts on a rest; the
  others play with Density's chance. A playing step after a playing one is a tie with Ties' chance.
- Pitch: the notes allowed are those lit in the scale between Low Key and High Key (the root alone if none is). The
  note is chosen around the allowed note nearest Root: within `round(Spread x 7)` allowed notes either side, evenly,
  except that at low Spread the root itself comes up more often (an extra `0.35 x (1 - Spread)` of the time). Then
  Octave's chance moves it an octave up or down, if that stays within Low..High (the other way if not). A tie takes
  the previous step's note.
- Accent and Slide: only on sounding steps, with their chances.

A part switched off under RANDOMIZES keeps what the step had.

## 3. MODIFY

MODIFY changes about 30 % of the steps (`MODIFY_SHARE`), each a little:

- a quarter of those (`MODIFY_FLIP`) flip between note and rest (ties are left alone);
- a note moves one allowed note up or down, then perhaps an octave (§2);
- accent and slide are drawn again with their chances.

## 4. UNDO

Each GEN or MODIFY first keeps the variations it is about to change (`tMrandUndo`: the pattern before, and a mask
of the variations), in a ring of 64. UNDO puts back the masked variations of the newest and drops it. Hand edits in
between are not undone: UNDO restores only what the randomizer changed, and wipes hand edits made since to those
variations, which is the price of its being one step back.

## 5. Scales

The scale presets are the familiar ones, as interval sets from the root: Chromatic, Major, Minor, Dorian, Phrygian,
Mixolydian, Harmonic Minor, Minor and Major Pentatonic, Blues. `mrand_scale_mask` turns one into the twelve pitch
classes from Root's pitch class; the editor writes those into the twelve Scale parameters, which stay editable key
by key.
