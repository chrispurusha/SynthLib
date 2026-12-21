# drumSeq.c

The drum machines' step sequencer: the pattern, its timing and the plug-in side of it. Ours, designed for 808Alike and
909Alike (2026-12-21). It names no product and no voice: a product gives it a track count and turns a track into a key.

## 1. What it is

Up to 16 tracks (a product plays fewer: 11 in both), 16 steps to a variation, 8 variations A-H. The variations
marked in `chain` play in turn, A first; a track plays its own steps through each in turn. Every block, the audio
thread asks `dsq_block()` what plays in the block and gets back events, each a track, a velocity and the block's
sample it falls on, sorted by sample.

## 2. The pattern

`tDsPattern` is plain bytes, saved and copied whole:

- `step[v][track][s]`: one byte a step. Bits 0-1 its level (off, soft, on), bit 2 its accent, bit 3 a flam, bits 4-5
  the number of hits less one (1 to 4 hits dividing the step).
- `accent[v]`: the total-accent row, a bit a step.
- `last[track]`: the track's last step, 0..15. Each track loops its own length, so tracks of different lengths drift
  against each other until the chain comes round again.
- `scale[track]`, `shuffle[track]`: 0 follows the pattern's (the dials), else the track's own (scale + 1, or 50..75 %).
- `chain`: the variations played, a bit each, never 0.

## 3. A step's length

Scale gives a step's length in quarter notes: 1/16 0.25, 1/32 0.125, 1/8 triplet 1/3, 1/16 triplet 1/6. Track time
starts at quarter 0 of the host's timeline: step n of a track is at n x the step's length, and is step n mod (length
x chain) of the track's run through its chain. So a track's place at any moment is a function of the timeline alone,
which is what lets a host relocate, loop or bounce and land on the same step every time.

## 4. Shuffle

Shuffle is a share of a pair of steps: 50 % straight, up to 75 %, where the second of each pair starts three quarters
of the way through the pair. Every odd step is delayed by (shuffle - 50 %) x 2 x the step's length, and its hits
divide what is left. It applies to 1/16 and 1/32 only; the triplet scales play straight.

## 5. Velocity, accent, flam

Our own law, matched to the engines' velocity law (a normal step is 100, the top of an accent 127):

- A normal step plays at 100, a soft one at 64.
- An accent, the step's own or the total-accent row's, adds 27 x Accent x 0.7; both together add 27 x Accent. Accent
  is the SEQUENCER dial, 0..1, default 1. An accented soft step plays as an accented normal one.
- A flam is a grace hit before the step, Flam milliseconds early (5-50, default 20) at 0.55 of the step's velocity.
  Its timing is in milliseconds at the host's tempo, so it stays a flam at any tempo.
- A step divided into 2-4 hits spreads them evenly across the step (its shuffled length), all at the step's velocity.

## 6. Keys and commands

The sequencer's own MIDI keys lie under the General MIDI drum map: 12-19 play variation A-H alone (the chain becomes
that variation, and the panel's PLAY row shows it), 22 starts the free clock and 23 stops it. `dsq_key()` takes them
before the engine sees the note, and posts a command with its sample offset; the next `dsq_block()` acts on it at that
sample. START and STOP on the panel post the same commands.

## 7. Following the host

With Sync on and the host playing, the block's position (`projectTimeMusic`) and tempo place it. Hits are searched
from where the last block ended (`doneTo`), not from this block's start, so a host whose positions jitter by a
fraction of a sample neither repeats nor drops a hit. A position more than 0.01 quarter away from where the last block
should have ended is a relocation: nothing is assumed to have played, and the search starts at the new position. When
the host's loop end falls inside a block, the block is split at that sample: the first part runs to the loop's end,
the second starts again from the loop's start.

A hit at quarter q falls on block sample ceil(origin + (q - start) x samples-per-quarter), so a hit exactly on a sample
lands on it, and every hit is on its exact sample at any rate and tempo; the offline check runs 44.1-192 kHz at three
tempos, loops and jumps, odd block sizes, and finds every hit on its sample.

With Sync off, or the host stopped, START runs a free clock from quarter 0 at the host's last tempo (120 until it
gives one), from the sample START arrived on, until STOP or the host starts playing. The host stopping stops the
free clock too.

## 8. Between the editor and the audio thread

The editor edits `shown` under a mutex and marks it dirty; the audio thread takes it into `live` only when it can take
the mutex without waiting (`trylock`), so it never blocks on the editor. A variation key changes `live.chain` on the
audio thread, and is handed back to `shown` the same way, so the panel's PLAY row follows. The track positions the
panel draws (`shownStep`, `shownVar`) are atomics. `dsq_play()` and `dsq_key()` post their command as one atomic int:
the command in its low byte, the block sample above it.

## 9. Mute and solo

A track plays unless muted, and, while any track is soloed, unless soloed. A muted track keeps its place, so it comes
back in time.

## 10. A preset's lines

A pattern preset writes the pattern as text lines after the parameters: `seq chain <bits>`, `seq track <t> <last>
<scale> <shuffle>` for a track that differs from the default, `seq accent <v> <hex>` and `seq steps <v> <t> <32 hex
digits>` for what is not empty. Missing lines read as empty, so a preset holds only what it uses and is readable.

## 11. The saved state

The plug-in's own state (`getState`) is "DSQ1" and the pattern's bytes. The parameters are saved by the wrapper. A
state of any other length or magic holds no pattern and clears it.

## 12. The pattern as a clip

`dsq_midi()` writes the pattern as a Standard MIDI File (SynthLib's `midiFileWrite`), using the same timing code the
audio thread plays by, so the clip is what the sequencer plays: from quarter 0, the longest unmuted track's pass
through the chain rounded up to a whole beat, at the host's last tempo, each track on its own key on channel 10. A
hit's note lasts a 1/32 or until the track's next hit; a grace hit before quarter 0 is left out.
