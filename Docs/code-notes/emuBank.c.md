# emuBank.c

E-mu Emulator X banks, read for a sampler to play. Moved here from G2Alike's Sampler reader (`nordSample.c`,
its notes §11) for UltraAlike; G2Alike still has its own copy until it moves onto this one.

## 1. Files
A bank is a `.exb` file (usually inside a folder of the same name) with a `SamplePool` folder beside it holding one
`.ebl` per sample, named after the bank: `<bank>SL001.ebl`, `SL002`... Both are IFF (`FORM`, big-endian tags and
lengths). Public references: the `ebl-reading` project (MIT) for the `.ebl` sample, and mpc2emu's E4B notes for the
E4 layouts these grew from.

## 2. Presets, voices, zones
The bank holds presets (`E5P1`), each a tree of chunks: a header, then a `LIST E5VL` of voices (`E5V1`). In a voice,
before its zone list, the first two `ETW` windows are its key and velocity ranges (byte 4 the low, byte 7 the high).
Its `LIST E5ZL` holds zones: a `Zhdr` - the sample number (u16 at 4, 1-based, the `SLnnn` of its file) and the root
key (byte 10) - and windows of its own that narrow the voice's. Only presets holding zones are counted; a bank also
carries empty ones that play nothing. A preset's name is the UTF-16 string 12 bytes into its `Phdr`, kept as ASCII
(non-ASCII becomes "?"), trailing spaces cut. A voice's envelopes (§5), filter and tuning (§11) are read;
its level, pan, LFOs and cords are not.

## 3. Samples
A sample (`E5S1`): offsets in its header count from 2 bytes into the chunk - eight little-endian u32 at 0x48: start
L, start R, end L, end R, loop start L and R, loop end L and R, all byte offsets of 16-bit frames, the ends
inclusive; the left channel whole, then the right; then the rate (u32 at 0x68) and options (u16 at 0x6e, bit 0 the
loop). The rate is not a round number (43569 to 44053 Hz in one bank) and it is the one to play at: the tuning is in
the rate. The stored loop end is the loop's last frame: over four banks (2026-11-14) the seam - the loop's last frame
followed by its first - is smoothest there in three (Soul Oohs, Guitar Mutes, Saw Basses; one frame later it ticks,
which is how it was found), and nearly so in the fourth (Celtic Harp, where one frame later was marginally smoother -
the rule G2Alike's copy first took).

## 4. Reading on demand
Opening a bank reads only the `.exb`. A preset's samples are read the first time any preset names them and kept by
the bank, shared by every preset and zone that uses them, and freed with the bank.

## 5. Envelopes
A voice holds three `E5Ev` chunks before its zones - the amplifier's first, then the filter's and the auxiliary
envelope's, as on the E4. Each is 64 bytes: a 10-byte header (version 2), then six stages of 9 bytes, a big-endian
float time in seconds, a float level in percent and a byte - Attack 1 and 2, Decay 1 and 2, Release 1 and 2. All
1,549 distinct envelopes in one 11-bank set read this way. All three are kept on each zone (since 2026-12-13; the
amplifier's alone before). The second differs from the first where a filter's would - a piano's closing faster than
it fades - which is why it is taken as the filter's; that, and whether its levels can go below zero (none seen in
115 presets across 40 banks), are not confirmed against Emulator X. The header's other bytes and each stage's byte
are not known.

## 6. A bank folder
Emulator X keeps each bank as a folder with the bank's own name - `Name.exb/` holding `Name.exb` and `SamplePool/` -
which a browser shows as the bank. `emu_bank_open()` given that folder opens the bank inside it, so a folder and the
file both work; sample paths are then found from the file's place as before (§1).

## 7. The stage float is a rate, not seconds
Read as seconds it made every envelope far too short (a factory piano decayed in 0.4 s). Across 1,383 banks and
387,000 amplifier envelopes the float never exceeds 1.0, and all but two values are at most 0.5: it is a fraction of
a scale, not a time. Read as the EOS rate (0-127) over 254 - 0.5 is rate 127 - the factory content behaves as it
should: a piano's Decay 2 0.4113 is rate 104 (about 24 s to silence on the E5000), its Release 0.1848 rate 47 (about
1 s), a drone's release 0.464 rate 118. The values are not exact multiples of 1/254 (1,933 distinct), so Emulator X
holds a continuous rate or converts by a slightly different curve; not yet confirmed against Emulator X itself.
Each stage's trailing byte has been 0 in every envelope looked at.

