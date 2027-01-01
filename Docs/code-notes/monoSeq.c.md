# monoSeq.c

The step sequencer of 303Alike and 101Alike: the pattern, the scheduler on the audio thread, the plug-in's side of it
and the clip DRAG MIDI writes. The code points here as `// notes §k`.

The hardware facts it rests on are the TB-303's, from its owner's manual and service notes: 16 steps, a step clocked
at 24 per quarter note (a sixteenth), a gate about half a step long, a slide that holds the gate into the next note
and glides there, a tie that holds a note through the next step. Everything else (the variations and their chain,
the play modes, swing, the keys, the clip) is this plug-in's own design.

## 1. The pattern

`tMseqPattern` is eight variations, A to H, and a chain: one bit per variation, the ones PLAY has lit, played in
turn A to H. A variation (`tMseqVar`) is 16 steps and its last step (1 to 16). A step (`tMseqStep`) is a MIDI note,
a gate (`eMseqRest`, `eMseqNote`, `eMseqTie`), an accent and a slide.

- A cleared step is E1 (MIDI 40, C3 = 60), a rest, no accent or slide. A cleared pattern plays A alone.
- The note is the whole MIDI note; the editor shows it as NOTE and OCTAVE rows (monoSeqTab.c.md §2).
- A tie's own note is not played: it holds whatever is sounding.

The struct has no pointers and no padding that matters, so it is copied whole between threads, saved whole in the
plug-in's state (§6) and carried whole as a pattern preset's extra (§7).

## 2. The scheduler and the sample

The scheduler (`tMseq`, `mseq_begin` / `mseq_run_to` / `mseq_end`) runs on the audio thread and is told nothing but
the host's transport and the block's length. It keeps no clock of its own while the host plays: every step's time
is a position in quarter notes from the host's song position (ppq), and the sample it plays on is

    sample = ceil((ppq_of_event - ppq_at_block_start) / ppq_per_sample - 1e-6)

the first sample at or after it, so the same event lands on the same sample whatever the block sizes are, at any
sample rate, with no millisecond grid and no look-ahead. `1e-6` of a sample (`SAMPLE_SLOP`) lets an event that falls
exactly on a sample's start stay on that sample despite rounding.

A block is cut into at most two segments (`tMseqSeg`): the block's start at the host's ppq, and, when the host's loop
wraps inside the block (Live does not split the block there), a second from the wrap's sample at the loop's start.
Each segment says whether the position jumped there: 2 relocates with the gate dropped (host start, a relocation, a
loop wrap), 1 recomputes the next step without silencing it (Step changed).

The position is checked against the one expected from the last block: more than 1.5 samples off is a relocation.

When the host stops: with Sync On the sequencer stops; with Sync Off a running sequencer carries on from where the
host left it, on its own clock at the host's last tempo (`freeRun`).

Checked offline (scratch harness, not in the repo): 44.1, 48 and 96 kHz, three tempos, three swings, all five step
lengths, random block sizes 1 to 1023, fixed 64, and a loop wrapping inside blocks: 406 runs, 57,450 events, every
one on the sample the law above gives; and through 101Alike's own process(), 144 runs and 2,520 events, the
arpeggio's included.

A stop ends the note playing at the block's first sample (2027-01-01). Before, the gate waited for a step that never came.

## 3. The grid and swing

Step (`eMseqStep8` ... `eMseqStep32`) is 1/8, 1/8T, 1/16 (the TB-303's), 1/16T or 1/32: `q` quarter notes. Steps
are numbered `g` on the host's grid from ppq 0, in pairs. Swing `w` (50 to 75 %, shown as the share of the pair the
first step takes) moves every second step later:

    start(g) = 2q * floor(g / 2) + (g odd ? 2q * w : 0)
    length(g) = 2q * (g odd ? 1 - w : w)

50 % is straight; 66.7 % is a triplet feel; 75 % a dotted one. The law is the familiar drum-machine swing, written
here from its definition.

## 4. Where a step is in the pattern

The step a grid number plays is found from the song's start (`position`): the chain's variations in turn, each for
its last-step's count of steps, round and round; `cycle` counts the passes. So relocating anywhere lands on the same
step it would have reached by playing from the start, and a loop in the host plays the same steps every time.

Within the variation, Mode orders the steps (`order`):

