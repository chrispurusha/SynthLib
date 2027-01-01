# synthlibPanelUi.c / .h - notes

A drawn plug-in panel built from tables: sections of dials and list buttons flowing left to right in rows, under a
menu bar and the product's name. A product fills in a `tSynthLibPanelUi` (its sections, parameter count, menu bar and
an update-check tick) and names `synthlib_panel_ui_*` as the callbacks of its own `tSynthLibPanel`
(`synthlibPanelView.h`), so the press, drag, release, key and scroll handling is no longer the product's.

Moved here 2026-12-13 from ModAlike's `maDraw.c` and `maPrefs.c`, the cleanest of the eight Alike copies (each a cut
of Pulse2Alike's panel). All eight Alike panels are on it since 2026-12-13: ModAlike, OneShot, UltraAlike, Sn2Alike, Nl3Alike, ProphAlike,
TiAlike and Pulse2Alike. A product's meters, oscilloscope and patch bar (name field, presets) stay its own,
drawn from the `drawBefore` hook.

## 1. Double-click a dial
Two presses on the same dial within 0.4 s put it back to its default (given at start by
`synthlib_panel_ui_set_default()`, from the parameter table), through the host like any edit, so it can be undone
there. The second press does not grab the dial.

## 2. Shift for fine adjustment
With Shift held, dragging a dial moves it a quarter as far for the same distance, on the Mac and Windows alike
(SynthLib's panel views keep the modifiers current on every drag event). Rotary mode is unchanged.

## 3. Dimmed sections and controls
A `tSynthLibLitWhen` of a section or a control dims it unless a list parameter (`param`, of `steps` + 1 entries)
stands at entry `step`; `steps` 0 is always lit. Dimmed means not in use - ModAlike's two effects not chosen, its
Anti-alias at 96 kHz - and draws in `RGB_PANEL_UNAVAILABLE`. A dimmed control still takes edits, so settings can be
prepared before they are used.

## 4. Controls
A dial's text is `format` applied to `plainMin + step x plainStep` (ASCII only: the glyph atlas has no degree sign).
A choice is a button opening a menu of its names; the release of the click that opened it is not a choice. A choice of
exactly two is a button that flips on the release that lands on it instead, and one of whose names is Off, Rest or
Bypass is drawn lit in its section's colour when on and dimmed with light text when off (the AllAlike panel-layout
rules).

## 5. One panel per process
The state is file-scope, as it was in every product's copy: the host is asked for every parameter before each frame
and click (`sync`), so two editors of the same product open at once each draw and hit-test their own values. A
product links its own copy of the library, so two products never share it.

## 6. Preferences and the Controls menu
`synthlib_panel_ui_prefs_init()` opens the product's prefs and restores the dial mode (`dialMode`: Rotary, Vertical,
Horizontal) and the look (`knobStyle`: Shaded or Shaded + Skirts, utilsGraphics.h notes §15), the keys every Alike already saved under, so nothing is
lost moving to this. `synthlib_panel_ui_open_controls_menu()` is the Controls menu every panel had its own copy of; a
product puts it in its menu bar beside its own menus.

