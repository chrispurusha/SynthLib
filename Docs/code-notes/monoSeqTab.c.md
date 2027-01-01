# monoSeqTab.c

The SEQ tab's pattern editor, drawn under the tab's two rows of controls, for 303Alike and 101Alike.
A plug-in hands it a `tMseqTab` and wires its hooks into the panel's
(drawHeading, drawAfter, press, release, drawControl, pressControl, releaseControl, the view's dragOut and
contextPress). The code points here as `// notes §k`.

## 1. Layout

The plug-in's canvas is 900 wide; the editor starts at y 344, under the controls:

- a row with ROT <, ROT >, SELECT, VIEW 1 / 2 / 4 / 8, CC 102 and DRAG MIDI;
- a row with START (STOP while running), EDIT A..H, PLAY A..H, then GEN, MOD, UNDO;
- the step numbers and five rows: NOTE, OCTAVE, GATE, ACCENT, SLIDE.

The SCALE NOTES section's four gap controls make room for SynthLib's one-octave scale keyboard (`synthlibScaleKeys`),
which this file draws there (`mseqt_heading` finds the section).

## 2. The grid

NOTE shows the step's pitch class, OCTAVE its octave (C3 = 60, so MIDI 40 shows E and 1); where the cells are narrow
a sharp is its letter with a bar over it. A step past the last step is dimmed; the step playing is underlined, the
variation playing too, and the last step's number is lit. GATE shows rest (dark), note (orange) and tie (brown,
"TIE" or "T"); ACCENT (red) and SLIDE (blue) are lit or not.

## 3. DRAG MIDI and the randomizer

DRAG MIDI is a drag source: pressing it and dragging out of the window hands the host a `.mid` file
(monoSeq.c.md §8), written to SynthLib's temporary folder as "<product> <pattern name>.mid". GEN, MOD and UNDO
(monoRand.c.md) act on the variation EDIT shows, or on the selection (§4).

CC 102, left of DRAG MIDI, adds each slide to the clip as controller 102 as well (monoSeq.c.md §8), for hardware that
glides between overlapping notes only with it on. It acts on the release over it, is saved in the product's prefs
(`clipCc102`) like VIEW, and is off at first.

## 4. Editing

- NOTE and OCTAVE: a click on a cell's left half lowers it, the right half raises it, by a semitone or an octave.
- GATE goes rest, note, tie, rest. ACCENT and SLIDE toggle.
- A step's number sets the variation's last step.
- Shift-click on steps selects a run (the first click starts it, the next stretches it); SELECT selects every step
  shown, or clears the selection. ROT < and ROT > rotate the selection, or the variation, by a step.
- VIEW shows 1, 2, 4 or 8 variations side by side (8 as two rows of four, smaller); it is saved in the plug-in's
  prefs ("seqView"). A click in another variation's grid edits that one and makes it EDIT's.

## 5. Variation menu

A right-click on an EDIT or PLAY button opens Cut, Copy, Paste and Clear for that variation. The clipboard is one
variation, shared by every instance in the process.

## 6. Buttons

Every button acts on release over itself (SynthLib's `synthlibHold`), so a press can be dragged off to cancel.
Edits are made on the editor's copy under `mseqp_lock`; PLAY's chain is the pattern's own and also reaches the audio
thread at its next block. The randomizer reads the panel's own values (`synthlib_panel_ui_values()`), never the audio
thread's.

## 7. The Custom controls

Two Custom controls in the plug-in's tables are drawn here:

- next to the Transpose dial, -1, +1, -OCT and +OCT, which move the Transpose parameter;
- SCALE's Preset: a button opening the scale list (monoRand.c.md §5); the chosen scale lights its twelve keys from Root.

## 8. Tooltips (2027-01-01)

Said by the tab itself at the end of its drawing (tooltip.c notes). The words for its dials and switches are `MSEQT_HELP` in
monoSeqTab.h, a row in the product's own table, so they stay beside what they describe. drumSeqGrid does the same with `DSG_HELP`.
