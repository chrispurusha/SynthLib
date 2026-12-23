# drumSeqGrid.c

The SEQ tab's grid, drawn and clicked on SynthLib's panel: the drum machines' editor for `drumSeq`'s patterns. Ours
(2026-12-21). A product hands it a `tDsGrid`: its track names
and roles, the panel page it lives on, its first randomizer and mute parameters, its tracks' keys, and how to reach its
instance's `tDsPlug` and `tDrRand`.

## 1. Drawing

`dsg_draw()` is the panel's drawAfter: the transport and editing buttons, then the grid, under the SEQUENCER and
RANDOMIZE sections. A step is a cell: dark when off, orange when on, half as bright when soft, a red bar along its
top for an accent, an F for a flam, and its hits divided by thin dark bars. The step playing on each track is marked under it, and the
variation each track is playing is underlined on the PLAY row, so tracks of different lengths show where each is.

## 2. GEN, MOD, UNDO and targets

The randomizer's buttons sit under START. GEN and MOD act on the variation being edited, or on every variation a
selection touches, as one UNDO group. Their settings are five parameters from `randParam` (Density, Variation, Accents,
Soft, Rolls) and the targets mask after them. A lamp left of each name, and of TOTAL ACCENT, shows whether GEN and
MOD write that row: a click on the name flips it, a shift-click makes it the only one (and, if it already is, all of
them again); ALL and NONE set every lamp.

## 3. The track column

Right of the steps, each track has M, S, its scale and its shuffle. M and S are parameters (`muteParam`, a mute a track
from there, then a solo a track), so a host can automate them. SCALE opens a menu: PTN (the pattern's), 1/16, 1/32,
1/8T, 1/16T. SHUFFLE's left half lowers it 5 %, its right half raises it; below 50 % it is PTN again.

## 4. DRAG MIDI

The panel's dragOut asks the grid whether the drag started on DRAG MIDI; if so it writes the pattern as a clip
(drumSeq.c.md §12) to a file named after the pattern preset, and the view drags the file to the host.

## 5. VIEW

VIEW shows 1, 2, 4 or 8 variations side by side, from the one being edited; 8 is two rows of four. The choice is a
preference of the product (`seqView`), not part of the pattern.

## 6. Rotate, cut, copy, paste

ROT < and ROT > turn the variation one step: each track round its own length, the accent row round the longest. A
right-click on a variation's EDIT or PLAY letter offers Cut, Copy, Paste and Clear of that whole variation, through a
clipboard the editor keeps.

## 7. Buttons act on release

Every button uses SynthLib's `slhold`: a press lights it and a release over the same button acts, so a press that slides
off does nothing, the panel's usual rule.

## 8. Selection

A click on a step number, or a shift-click on a step, starts a selection; the next stretches it. A selection is a run
of steps across variations (v x 16 + step). ROT then turns only the selected run, as one strip across the variations,
and GEN and MOD write the variations it touches. SELECT clears the selection, or with none selects every step shown.

## 9. Help

`dsg_help()` gives the products' Help text for the sequencer, editing a pattern and the randomizer, so both products
say the same. Each fits SynthLib's alert (32 lines).

## 11. From a front panel (2026-12-22)

The `dsg_variation` to `dsg_set_chain` functions let a product's drawn front panel show and write the same pattern as the
grid: the variation shown, one step's level, a track or variation cleared, the last step and the chain. They edit the
editor's copy as the grid does, so undo and the dragged clip follow.
