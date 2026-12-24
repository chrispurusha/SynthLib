# synthlibLibrarian - the sounds in an instrument, beside the presets

Added 2026-12-24. `synthlibLibrarian.c` is what it does (plain C, no window), `synthlibLibrarianDraw.c` the window's drawing and
pointer, `synthlibLibrarianMac.m` the view, file panels and the name question. Only applications link a product's
`<p>Store.c`.

## 1. What a product gives
A `tHardwareStoreDesc` (hardwareStore.md) for the messages, its preset store, and its parameter table with a decoder, for
Compare.

## 2. The presets
The store's own (`presetBanks`), or, where the plug-in shows others as well, whatever `presetCount` and `preset` give; those
beyond the store can be read but not renamed. A place whose sound equals a preset names it. That is found by a hash of each
without its address, worked out once and again when the presets file changes.

## 3. Edits
All of them are to a copy. A place is a change when the copy differs from what was last read there, and Write sends exactly
those. Two places change over, rather than one replacing the other, so a drag within the instrument never loses a sound. An
instrument whose messages hold more than a preset does needs the place read before a preset can go there.

## 4. The instrument
Reading takes what comes and leaves the user's unwritten edits as they are. When nothing at all answers, what was read before
stays: the instrument is more likely off than empty.

A write has five steps, and stops at any that fails: read the places again, since the last read may be old; save what is there to
`Backups`; ask, naming what each sound replaces; send; read back and compare. Without the backup nothing is written. A place that
did not answer has no backup, and the question says so. Stop during the sending still reads back, so what is marked as a change
afterwards is what the instrument does not have.

## 5. Files
Open File takes sounds that say their place and puts them there, in the copy. Save File writes the instrument's own messages, so
other librarians can use them. `Instrument.syx`, beside the presets, is the last read: it is shown on the next start with its
date. Backups are dated `.syx` files in `Backups` and are never removed. Every file is written whole under another name and then
renamed.

## 6. Compare
Both sounds are decoded to parameters and shown as the plug-in would show them; a difference too small to be seen in the text is
not listed.