## 8. EOS banks (.E4B)
An E-mu EOS 4 bank (E4XT, E5000, E6400 Ultra and their kin) is one file holding its presets and its samples: `FORM`
`E4B0`, a table of contents (`TOC1`, 32-byte entries of type, length, offset and index; an entry whose offset does not
land on its own type is stale and passed over; older banks have none and are walked chunk by chunk), then chunks of a
type, a length counting a 2-byte index, the index, and the body. Some converters count the chunk's own header in its
length, so the last chunk claims 8 bytes past the end of the file: its length is clipped to the file.

- **E4P1**, a preset: its name in the first 16 bytes, the voice count at 0x12, voices from 0x52. A voice is a 284-byte
  header and its 22-byte zones; the header's first word is the voice's whole size. Keys low/high at 0x0c/0x0f,
  velocities at 0x10/0x13; transpose, coarse and fine tune (1/64 semitone) at 0x20-0x22; the amp envelope at 0x6c,
  six stages of a rate (0-127, 0 the fastest) and a level (0-127, shown as percent). A zone: keys at 0/3, velocities
  at 4/7, the sample's index at 8, fine tune at 10 (1/64 semitone, signed), root key at 12. A zone plays within its own
  and its voice's ranges; its tuning is the voice's transpose + coarse + fine plus its own, in `tEmuZone.tune`.
- **E3S1**, a sample, found by its index: a 16-byte name, then little-endian byte offsets from the name for start L
  and R, end L and R (exclusive), loop start L and R, loop end L and R, the rate at 0x34, a pitch word at 0x38 and flags
  at 0x3a (0x01 looped, 0x20 left, 0x40 right - both for stereo). The frames are 16-bit little-endian, each channel a
  block of its own.
- **Tuning.** EOS writes an untuned sample's pitch word as trunc(768 log2(rate / 44053)), in 1/64 semitone; a sample
  retuned on the sampler holds a different word. So a sample plays at its rate times 2^((word - that) / 768): exactly
  its rate when untuned, retuned when not. Whether some one-step differences are rounding rather than retuning is to
  be confirmed on an E5000.
- **Envelopes** are handed on as Emulator X stores them (§7), the rate over 254 and the level as percent, so one path
  reads both formats.
- A preset counts only when one of its zones names a sample the bank holds - some banks carry text-only presets
  ("Credits"), others zones whose samples are missing. A bank holds up to 1000 presets; a preset can hold thousands of
  zones (2,368 seen), hence EMU_BANK_MAX_ZONES 4096.

Checked (2026-11-21) against an independent reader of the format on 400 random banks of a library of 18,000: every
readable bank the same presets, zones, samples and loops, stereo included; 2,000 more read with no failure.

## 9. SFZ instruments
An `.sfz` is read as a bank of one preset, named after the file; its `<region>`s are the zones, each with its opcodes
from itself and the `<group>`, `<master>`, `<global>` and `<control>` around it (the innermost that sets one wins; a
header clears its own scope and those inside it; a header this reader does not know - `<curve>`, `<effect>` - and
its opcodes are passed over, as are `#define` and `#include`). Comments (`//`, `/* */`) are blanked first. An
opcode's value runs to the end of its line or to the next opcode or header, so a file name may hold spaces.

