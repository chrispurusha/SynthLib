# synthlibFrontPanel.c - an instrument's front panel (2026-12-22)

The instrument's own knobs, buttons, lamps and display, drawn (no pictures) from one set of slightly stylised parts, so
every product's panel is of one family. A product supplies a table of parts and a few hooks; nothing here names an
instrument, an engine or a parameter.

## 1. The table
`parts` is a list of plates, lines, legends, knobs, encoders, buttons, LEDs and one display, each at its place in the
table's own units; `x`, `y`, `originX`, `scaleX` and `scaleY` put those on the canvas. For a knob or a button `h` is the
width its legend may take. A legend shrinks to fit. A control the product has no use for is still drawn, in `dimInk`, so
the panel keeps the instrument's look; pressing it says "Not in this plug-in".

## 2. Knobs
Which parameter a knob turns is asked of the product each time (`knob`), because on an instrument it depends on the lit
buttons. The ring of dots is lit up to the value. An encoder turns the parameter at its place in the display.

## 3. What a button does
- **Toggle, Set**: a parameter, directly. **Select, Next**: one of the panel's own groups (which oscillator, which LFO).
  Groups are the panel's, not the sound's: they are not saved.
- **Menu, Page, Exit**: the display (§4). **Undo**: undo, and redo with the shift group on.
- **Product**: the product's `press` hook, and `lit` for its lamp.

## 4. The display
For 2.5 s after a control moves it shows that control; else the open menu's page; else the product's `rest` text.

A **menu** is a list of items, each a parameter under the name the instrument gives it, `displayValues` of them a page, in
the instrument's order. An item of `SYNTHLIB_FRONT_NONE` leaves its place empty, which is how a page holds fewer than it
could. A page's first item may give the page a title of its own. Only pages with something to work belong in the table:
what the plug-in has no counterpart for is left out, and the page numbers count what is there.

`siblings` menus in a row are one menu for each value of a group (oscillator 1, 2, 3): the display follows the group while
the menu stays open, and keeps its page where the sibling has one. `synthlib_front_panel_show()` shows a few items of the
product's own choosing, copied, for a button that needs more than its lamp to say what it did.

## 5. The press
A button is a cap in a well. Pressed, the cap sinks, darkens a little and loses its highlight; let go, it springs back. A
click can be shorter than a frame, so a cap stays down for a least time before it rises. The sink is shallow (owner): a
deep one looked wrong on small buttons.

## 6. Who holds the parameters
Everything about a parameter comes through a `tSynthLibFrontSource`: whether it exists, its value, steps, text and name,
and how to edit it, start a drag on it and undo. In a plug-in `synthlibPanelUi` is the source (its notes §24). An editor
for the real instrument can show the same panel by supplying its own, with the same parameter ids in the table or a map to
them; the panel needs no change. It still uses a product's table and hooks, which must then not call the plug-in
themselves.

## 7. Proportions and filler (2026-12-22)
A panel keeps the instrument's own proportions (owner), so it rarely fills the page: it stands in the middle, as wide as
the page allows. `fillTop` and `fillBottom` have the space above and below drawn as plain blanking plates, as in a rack.
The dots round a knob scale with it. `buttonLegendW` is the width to the next button where the buttons are small.

