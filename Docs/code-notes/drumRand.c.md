# drumRand.c

The drum machines' randomizer: GEN, MOD and UNDO for `drumSeq`'s patterns. Ours (2026-12-21), written for 808Alike and 909Alike.

## 1. Roles

A product names each track's role: kick, snare, clap, rim, tom, closed hat, open hat, crash, ride or cowbell. A role is
a table of our own:

- `w[16]`: how much a hit belongs on each step of a bar (the kick on the beats, the snare and clap on two and four,
  the hats on the eighths, the toms towards the bar's end, the crash on the one).
- `perBar`: the hits in a bar at Density 50.
- `rolls`: the share of hits that Rolls 50 makes a roll or flam.
- `divides`: a hat or ride rolls by dividing the step (2, 3 or 4 hits); the others flam, or now and then double.
- `anchor`: the steps the drum keeps while Variation is under 60 % and Density at least 15 % (the kick's one, the
  snare's two and four).

The three toms share a role; the 808's cowbell has its own, the 909's ride its own.

## 2. The generator

xorshift32, seeded per instance from its address and the time. Not repeatable across sessions, by design: GEN is a
source of ideas, and UNDO is the way back.

## 3. GEN

For each targeted track, each step up to its last is a hit with probability n x w' / sum(w'), where w' mixes the
role's weights with a flat 0.5 by Variation (0 the role's own, 100 % flat) and n is perBar x 2 x Density over the
track's length. So Density 50 gives about perBar hits a bar, 100 % twice that, whatever Variation does to where they
fall. Anchored steps always play. An open hat clears a targeted closed hat on its step, as the instruments' hats cut
each other.

## 4. A new hit

A new hit is normal, or soft with probability Soft x (1 on an off-beat step, 0.35 on the beat); an anchored hit is
never soft. A normal hit is accented with probability Accents x 0.4 x the step's weight. Then, with probability Rolls
/ 50 x the role's share (at most 0.9), a roll: divided for a dividing role (2 hits half the time, 3 a fifth, 4 the
rest), else a flam (65 %) or two hits. The total-accent row, when targeted, is rolled after the tracks: a step with any
hit is accented with probability Accents x 0.75 on the beat, 0.35 on the eighth, 0.1 and 0.15 on the sixteenths.

## 5. MOD and UNDO

MOD changes what is there: an empty step gains a hit at a tenth of GEN's chance; a hit that is not anchored moves a
step early or late onto an empty one (12 %), drops out (8 %), turns soft or normal (10 %), or gains or loses its roll
or flam (Rolls). The total-accent row flips 8 % of its steps. Each GEN or MOD saves the variation it writes first, up
to 32 variations; `drand_group()` marks the start of one press, so a GEN over a selection spanning several
variations is undone as one.

## 6. Targets

The user picks which tracks GEN and MOD write, a bit a track in a bitmask, with the total-accent row's bit after the
tracks (bit `tracks`). Untargeted tracks are left exactly as they are. The plug-ins keep the mask in a hidden
parameter (Random Targets, 0..4095, all set by default), so it is saved with the project and can be automated.