- **Read:** `sample` (joined to `default_path`, relative to the .sfz's folder, Windows separators turned round),
  `key` (or `lokey`, `hikey`, `pitch_keycenter` - numbers or note names, c4 = 60), `lovel`/`hivel` (velocity layers),
  `transpose` and `tune` (cents) into `tune`, `volume` (dB), `pan` (-100..100), `loop_mode` (`no_loop`, `one_shot`,
  `loop_continuous`, `loop_sustain`), `loop_start`/`loop_end` (or `loopstart`/`loopend`), frames, the end inclusive.
  A region with no `loop_mode` loops when its file carries a loop (the WAV's `smpl` chunk).
- **Envelope:** `ampeg_attack`, `ampeg_hold`, `ampeg_decay`, `ampeg_sustain` (%) and `ampeg_release`, in seconds, flagged
  `seconds` in `tEmuEnvelope` (a player turns them into its own); SFZ's defaults for the ones not given (release
  0.001 s, sustain 100%). A region with none of them keeps `present` false - the player's own default envelope.
- **Release samples:** `trigger=release` marks a zone `release` - it sounds when the key is let go, not when it is
  struck; the player chooses it by the velocity the key was struck with, as SFZ does.
- **Not yet:** `offset`, `pitch_keytrack`, the other `trigger`s (`first`, `legato`), round robins (`seq_*`), `amp_veltrack`,
  filters and modulation.
- **Samples:** one per distinct file and loop, numbered from 1 and read when a preset first needs it: RIFF WAVE,
  8/16/24/32-bit PCM or 32-bit float (WAVE_FORMAT_EXTENSIBLE's sub-format too), the first two channels kept.
- **Playing:** a region's sample is pitched like any zone's - its rate times the key's distance from the root - so a
  sample spread over keys is repitched as an E-mu sampler does it, never time-stretched.

Checked (2026-11-21) on a library of 547 instruments (50,398 regions, 25,198 24-bit stereo WAVs): every instrument
loads with every region; velocity layers, one-shot and per-region volume heard right through UltraAlike's voices.

## 10. An EOS voice's filter, filter envelope and patch cords (2026-12-13)
Each EOS voice header holds its filter at 0x38 (E-mu's filter id, a spare byte, the frequency 0..255, the Q 0..127),
its filter envelope at 0x7a laid out as the amplifier envelope at 0x6c but with signed levels (-127..127, shown as
-100..100 %), and 18 patch cords at 0xbc, four bytes each: source, destination, a signed amount (-127..127, shown as
-100..100 %) and a spare byte; and two LFOs at 0x96 and 0x9e, five bytes each: rate 0..127, shape (-1 random),
delay 0..127, variation 0..100 % and free-run (0 restarts with each note). They are handed on as the bank stores them, E-mu's own numbers; what a filter id, a
source or a destination means is the player's business. Emulator X banks and SFZ instruments carry none yet
(`filter.present` false, cords empty).

The auxiliary envelope sits at 0x88, laid out as the filter envelope (signed levels), and the two lag processors'
amounts at 0xa5 and 0xa7 (0 none); `tEmuZone.auxEnv` and `.lag[]` carry them (2026-12-13).

## 11. An Emulator X voice's filter and tuning (2026-12-14)
Found by comparing 3,355 Emulator X banks with the E4B banks holding the same presets. Every chunk of a voice starts
with a 4-byte version. A voice (`E5V1`) holds `Vhdr`, `E5Vs`, `E5MP`, its windows, `E5Oc` (tuning), `E5Am`, `E5Fl`
(filter), its three envelopes (§5), two `E5LF` (LFOs) and a list of 36 `E5Cd` (cords), then its zones.
- `E5Fl`: byte 4 the type, 0x7F for none; then the cutoff as a float 0..1 (superseded by §13). The banks converted from E4 keep only
  whether a filter is on and its cutoff: every type became 1, and the float after the cutoff (Q, presumably) is 0. An
  "on" filter is read as the E4's 2-pole lowpass (type 1 came mostly from E4 2-pole voices), and the cutoff turned
  into an E4 frequency through the values that pair exactly (0.0905 = 0, 0.2505 = 50, 0.4072 = 100, 0.5843 = 150,
  0.7523 = 200), straight between them and beyond. Approximate: Emulator X's own filters are not E4 ones.
- `E5Oc`: the coarse tuning, signed semitones, at byte 14; the fine, cents as a float, at 16 (an E4 tuning of
  +0.422 semitones is 42 cents here). Read into the zone's tune.
- `E5Cd`: source, destination (EOS numbering), amount in percent as a float. Not read: in every converted bank they
  are the same default set, whose velocity-to-level cord at 100% would take 47 dB off a velocity-64 note under the
  E4's law - Emulator X evidently scales it otherwise, and that law is not known.
- `E5Am` (8 bytes: a float, then a signed byte) and `E5LF` (a rate in Hz as a float, a shape) are not read: neither
  agrees reliably with the E4B voices it was converted from.


## 12. Odd-length chunks without their pad byte (2026-12-15)

IFF pads a chunk of odd length with one byte so the next starts on an even offset, and most banks do. Some do not:
the large E-mu library bank Mo'Phatt (512 presets) writes most of its odd chunks unpadded and a few padded, so a walk
that always skipped the pad landed one byte into the next tag after the first preset, and the bank opened with
"no presets with samples". `next_chunk()` steps over the pad byte unless the next tag starts straight after the
chunk and not one byte later. A pad byte is zero, never a tag character, so a padded bank walks as before. Over
5,709 .exb banks only Mo'Phatt was affected.

In Mo'Phatt some multisample voices are windowed to keys their zones lie outside of (a voice at keys 96-127 holding
zones on 35-61, keys that single-key voices already play): the zone's range becomes empty and it never sounds, which
is right - without the window every key there would sound twice.

## 13. An Emulator X voice's filter, cords and knobs (2026-12-15)
Banks programmed in Emulator X itself (E-mu's own libraries of that era, about 1,150 of the owner's .exb banks) carry
what the converted ones (§11) lost:
- `E5Fl`: the type byte is E-mu's own filter id (0x00 4-pole, 0x02 6-pole, 0x08 high-pass, 0x10 band-pass, 0x21 swept
  EQ, 0x41 phaser, 0x83-0xA3 the Z-plane filters ...) and is handed on as it is; the float after the cutoff is the
  Q over 127.
- The cutoff float is the filter's frequency in hertz on Emulator X's own scale, so one E4 frequency became a
  different float for each E4 type. The tables here are the pairs the 3,354 converted banks give (63,281 voices;
  each frequency of a type became one float, no spread), modal value per frequency, the few mispaired points left
  out: the 4-pole's (also used for the 6-pole) and the 2-pole's (used for every other type). A float is turned into
  a frequency by going straight between the table's points, and on past its ends. A converted voice says type 1
  and plays as the 2-pole it mostly came from; its cutoff now follows the 2-pole's table rather than §11's five
  points, which were a blend of the two types.
- `E5Cd`: a voice's cords, source and destination in E-mu's numbering and the amount in percent (x 1.27 for E-mu's
  -127..127: a converted 6.0 % is an E4B's 8). Every converted voice carries the same seven-cord template at its
  defaults, replacing the cords of the E4 voice it came from, so those are left unread (`template_cord()`) and the
  voice keeps the plain path; a voice with any cord outside the template has its first 18 non-empty cords read.
- `E5IC` (preset level): the preset's initial MIDI A..P values, a byte each, 0xFF none (`tEmuPreset.controller`).
  The native banks route the front-panel knobs through cords - MIDI A to the filter's frequency at 100 %, B to its
  Q, and so on - and many leave the cutoff at 0 and open it through A's initial 127, so without these the filter
  stays shut. E4B and SFZ presets have none yet.
- `E5LF` holds a rate in hertz and a shape from Emulator X's own list (numbers up to 25, past the E4's); not read,
  as no reference maps the shapes.

## 14. How an EOS voice starts, its morph settings, and a preset's effects (2026-12-22)
Offsets in an E4B voice's header: the voice's delay in ms 0x1a (u16), sample start 0x1e (u16, 0..127), glide rate 0x23,
Non-Transpose 0x24, solo mode 0x25, chorus width 0x27 (-128..0), amount 0x28, delay 0x2a (-32..32), and the six
settings of a morphing filter 0x3e. Three windows of four bytes - low, fade in, fade out, high - stand at 0x0c: keys,
velocities, and one moved by a cord. A zone begins with a key and a velocity window of the same form; `start.key[0]` is
the voice's, `[1]` the zone's.

In the preset's header: the initial MIDI A..D at 0x36, into `controller`; then effect A at 0x3a (algorithm, decay, HF
damping, B into A, four sends in percent) and B at 0x42 (algorithm, feedback, LFO rate, delay in 5 ms steps, four
sends). Algorithm 0 is Master: the instrument's own setting, which the bank does not hold. Other formats leave all of
this at 0, windows included, which a player takes as unused. An Emulator X voice's morph
settings are not read either and stand at 64, which is flat.