## 8. Selectors, rockers and knobs of the product's own (2026-12-22)
A **Selector** is a knob for a list: 150 degrees from end to end, its places written round it (`second`, a line each, `|`
for a second line within one), each turned outwards and shrunk to stay within the part's width `h`. The drag follows the
pointer over the same 150 degrees. `knobStyle` draws every knob on the panel the same way (one look per panel, at the hardware's different sizes); with
`eSynthLibFrontKnobsPointer` that is, a dark body, a
bright cap and a pointer, and keeps its ring of dots. `legendsAbove` puts the knobs' names over them, and `textMinH` lets
lettering shrink further than usual to stay in its width.

A **Switch** is a rocker, wide or upright by its `w` and `h`, with `does` and the lamp's rule as a button's; the half
pressed in is the lit one, at the left or top with `b` 1, else at the right or bottom.

A knob that is not one parameter: the product's `knob` hook returns `SYNTHLIB_FRONT_OWN`, `own` says where it stands, how
many places it has, its name and text, and `turn` takes the new place. The source's `grab` carries all that.

A Product button with `b` `SYNTHLIB_FRONT_REPEATS` steps on while held. `synthlib_front_panel_step()` moves the display's
current parameter (a fine one by 1/127 of its travel) and `_move()` the cursor, drawn while the group `cursorGroup`
names, less one, stands at anything but 0.

## 9. Wheels, pads and keys (2026-12-22)
A **Wheel** is turned up and down (`b` 1 smooth, 2 a stick moved sideways, 3 a slider), a **Pad** is touched, **Keys** is a
keyboard. Their hooks give and take 0..1 from the left and from the bottom; `key` has a note and its velocity, 0 for one let
go. The editor's thread presses keys, so a product passes them to its audio thread through a `tSynthLibKeyRing` and plays
them at the block's start. A pad's axes also need dials of their own beside it, or a host cannot be shown one axis alone to
map (owner).

## 10. A display of two lines (2026-12-22)
A title, then the page's parameters side by side as "label value", a long one running on over the empty places after it.
The knobs under it turn them. `synthlib_front_panel_open_menu()` and `_close()` do what the instrument's page keys need, and a
quiet knob (`b` 1) moves without its value taking the display over.

## 11. LEDs, slots and drawn lines (2026-12-22)
Endless knobs in a ring of LEDs (`leds` may give two ends of a range), buttons in square slots that stay down with their rim
lit (`slotButtons`), LEDs shaped as arrowheads (left, right, up or down), LED figures, plates with round corners, a triangle under a line, and
**Stroke**: a line through points on a 10 by 10 grid, for wave symbols.

## 12. A panel wider than the page (2026-12-22)
A long keyboard at its own proportions would be too small to read. With `viewWidth` the panel keeps a readable size and
slides under the page; below it stands a map of the whole panel with the part in view marked, dragged or pressed to slide.
Scrolling sideways slides it too. The narrow capped knob and the slider wheel came with this panel.

## 13. A display of characters (2026-12-22)
Two lines of 5 by 7 dots, whose text is wholly the product's (`screen`), with a cursor. True from the hook means it shows
every control's value itself, so the panel's own message does not take over. Knobs may have a 0 to 10 scale
(`knobFigures`), buttons a round dish with their figure in it (`dishButtons`).

## 14. An LCD with large figures (2026-12-22)
Large segment figures over two lines of characters, the second reversed. Steel knobs are endless and turned metal; `a` 1
gives one a mark.

## 15. Chrome, lines and sliders (2026-12-22)
Chrome and Line knobs have eleven ticks round them; a Line knob with `b` 2 has a coloured cap, and `knobColour` its body's
colour. `metalButtons` draws each button at its own `w` by `h` in its own fill; an LED with `h` is a window. A **Slider** is a
parameter's: `b` 2 puts its first place at the top or right, `a` draws a scale on either side.

A panel with no display sets `valueTags`: the control turned shows its value beside it, and a dead one says it is not in
this plug-in. `synthlib_front_panel_time()` is for a lamp that blinks.

## 16. Lines round a pointer (2026-12-23)
`knobLines` draws that many lines out from a Pointer knob in place of its ring of dots, for a panel with its scales printed on
it. They do not light with the value; the pointer shows it.

## 17. Keycaps (2026-12-24)

`capButtons`: rubber keys with round corners, each its own `w` by `h` in canvas units and in its `fill`. `second` is the
legend on the cap and `text` the smaller one beneath, in `shiftInk`; both dim on a button that does nothing. A lit one glows
in `litColour` through its rim and its legend.

## 18. A graphic display (2026-12-28)

`dots` gives the whole display as 128 by 64 dots, 1 for a dark one, and draws everything on it: pages, pictures, and what
a control just turned stands at. The panel only turns them into rectangles, a run at a time and over as many rows as have
the same run, so a picture costs a few hundred at most.

## 19. What is under the pointer (2027-01-01)

`synthlib_front_panel_under()`: the knob or button there and the parameter it turns now, for its tooltip. The same tests as a press.
A part whose legend is missing, or shared with another, and a wheel or a pad, has its words from the panel's `tips`, by kind
and id, asked first; the others' are in the
product's help table under PANEL.

## 20. A display with a home page, a soft key and lit pads (2027-01-01)

`homeMenu` is the page the display rests on, for an instrument whose knobs under the display work with nothing opened; `rest` then
gives its title line (the first at the left, the second at the right) and the cursor keys work on it. `menu_open()` is still false there.

An item of `SYNTHLIB_FRONT_OWN_ITEM(n)` is on a page but is no parameter: the `own` and `turn` hooks keep it, called with that value
as its id. The numbers stand just under `SYNTHLIB_FRONT_OWN`, far above any parameter's.

`softKey` names what the key under the display does now, at the display's foot; the key itself is a Product button. The values move up to
make room. `glow` lights a pad from behind in `glowColour`, over its fill.

## 21. Two displays, and spun knobs (2027-01-01)

An instrument can have two displays: one for the sound and for what was just turned (`b` 1, `rest`'s two lines, each halved at a
space where it is too long), one that always shows the page (`b` 2). With `homeMenu` the second is never empty. `displayRows` puts
the page's columns in rows, each parameter over or under its own knob, with the title and page number in a small line above them.

`eSynthLibFrontKnobsSpun` is a silver knob with a dark line. An encoder in that style has no line: it is endless, and the ring of
lamps round it, lit in `litColour` up to the value, says where it stands.
