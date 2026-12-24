# presetPanel.c / .h

The patch bar on an instrument's title line and the File, Presets and Sort menus, over a `presetBanks` store (2026-12-23). Seven
AllAlike instruments each held a copy, already drifting apart. Nothing here names a product: `tPresetPanelDesc` says what the
instrument calls things, `tPresetPanelHost` does the work on the sound.

## 1. The bar and the host
`< Prev`, `Next >`, `Load...`, the name (synthlibNameField) and where the sound came from: the preset, with a star once edited, or
the file's name, cut to fit before the margin, and the sound's place in it ("My Bank 12/128"). Prev and Next repeat while held.

One panel serves every open editor in the process, so the instance shown, its file and its preset are set on each sync. Setting the
file reads nothing: the browser may be choosing from another file's sounds at the time.

A host gives either `load`, which is handed the sound's bytes, or `loadFile` and `loadPreset`, for a plug-in that holds sounds at a
finer resolution than its own dumps.

## 2. The sound's file
Open Patch loads a file's only sound at once and lists several in the bank browser, in banks of 128. The sounds are kept until
another file is opened. Save Patch is offered only for a file of one sound: saving over a bank would leave one sound in its place.
Save Patch As suggests the sound's name, after the number of the file it came from where the store has numbered files.

## 3. The presets
Prev and Next follow the Sort menu's order and wrap; from no preset, Next is the first and Prev the last. Store always confirms and
names what the slot holds; Revert confirms too. `preset_panel_load()` always loads, so a dial must check that the number has changed.
A description's `count` and `name` list sounds beyond the store's (read-only banks): they load and step, and Store does not offer
them. `flat` lists one run of numbers with no banks.

## 4. Import and export
Import replaces the instrument's own banks after a confirm saying how many sounds were found. Export writes one `.syx`, or a folder
through presetBanks (its notes §8).

## 5. Reading the instrument
Read from Hardware saves what came to `From Hardware.syx` beside the presets, then imports that file under the same confirm; banks
added after the instrument's stay. While it reads, a box shows the count.

## 6. The menus
Each opens from a `tMenuBarItem`. Add Banks and the Banks flyout appear only where a store can grow, Read from Hardware only with a
reader. Sort is shared with every plug-in; Category is offered only where there are categories.

## 7. A sound from elsewhere
`preset_panel_play()` loads one that is neither a file's nor a preset's, for the stand-alone application's librarian. A plug-in
that reads files itself is given one, written for it and removed.
