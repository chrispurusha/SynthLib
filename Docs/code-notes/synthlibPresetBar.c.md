# synthlibPresetBar.c

## 1. The bar (2026-12-20)

The AllAlikes' patch bar, in the same place (x 300 on the title row): the list and slot ("Kit A003") just before it,
white with a * when the sound differs from the slot it came from; Prev and Next (repeating while held), Load... for the
browser, and the name. The name field is as wide as twelve W's - sixteen ordinary letters - so it ends short of the
scope on a 780-point panel. The menu bar's Presets has Load, Store to..., Rename..., Revert to Stored and, on a slot the user stored,
Remove Stored. Prev and Next step through the filled slots and wrap; from none, Next is the first. The plug-in says
which list is shown (`list`): a sequencer's plug-in shows patterns on its SEQ tab, kits or sounds elsewhere.

## 2. Loading goes through the host

The editor loads a preset by editing each parameter that differs through the host (`synthlib_panel_ui_edit`), as a
hand on the control would, so the host records and undoes it like any edit. A pattern goes straight into the
sequencer's editor copy.

## 3. Edited

Each frame the sound as it is (the panel's values and the plug-in's own data) is compared with the slot it came from,
under a try of the lock; a busy lock shows it unedited for that frame. The slot shown is the instance's, so a program
change moves it too; the name follows the slot until it is renamed, and Store writes the name shown.

## 4. Two rows (2026-12-20)

The owner wanted patterns and sounds both on screen: a second row of its own Prev, Next, Load and name under the first,
on every tab, for the plug-in's `second` list (the patterns); the first is always kits or sounds. Its label is the
noun cut to three letters ("Pat A001") so it ends before the tabs. The Presets menu has each row's items, each naming
its list.

## 5. Where the bar starts (2026-12-20)

`BAR_X` (300) puts Prev where the AllAlikes' patch bar has it, and the second row's label ends just before it. A
panel with more tabs than fit to the left of that runs its last tab under that label and Prev (five tabs, for one: the
owner saw them clash). Such a product sets the host's `x`, where Prev starts; 0 keeps 300.

## 6. Several banks (2026-12-22)

A plug-in with more than one list of the same kind calls `slpb_set_banks()` (first user: PpgAlike): Load and Store then show them all
in one browser as banks A, B, C... of 128, each bank's name in the Category column, and Prev and Next go through every
bank in the order the browser lists them (`bank_browser_sort_mode()`), as the AllAlikes' own patch bars do. `list` is the
bank of the preset shown, so `setCurrent` has to move it. Without that call the one list is bank A, as before.

## 7. Around a load (2026-12-22)

`slpb_set_around(before, after)` has the bar call the plug-in before the first value of a load moves and after the last, on the main
thread, so that it can fade its output or put the sounding notes aside (first user: PpgAlike). Both are given the
list loaded from, since a pattern needs no such care. Optional; the plug-ins that do not call it load as before.

## 8. From a front panel (2026-12-22)

`slpb_load()` loads a slot of a bank of the first row, `slpb_load_second()` one of the second, and `slpb_open_store()` opens
the Store browser, for a drawn front panel's own program keys (PpgAlike; the patterns in 808Alike and 909Alike).

## 9. A name from the plug-in (2026-12-30)

`slpb_set_name()` gives the sound being edited a name of its own, as Rename does, where the plug-in itself begins a new sound
in the slot's place. Store offers it. NULL goes back to the slot's.

## 10. The instrument's own bank names (2026-12-31)

`slpb_use_bank_names(firstSlot)` is for a plug-in whose banks and slots are to read as the instrument's do: the bar and the browser show each list's name and
its slots counted from firstSlot ("I-A 000") in place of A001. Without the call nothing changes.

## 11. Load opens at the sound playing (2026-12-31)
The browser opens with the current slot selected and in view, after a reopened project or Prev / Next as well.
