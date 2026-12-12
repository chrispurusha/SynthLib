# presetBanks.c notes

A plug-in's presets as banks of sounds, in one file, that can grow past the instrument's own banks, be added to and
be reordered (2026-12-11, owner: "All the AllAlikes should work similarly"). TiAlike, Sn2Alike, Nl3Alike and ProphAlike
each held the same store in their own `*Patch.c` until then; each now fills a `tPresetBanksDesc` and keeps only its file
format, its labels and its Import.

## 1. What a plug-in says
The sound's length and name length, the bank size, the instrument's own number of banks (always there) and the most
(128 in every Alike, one per Bank Select value), whether banks are lettered or numbered, and the plug-in's own calls:
the file's path, an Init sound, addressing a sound to its preset number, its name, and reading the sounds in a file.
Two are optional: `arrange` (§4) and the editor's hooks (`startFolder`, `changed`, §5). Nothing here names a product.

## 2. The store
One allocation each for the presets, their names, a read buffer and the sounds an Add is about to store, sized for the
most banks; only the banks in use are filled or written, so the rest never takes memory. The file holds whole banks
and its length says how many: never fewer than the instrument's, never more than the most. It is read again whenever
its modification time changes, so a store from another instance shows, and a store re-reads first so it never drops
another instance's. Every sound is addressed to its own place, so the file stays a set of bank dumps. Main thread only,
as before; the audio thread reads one sound at a program change.

## 3. Moving and removing
A bank moves whole; the banks between shift one place. A removed bank's followers move up one, and with only the
instrument's banks left an Init bank takes the last place. Both readdress every sound and write the file.

## 4. Reading files for Add
A file's sounds in file order, or every `.syx` and `.mid` in a folder in name order. `arrange`, where given, lays them
out instead - Nl3Alike's puts a bank file at its own bank as its Import does; for Add the lowest bank found goes first.
Gaps it leaves become Init.

## 5. The editor's hooks
`startFolder` is where Add's file browser opens. `changed(bank, to)` follows a move (`to` the new place), a removal
(`to` 0) or a whole new set (-1, -1); `preset_banks_follow()` gives the editor's current preset's new number, so its
Store and Revert still mean the same sound.

## 6. Names
Banks past Z run on as a spreadsheet's columns: AA, AB ... AZ, BA (the bank browser letters them the same way,
bankBrowser.cpp notes §10). Numbered banks are just their number. The preset's own label stays the plug-in's.

## 7. The menus
Add Banks (a file or a folder) reads into the space after the last bank and confirms, naming the banks it will make;
the banks already there are untouched. The Banks flyout lists every bank, 16 to a column, each with Move Earlier,
Move Later, Move to First, Move to Last and Remove Bank; the moves a bank cannot make are greyed, and Remove always
confirms, naming the bank and its first sound. The flyout is rebuilt each time it opens, so it follows the file.

The menus and confirms are `presetBanksMenu.c`, apart from the store, so a build with no editor (the MPC's,
AllAlike's `tools/do-mpc`) links `presetBanks.c` alone. `presetBanksPrivate.h` is the store's insides, for those two
files only.
