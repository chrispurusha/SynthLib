# synthlibUndo.c / .h - notes

Undo and redo for a plug-in's own edits, one stack per instance. Added 2026-12-16 for every AllAlike plug-in (SynthLib
TODO "Undo and redo, everywhere"); the panel's Edit menu and keys are `synthlibPanelUi` notes §16.

## 1. Threads and instances
Main thread only: the panel's events and the main-thread path of `synthlib_plugin_param_edited()`. An edit posted
from another thread reaches the host through the registry's drain and is never recorded, which is right - it was not
the user's. Stacks are found by the instance pointer, up to 64 instances a process (beyond that an instance has no
undo), and each wrapper calls `synthlib_undo_forget()` before the plug-in's `destroy()`, so a new instance given the
same address never inherits an old one's steps.

## 2. Steps
A step is opened by a gesture and committed at its end. While it is open, every parameter edited is recorded once:
its value before the first edit and after the last. At commit the edits that came back to where they started are
dropped, and an empty step is dropped whole, so a click that changed nothing leaves no step. A new step clears the
redo trail. Opening a step commits one still open, so a press whose release never came (the lost drag every panel has
met) cannot swallow the next gesture. 64 steps are kept each way; the oldest go. A product can name the open step with
`synthlib_undo_label()` ("Load Preset"), or open and commit steps of its own for an edit made outside a gesture.

## 3. Recording
`synthlib_plugin_param_edited()` asks `synthlib_undo_wants()` and, while a step is open, records the host's value
before forwarding the edit. That one place is where every edit a plug-in makes passes - the panel's, a product's own
controls, a preset's parameters - so no product records anything itself. While a step is being undone or redone
nothing is recorded, so undoing inside a gesture (the Edit menu is chosen on a release) makes no step of its own.

## 4. Undo and redo
`synthlib_undo_step()` applies a step's values through the caller's function: the panel's `synthlib_panel_ui_edit()`,
which updates what it draws and sends the edit to the host. Undo goes backwards through the step, redo forwards. The
host records these as edits too, so its own undo still works alongside.

## 5. Labels
A step named by the product keeps its name: `synthlib_undo_label()` for an instance, or `synthlib_undo_label_current()`
for whichever step was opened last, which is what code with no instance to hand uses. The name field labels a rename
"Rename"; the Alikes label their loaders "Load Preset", "Load Patch", "Load Sample", "Load Wave", "Load Wavetable" and
"Clear Layer". Otherwise a step that changed one parameter takes the label of the control showing it (the panel's
titler); one with no label reads "Edit", and one that changed several, or only the state, "Changes".

## 6. The plug-in's own state
What the host cannot see - a sample or bank loaded, a name typed, a patch's path and the dump it came from - is in
the state the plug-in hands its wrapper (`getState`), apart from the parameters, which the wrapper keeps itself. Each
wrapper attaches `getState`/`setState` to the stack when it creates the instance, so no product needs code of its own
for it. Opening a step takes the state; committing takes it again, and if it changed the step keeps both. Undo puts
the state back first and then the values, redo likewise, so a preset (values, name and base dump at once) is one
step. A step that left the state alone calls no `setState`.

A product marks bytes of its state that are not edits with `synthlib_undo_state_ignore()`: they never make a step,
and keep their present values when a step is undone. OneShot's tab shown is one (osPlugin's `undo_ignore_tab()`).
The state is small for every Alike (paths, a name, a dump; TiAlike's tables when it has some), so taking it on every
press costs nothing noticeable. Added 2026-12-16.

## 7. Not covered
A change made outside a gesture - a file dropped on the panel, a program change from MIDI or the host, anything a
timer finishes later - is not recorded. A host's own preset or project load is the host's to undo.