## 7. What a product adds: the hooks
`tSynthLibPanelUiHooks` lets a product keep what is its own while the panel does the rest, every hook optional:
`drawBefore` (after the title: OneShot's sample bar, tabs and waveform), `drawHeading` (beside a section's title:
OneShot's oversampling button), `press` and `release` (its own buttons, armed with `synthlib_button_press()` and taken
on the release; `release` answers true for a button it armed), `key` (with no popup open: OneShot's arrows and Space),
`lit` (greying from the product's own rule, beside `tSynthLibLitWhen`) and `text` (a value's text from the product's
parameter table, in place of `format`). With `dimmedRefusesEdits` a greyed control takes no press (OneShot's rule)
instead of being prepared for later (ModAlike's). `controlWidth` and `sectionsTop` place the sections under what the
product draws above them. A control of kind `eSynthLibControlToggle` flips Off/On whatever its names; its steps may
come from the product's parameter table through `synthlib_panel_ui_set_steps()`.

## 8. The parameter base: layers
The panel holds the host's parameters by host id (up to `SYNTHLIB_PANEL_UI_MAX_PARAMS`). A control's `paramId` is
relative to the base set by `synthlib_panel_ui_set_param_base()`, so one table serves every layer of a product whose
layers are a stride of ids apart (OneShot's and UltraAlike's four): a tab moves the base, and the hooks are handed the
values from the base on. A product with its own ids to read does its own sync through `synthlib_panel_ui_set_value()`,
and edits a control of its own (a layer's Mute) through `synthlib_panel_ui_edit()`.

## 9. Pages
A product whose pages sit under the title gives `pages`, `pageCount` and `tabsTop`: the panel draws the tabs, a
press arms one and its release shows that page (buttonPress.h), and the sections are the page's. Each title is
measured at the height a button draws it, padded either side, and the padding shrinks so a long row of tabs still
fits the panel. Below two units of padding (2026-12-16, ProphAlike's eighteen pages) they share out evenly over as
many rows as they need at that padding, each row padded to fit on its own, as far apart as the tabs in a row, and the sections move down by the rows
added. A product whose tabs fit one row is drawn as before. A panel holds up to 32 pages; it held 16 until then, and a seventeenth was silently not drawn. A product drawing its tabs somewhere of its own (UltraAlike, under its waveform) leaves `pages`
NULL and calls `synthlib_panel_ui_set_sections()` itself.

## 10. Envelopes
A section with an `envelope` draws it (SynthLib's `envelopeView`) in three control columns at its start, the
section's dials after it. A point follows the pointer: a press on it holds it (and the pointer stays in view, as in
Rotary), a drag moves its time sideways and its level up or down, Shift finely, and a point can move two
parameters at once. The view reads the dials through the panel's values; `envSeconds` and `envLevel` turn a dial's
value into the product's own times and levels, and its steps are the parameter table's (`set_steps()`), else 127.

## 11. What a control shows
A control's text is, in order: the product's `text` hook, else the control's names or its plain value; then, for a
dial, the `units` hook (the value in hertz, seconds, decibels); then the `display` hook, which may also move where
the dial points - a control linked to another shows the other's position and says so (a voice limit reading Mono
in mono). An Off/On that is on but cannot do its work (a hardware link with no output port, or one another instance
holds) is drawn amber with the reason as its text, by the `warning` hook.

## 12. The one-to-one mark
`set_unity()` names a dial's step that means one to one (keyboard tracking at 100%): the dial is drawn gold there,
the one gold every Alike uses for it, and a double-click goes back to it.

## 13. Long lists
A list of up to 32 entries opens in columns of eight. A longer one of short entries (a delay's sync values, a list
of numbers) opens in 16 columns of narrow cells, as wide as the widest entry and never under 40 units; a longer one
of long names (TiAlike's wavetables) in columns of 22, cells at least 118 units wide. Before the move only Nl3Alike
and TiAlike did either; Sn2Alike and ProphAlike cut a list at 32, so the last three of their 35 sync values could not
be chosen from the menu. A list stops at its first NULL entry.

Past 128 entries (2026-12-30: the Hydrasynth's 219 waves and 330 destinations, cut at 128 until then) the cells are only as
wide as the widest entry and there are as many columns as the canvas takes; what is still too tall scrolls. The most is 512.

## 14. What a product shapes for itself
- **Gap**: an empty place in a row, where the other Alikes have a control this one does not (Pulse2Alike).
- **Custom**: a control the product draws and presses itself, in its column and around its dial's square
  (`drawControl`, `pressControl`) - TiAlike's wavetable Prev/Next. The product arms its own buttons with
  `synthlib_button_press()` and takes them in its `release` hook.
- **fitChoices**: a list button as wide as its longest entry needs, from one column to two, worked out once per control
  (TiAlike, whose modulation targets have long names).
- **names**: a list's entries as they stand now, when they depend on another parameter (TiAlike's Wave lists the
  wavetables while its oscillator reads tables).
- **drawDial**: drawn over a dial after it (TiAlike's Osc Volume drive arc); **drawAfter**: after the sections, before
  the menu bar (Pulse2Alike's arpeggiator steps).
- **open_menu**: a product's own list (an arpeggiator step's event), taken on the release like a control's, with the
  choice handed to the product's callback.
- **page() / tab_rect()**: the page shown, and where a tab was drawn - the tabs are drawn before `drawBefore`, so a
  patch bar can line up with one (Pulse2Alike's starts above AMP).

## 15. Sections a product hides

`hooks.shown` is asked for every section each time the page is laid out (every frame); false leaves the section out
and the ones after it close up. It is for a page whose controls depend on a mode - a synthesizer whose oscillator
slot holds one of several models, each with its own parameters - where dimming (§3) would leave most of the page
dark. The parameters of a hidden section keep their values and still take automation; only the panel stops showing
them. With no hook every section is shown.

## 16. Undo and redo
Every panel has an Edit menu, put in after File (first, where a product has no File menu), so every Alike gets it in
the same place with no change of its own: "Undo Cutoff" and "Redo Cutoff", or "Can't Undo" greyed out of use. Cmd-Z
undoes and Shift-Cmd-Z redoes (Ctrl-Z, Ctrl-Shift-Z and Ctrl-Y on Windows and Linux) where the host lets the keys reach the
panel; Live keeps Cmd-Z for its own undo. The letter is looked for in the codepoint: no view sends one as a GLFW key, and
until 2026-12-22 that was where it was looked for, so the keys did nothing. The stack is `synthlibUndo.c`'s: each press opens a step and its release
commits it, and each key does both around its handling, so a drag, a double-click back to the default, a list's
choice or a preset loaded from a menu is one step. A step is named for the control shown for the parameter it changed.
Undoing sends the old values through `synthlib_panel_ui_edit()`, so the host sees an undo as an edit like any other. The
same two actions are the circular-arrow buttons at the right end of the menu bar (`menuBar.c` notes §2), which the
panel hands its stack to.

## 17. Something of the product's beside a control (2026-12-20)

`drawBeside`, if set, is called after every control is drawn, with the control's column: its full width, from its
label's top (16 units above the dial's square) to 20 units below the square, the area a click on the control falls
in. A choice or an Off/On button uses only the band across the square's middle, so the product has the space above
and below it. First user: 808Alike's and 909Alike's meters of each voice's own output, under its MAIN/OWN button.

## 18. A control's own colour (2026-12-20)

`colour`, if set, gives each control's colour from its section's, before the dimming of an unlit control. First
user: 808Alike's and 909Alike's dials that the original machines lack, drawn darker than the original's.

## 19. A Custom control's buttons on the release (2026-12-20)

Buttons act on the release over them, as the toggles and tabs do (owner, 2026-12-20); a sequencer's steps act on the
press. A Custom control is pressed through `pressControl` first, which takes what acts on the press (TiAlike's table
steps) by answering true. Otherwise, if the product gives `releaseControl`, the control is held as a button and
`releaseControl` gets the release point when the release lands on the same control, so a press dragged off it does
nothing.

## 20. A browser's scroll bar dragged (2026-12-21)

The preset and file browsers drag their scroll bar from the pointer's moves, which G2Alike passes them itself. On a
panel the drag reaches only `synthlib_panel_ui_pointer()`, which stored the point and passed nothing on, so the
bar did not follow and only the wheel scrolled (owner, in the x0x preset browser). It now hands the point to
whichever browser is dragging. The panel view also leaves a press on an open pop-up out of its file drag (§14 of
`synthlibPanelView.m.md`), so a drag on the browser over the SEQ tab's DRAG MIDI cannot start one.

## 21. Cards (2026-12-22)
`cards` in the descriptor gives a product the AllAlike look: each section on a card of its own, all on one grid.
- **The grid.** The width between the margins (13 either side) holds as many whole columns as `controlWidth` allows, and
  the columns share what is left, so a control stands under the one above it whatever sections they are in. Sections
  meet without a gap; a card stands 3 inside its columns, which leaves 6 between cards both ways. The last card of a row
  runs to the right edge.
- **Text is centred** over and under its dial, and in its button. A button stands clear of its column's edges.
- **The divider** under a title is in the section's colour, grey where the section is unavailable. A title too long for a
  narrow card is drawn smaller.
- **A section with no title carries on the card before it:** under it, in its own columns, one heading shorter. Where it
  has no room there it takes a card of its own.
- **List buttons** in a section of one or two controls take up to two columns, as `fitChoices` does everywhere; widths are
  whole halves of a column.
- **Tabs** share the width, all as wide as each other where the longest title allows, else each padded alike.
  `tabsAsTitled` keeps them as wide as their titles, for a product that draws beside them (a second preset row).
- **What a product draws itself** (a step grid, a pad) goes on `synthlib_panel_ui_draw_card()`, first. A Custom control's
  column is given to its hooks already inset. An area inside a row can be a titled section of Gap controls.
A row is 101 high, so four rows under one row of tabs need a canvas of about 500, five under two rows 612.
Off, nothing changes: a product that does not ask for it draws as before.

## 22. After a list's pick (2026-12-22)
`chose` is called once a player has picked an entry from a list control, after the edit has gone to the host: for a list
whose entries bring settings of their own (an effect's algorithm and its decay), which must not be sent when a preset or
the host's automation moves the same parameter.

## 23. A choice's name for the host (2026-12-22)

`synthlib_panel_value_name()` finds a parameter's control on a product's pages and gives the name it shows, so the
host's parameter list and automation read as the panel does. A product's `paramText` calls it before falling back to a
number: until then TiAlike showed 75 of its lists as bare numbers in a host. A control whose list changes with the
sound (the `names` hook, §14) gives its table's own names.

## 24. The instrument's front panel (2026-12-22)

`front` is a panel for `synthlibFrontPanel.c` to draw in place of sections on page `frontPage`, a page with no sections of
its own. This file is its source of parameters (`kFrontSource`). A parameter on two tabs is taken from the later one: a
product that reuses a control under another name (a vocoder's bands on the filter's cutoff) must have the plain one later.

A press on a front panel's knob comes as a `tSynthLibFrontGrab`: a parameter, or with `turn` set a control the product
keeps itself, held through a control entry of this file's own; `sweep` is a selector's narrower travel (2026-12-22).

## 25. Compare (2026-12-22)

An instrument's COMPARE button. `synthlib_panel_ui_compare_keep()` keeps every parameter as it stands, after which the
product loads the stored preset; `_compare_back()` edits back those that differ, through the host. `_comparing()` lights
the button. The load may arrive from another thread, so the stored sound is noted half a second later; an edit after that,
or another preset, ends the comparison, since that is now the sound. Only parameters are kept: a product restores a name
itself. First users: ProphAlike and Z1Alike.

## 26. A plug-in that is also an effect (2026-12-24)

`synthlib_panel_ui_set_effect()`, from the product's per-frame sync, since two instances may share the panel: the title says "FX" and
the parameter that switches the plug-in's own engine is greyed and takes no press. See `synthlibThrough.md`.

## 27. The front panel alone (2026-12-29)

With `frontAlone` the front panel is drawn whatever page is current, with no tabs and no sections, for a window wide enough to
show all of it. The page is left as it was, so going back shows the same tab. It is one instance's choice and the panel is
shared, so the product sets it, the canvas width and the panel's table in its per-frame sync.

## 28. Controls no host sees (2026-12-30)

A page may hold controls that are not the plug-in's parameters, such as an editor of the sound itself, whose values live in
the plug-in's state. They have ids of their own past the parameters (and `paramCount`, so the sync leaves them alone), the
product sets them with `synthlib_panel_ui_set_value()`, and its `edit` hook takes every change to them. Undo sees them through
the plug-in's state, as it does anything else that is not a parameter.

## 29. Tooltips (2027-01-01)

Drawn by src/tooltip.c (its notes), in the window the pointer is in only (synthlibPanelView.m notes §17). A drag and an open menu
hide them.

What a control's says: its section, name and value, then what it does: the `tooltip` hook's words for that parameter, or the
product's `help` table, or the shared words (controlHelp.c notes). With none of them, how to turn it. A front panel's control has
the words of the tab control with the same parameter; its own buttons are looked up in `help` under PANEL by their legend, and one
with no counterpart says so. `tooltipAt` is for what a product draws itself, with the area to keep clear of; or it may call
`tooltip_at()` as it draws.

Controls > Tooltips, or the `?` key (tooltip.c notes §5), turns them off, saved in the product's preferences.
