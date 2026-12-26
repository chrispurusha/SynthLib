# synthlibStretch.c - time stretching that leaves the attacks alone

A phase vocoder that reads the sound directly. Two ways in: a whole sound at once (section 7), or as it plays, by whoever walks the sound from
attack to attack.

## 1. The time map

An attack, and 0.3 of a frame either side of it, is played at its own speed with its phases untouched; only what is between attacks is
stretched, by as much more as makes up the difference. So a hit keeps its shape, and the next one is on its beat exactly: there is no drift to
take back. The frame's length is the sound's own (section 4), less where attacks are close together. At the clip's own tempo the output is a copy of the file.

A long gap may be given places to go by on the way (`synthlib_stretch_by`), for a sound whose tempo is not even.

## 2. The phases

Each bin's phase is carried on from its strongest neighbour, in time or in frequency, strongest first (a heap), so partials keep together
without peaks being picked. Both channels are turned by the same amount, which keeps the stereo picture.

## 3. Measured

On 28 drum one-shots, stretched whole (2026-12-22):

| Length | Colour error, dB | Level error, dB | Decay's shape, dB | First 6 ms, peak error, dB |
|---|---|---|---|---|
| x0.5 | 1.73 | 0.89 | 3.63 | 0.52 |
| x0.8 | 0.58 | 0.27 | 4.72 | 0.22 |
| x1.25 | 0.69 | 0.34 | 2.06 | 0.43 |
| x2 | 1.60 | 0.64 | 2.07 | 2.36 |
| x4 | 2.78 | 1.13 | 2.41 | 2.08 |

About 0.9% of real time a sound. The figures are from before section 4.

## 4. The frame, and what a sound is (2026-12-26)

No frame suits every sound, so a sound is stretched as one of five materials, and `synthlib_stretch_frames` gives the frame for each:

| Material | Frame | For |
|---|---|---|
| Auto | 46 or 93 ms | judged by the sound |
| Drums | 46 ms | hits, loops, percussion |
| Solo | 23 ms; 46 where 1% of the energy is below 170 Hz, 93 where a quarter is | one voice or one note at a time |
| Tonal | 93 ms | chords, pianos, basses |
| Pad | 186 ms | long and slow, with nothing struck in it |

Measured on 102 recordings (drum loops, hits, basses, keys, voices, pads) stretched to x0.5, x0.8, x1.25, x2 and x4, on the same ones brought back
to their own length, and on eight made sounds whose stretched form is known:

- **Drums** in 46 ms are 0.5 to 0.7 dB nearer than in 93, and a kick up to 0.8 dB. 23 ms is no better, and spoils a low kick.
- **Chords, basses and pads** are 0.6 to 2 dB worse in 46 ms than in 93. 186 ms takes a further 0.2 to 0.4 dB off a pad and a chord, but costs a kick 1.3.
- **One high voice** gains as its frame shortens: 1.8 dB at x4 in 46 ms, 2.7 in 23. Below 170 Hz a 23 ms frame cannot tell one harmonic from the next.
- **Auto** takes 46 ms where the energy is gathered as well there as in 93 (Renyi's entropy of order 3, less than 0.9 bits worse) and there are at least
  1.5 attacks a second, or where it is gathered better there outright. The threshold came from 51 of the recordings and held on the other 51. Without the attacks
  two voices beating against each other pass for drums. Before this every stretch under x1.75 was in 93 ms, and longer ones went down to 23.

Tried and not kept, for want of a gain:

- a short frame above 1.5, 3 or 5 kHz and a long one below: drums there gain less than from 46 ms throughout, at 1.5 times the work;
- ringing and struck parts separated by medians and stretched apart: worse nearly everywhere, at ten times the work. What leaks between them no longer adds up;
- noise given random phases: no nearer, and more is lost on the way back;
- the phase slope scaled by the stretch: worse;
- overlapped grains laid where the wave fits best: good for a single low note, 0.3 to 1.3 dB worse for the rest.

## 5. Long stretches

Two things, both measured (2026-12-22):

- **Frames that disagree lose level.** Noise in one frame does not line up with the frame before, and four such frames add to 3.1 dB less than
  a copy. How far the last frame and this one agree is measured band by band, and the frame is raised by what the disagreement loses: 1 /
  sqrt of the sum over lags j of lap[j] x agreement^j. Nothing changes where they agree, so a copy stays a copy.
- **How close to an attack the stretching may begin.** 0.3 of a frame rather than 0.4 is better on longer recordings too: of 38 recordings stretched there and
  back, nearer on 36 and further on 1. At 0.2 a frame near the attack is moved, and the attack goes soft.

## 6. The attacks

An attack is where the level of the differences between samples (an attack is brighter than what it breaks into) climbs 0.7 nepers over the
louder of what has just been, no two closer than 45 ms, placed where the sound starts to show.

## 7. A whole sound at once

Two stretchers take turns, one to each attack. The next one comes in 5 ms before its attack and is there when the attack is, so the attack
itself is a copy; where that would begin before the sound does, nothing is mixed in. It may
begin part way: the caller passes the whole sound and says where, as a sound cut there would ring at the edge. The pitch is changed by reading what is stretched faster
or slower, so the stretch asked for is longer or shorter by as much, with a kernel that keeps out what would fold back. While playing, a stretch
may not run faster than 4 times; here, 16.

## 8. Loops, sides kept together, and one stretcher for many sounds (2026-12-26)

For a sampler, whose sounds go round while a key is held. A sound with a loop is read as if it were written out for ever, so nothing is joined at
the loop's end: positions given to `synthlib_stretch_start` and `_aim` simply go on past it. `synthlib_stretch_render`, `_frames` and `_attacks` do not
look at the loop, and want their sides apart. `synthlib_stretch_sound` gives a stretcher another sound without asking for memory, so a voice's can be made
before it plays; a frame longer than it has room for is cut to what it has.