- Forward: 1 to last.
- Reverse: last to 1.
- Ping-pong: forward on even passes of the chain, backward on odd ones (each end played once per pass).
- Random: a step chosen by an integer hash of the grid number, so the same place in the song plays the same step
  every time it is played, and a loop repeats itself.

## 5. Playing a step

At a step's start (`play_step`):

- Rest, or a tie with nothing sounding: the gate falls.
- Note: if the note sounding is sliding into it, a note-on with slide set and no gate drop; otherwise the gate falls
  and rises again on the same sample (the voice's own retrigger shapes that, a303Plugin.md §2).
- Tie: nothing new; the note sounding goes on.
- The gate falls at half the step's own (swung) length, unless the step holds: the next step is a tie, or this step
  slides and the next is a note. A held step's gate falls at the next step's start instead, if that step does not
  play a note.

The note is the step's plus Transpose (and the keys' transpose, §6), held to 0..127. Accent and slide travel with the
note-on (`tMseqEvent`) to the voice.

START with the host playing joins it quietly from the next step; with the host stopped it runs on its own clock at
the host's last tempo, its first step on START's sample. STOP drops the gate. A control key's variation (`mseq_force`)
plays that variation alone, from the end of the one playing, until another is chosen or the chain is played again.

## 6. The plug-in's side

`tMseqPlug` is what a plug-in holds. The editor edits `shown`, a copy of its own, under a mutex; the audio thread
tries the mutex once a block (`trylock`, never waits) and copies `shown` to `live` when it is marked dirty. The
audio thread reads only `live`. Running, the step shown and the variation shown go back as atomics for the editor.

Host keys, before they reach the voice (`mseqp_key`):

- Ctrl Keys On: MIDI notes 0 to 11 are the sequencer's, never the voice's: 0 to 7 play variation A to H alone
  (§5), 9 starts, 11 stops. The rest of that octave is swallowed. The lowest octave was chosen because no bass
  line is played down there.
- Keys Transpose: a key moves the pattern by its distance from Root (the randomizer's Root, monoRand.c.md §1) and
  holds it there until the next key; the key itself plays nothing. Keys Play: keys go to the voice. Going back to
  Play clears the keys' transpose.

The saved state is a four-byte magic (the product's) followed by the pattern as it is in memory. A state with
another magic, or the wrong length, leaves a cleared pattern.

A key-off goes to whoever had the key-on, the sequencer or the voice, whatever the keys do by then (`taken`, 2027-01-01):
switched while a key was held, its release went to the wrong one and the note stayed on.

## 7. The text form

A pattern preset carries the pattern as eight lines in the preset file, one per variation:

    seq A 16 1 40n 43na 47t 40r ... (16 steps)

the letter, the last step, 1 if PLAY has it lit, then each step's MIDI note followed by `r`, `n` or `t` for its gate
and `a` / `s` for accent and slide. Line A sets the chain afresh; a line that does not parse is left for the preset
store to deal with.

## 8. The clip

DRAG MIDI writes the pattern once through as a Standard MIDI File (SynthLib's `midiFileWrite`, 96 ticks a quarter)
by running the same scheduler (§2 to §5) at a "sample rate" of exactly one tick a sample, so the clip is what the
plug-in would play, swing and modes included. Its length is the chain's steps rounded up to a whole beat; Ping-pong
writes two passes so the clip loops. A slide's notes overlap by one tick so a sequencer playing the clip back into
303Alike slides (a303Plugin.md §2); a slide into the same note is written as one longer note. Notes are velocity 90,
accented ones 120 (`MSEQ_VEL_NORMAL`, `MSEQ_VEL_ACCENT`), which is also what 101Alike's voice is given (a101Plugin.md
§6). The file is named after the pattern preset loaded, or "Pattern".

With `cc102` (the tab's CC 102 button, monoSeqTab.c.md §3) each slide also carries controller 102: 127 at the tick of
the note slid into, sorted before it, and 0 a tick later, after the slid note has ended. Some hardware bass lines
glide between overlapping notes only while that controller is on; our plug-ins ignore it.

## 9. Parameters

`MSEQ_PARAM_ROWS(f)` gives a plug-in its rows of the parameter table, ids `f + eMseqP*`, in this order: Sync (On),
Step (1/16), Swing (50 %), Mode (Forward), Keys (Play), Ctrl Keys (On), Transpose (0, -24..+24 semitones).
`mseq_param_text` writes their values; `mseq_knobs_from` turns the normalized values into `tMseqKnobs`.
