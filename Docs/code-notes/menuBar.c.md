# menuBar.c notes

The longer comments from `menuBar.c`, moved here 2026-09-12 so the code reads cleanly. The code points at each as `// notes §k`. Verbatim and in file order; each is titled by what it documents.

## 1. in `render_menu_bar()`

AN OPEN MENU STAYS LIT; A HOVER DOES NOT COUNT WHILE THE POINTER IS CAPTURED. During a
dial drag the cursor is hidden and its reported position is a relative-delta accumulator,
free to drift anywhere - drag far enough and it wanders into the bar and lights an item
under a cursor that is not on screen. sOpenIndex is deliberately still honoured: a menu
the user actually opened should stay lit whatever the pointer is doing.

## 2. Undo and Redo buttons
`menu_bar_set_undo()` puts two buttons at the right end of the bar, so they sit in the same place in every application
and plug-in drawn with this bar: an open circle with an arrowhead, turning anticlockwise for Undo (head at the top
right) and clockwise for Redo (head at the top left), Redo rightmost. Each is a button: a face in the panel's look, lit under the
pointer, drawn pushed in while held, and acting on the release over it (`handle_menu_bar_release()`, which the popups
call on every release), so a press dragged off does nothing. Greyed while there is nothing to undo or redo. The
circle is open 110 degrees at the top, so the head stands clear of the tail (owner, 2026-12-16). The owner supplies `can()` and `step()`: the plug-in panel's are its
undo stack's (`synthlibPanelUi` notes §16); an application wires its own. Added 2026-12-16 (owner).

## 3. The lit title

A title is lit under the pointer, and nothing else may ask for a frame when the pointer leaves it: the bar asks for one each time that changes. Before, a
title could stay lit until something else redrew.

## 4. Colours

`menu_bar_set_colours(bar, lit, ink)` changes the row, a lit title and the titles' text, for a product with colour themes. Without it they are as they always were. The menus that open are not changed.

## 5. Clicking the background (2027-01-01)

A click in the unused part of the bar closes the open context menu and clears the lit title.
The click is consumed so it cannot reach a control behind the bar.
