# synthlibStretch.c - time stretching that leaves the attacks alone

A phase vocoder that reads the sound directly. Two ways in: a whole sound at once (section 7), or as it plays, by whoever walks the sound from
attack to attack.

## 1. The time map

An attack, and 0.3 of a frame either side of it, is played at its own speed with its phases untouched; only what is between attacks is
stretched, by as much more as makes up the difference. So a hit keeps its shape, and the next one is on its beat exactly: there is no drift to
take back. The frame's length, 2^9 to about 93 ms, follows the gap between attacks. At the clip's own tempo the output is a copy of the file.

A long gap may be given places to go by on the way (`synthlib_stretch_by`), for a sound whose tempo is not even.

## 2. The phases

Each bin's phase is carried on from its strongest neighbour, in time or in frequency, strongest first (a heap), so partials keep together
without peaks being picked. Both channels are turned by the same amount, which keeps the stereo picture.

## 3. Against Rubber Band

Rubber Band's R3 engine did this until 2026-12-22. Measured on 28 drum one-shots, offline, Rubber Band / this:

| Length | Colour error, dB | Level error, dB | Decay's shape, dB | First 6 ms, peak error, dB |
|---|---|---|---|---|
| x0.5 | 2.48 / 1.73 | 1.81 / 0.89 | 3.27 / 3.63 | 3.54 / 0.52 |
| x0.8 | 1.25 / 0.58 | 0.84 / 0.27 | 3.89 / 4.72 | 2.09 / 0.22 |
| x1.25 | 1.06 / 0.69 | 0.55 / 0.34 | 1.86 / 2.06 | 3.17 / 0.43 |
| x2 | 1.60 / 1.60 | 0.79 / 0.64 | 2.00 / 2.07 | 5.83 / 2.36 |
| x4 | 2.23 / 2.78 | 1.09 / 1.13 | 2.13 / 2.41 | 8.20 / 2.08 |

About 0.9% of real time a sound against 2 to 6%. Over 38 longer recordings stretched there and back this was the closer on all 38. Behind at x4 in
colour, mostly on kicks: see section 4.

## 4. Next

One frame length serves the whole sound, where a kick wants a long one for its tone and a short one for its click: a frame for each part of the
spectrum is what to try.

## 5. Long stretches

Three things, all measured (2026-12-22):

- **Frames that disagree lose level.** Noise in one frame does not line up with the frame before, and four such frames add to 3.1 dB less than
  a copy. How far the last frame and this one agree is measured band by band, and the frame is raised by what the disagreement loses: 1 /
  sqrt of the sum over lags j of lap[j] x agreement^j. Nothing changes where they agree, so a copy stays a copy.
- **How close to an attack the stretching may begin.** 0.3 of a frame rather than 0.4 is better on longer recordings too: of 38 recordings stretched there and
  back, nearer on 36 and further on 1. At 0.2 a frame near the attack is moved, and the attack goes soft.
- **The frame.** From x1.75 a sound has its own (`synthlib_stretch_frame`): of 23, 46 and 93 ms the one that gathers its energy into the fewest places, by
  Renyi's entropy of order 3: long for a bell or a bass, short for a snare. Found once, as the file is read, in about 3 ms. For smaller
  changes the long frame is the better one even for drums, so there it stays.

## 6. The attacks

An attack is where the level of the differences between samples (an attack is brighter than what it breaks into) climbs 0.7 nepers over the
louder of what has just been, no two closer than 45 ms, placed where the sound starts to show.

## 7. A whole sound at once

Two stretchers take turns, one to each attack. The next one comes in 5 ms before its attack and is there when the attack is, so the attack
itself is a copy; where that would begin before the sound does, nothing is mixed in. It may
begin part way: the caller passes the whole sound and says where, as a sound cut there would ring at the edge. The pitch is changed by reading what is stretched faster
or slower, so the stretch asked for is longer or shorter by as much, with a kernel that keeps out what would fold back. While playing, a stretch
may not run faster than 4 times; here, 16.
