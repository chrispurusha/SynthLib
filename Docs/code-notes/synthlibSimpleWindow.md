# synthlibSimpleWindow.c - plain windows of lists and buttons

Added 2026-12-24, out of ChrisPurushaInstaller's drawing, when the stand-alone applications' librarian needed the same.

## 1. Drawn afresh, remembered for the click
Each frame draws everything and notes where each button went, with a kind and a row of the caller's own; a press looks it up.
What a list's edge cuts through is drawn and clipped, and a button in it answers only within the list.

## 2. Setting SynthLib up
`simple_window_set_up()` gives SynthLib its colours, its font and the pointer. A window that shares a process with a plug-in's
editor must not call it: the editor has done so with values of its own.
