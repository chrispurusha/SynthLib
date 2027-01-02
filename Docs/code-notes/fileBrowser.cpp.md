# fileBrowser.cpp notes

The longer comments from `fileBrowser.cpp`, moved here 2026-09-12 so the code reads cleanly. The code points at each as `// notes §k`. Verbatim and in file order; each is titled by what it documents.

## 1. file scope

Left-hand quick-access column, built fresh each time the browser opens: a fixed Favorites
group (Home/Desktop/Documents/Downloads/iCloud Drive, whichever exist) plus a Locations group
with the boot volume and every currently-mounted volume under /Volumes — a real equivalent of
NSOpenPanel's sidebar rather than a hardcoded guess at what's mounted.

## 1a. `accessDenied`

AN EMPTY LIST THAT IS REALLY A REFUSAL. This browser is drawn in the window rather than being the
system's own Open/Save panel, so on macOS every folder it lists is read by the app itself - and
Documents, Desktop and Downloads are behind the privacy control (TCC). The app is asked once; a
"Don't Allow" is remembered, and from then on the listing fails with EPERM and the folder looked
simply empty, with nothing to say why (CT, 2026-10-08). Now the list says so and, on a Mac, where
to switch it back on. A permission error only: a folder that does not exist still shows nothing.

## 2. `kButtonH`

draw_button() sizes its label text directly off the height of the rectangle passed in (see
utilsGraphics.cpp — there's no separate font-size parameter), so every button here uses
STANDARD_TEXT_HEIGHT for its height, matching the text size every other button in the app
renders at, rather than a larger "easier to click" rectangle. (G2Alike's own defs.h has a
STANDARD_BUTTON_TEXT_HEIGHT alias for the same 12.0 value, but that header is app-specific and
this file can only see synthlibDefs.h.)

## 3. `button_rect()`

fromRight counts button-widths in from the panel's right edge — 0 is rightmost. x is computed
from the button's right edge inward so it can never extend past the panel (the original version
of this function computed x from the left instead, which put the rightmost button outside the
panel's own border).

## 4. `handle_file_browser_mouse_down()`

Called on mouse-down while the browser is active so Close/Cancel/Confirm can show a pressed
state while held — matches the rest of the app's convention (gTopbarControls[i].isPressed,
tSettingsPanelRects.closePressed, ...) of darkening a button's fill from mouse-down to
mouse-up rather than only reacting on click.

## 5. in `render_file_browser()`

render_rectangle_with_border() fills the whole rectangle with whatever colour is
current when it's called (see utilsGraphics.cpp) — a separate render_rectangle() fill
beforehand would just be overwritten by it, so the focused/unfocused colour has to be
set immediately before this one call, not before a preceding plain fill.

## 6. The sidebar scrolls

The places can outnumber the rows - in a plug-in window only a few fit, and the volumes, which come last, were cut
off (CT, 2026-11-12: no way to reach an external drive). With more places than rows the sidebar keeps a first row of
its own, `sidebarScroll`, and draws a scrollbar like the list's down its right edge; the rows stop short of it. The
wheel scrolls whichever of the sidebar and the list the pointer is over, the sidebar a whole row at a time. A press
on the sidebar's thumb drags it; anywhere else the list's thumb is tried. `list_scrollbar_*` keeps one drag at a time,
so `sidebarDragging` says which of the two it belongs to.
While either scrollbar is dragged no row lights up under the pointer: a drag wanders sideways over the rows, and lit
rows read as if they were being chosen (CT, 2026-11-12).

## 7. A filter
`set_file_browser_filter()` names a function that decides, by file name, which files are listed. Folders are
always listed, so the user can still move about. The filter stays set until it is changed, so a product that opens
the browser for different kinds of file sets it each time it opens one. NULL lists everything, which is the default.

## 8. The places on Windows

Desktop, Documents and Downloads are asked of Windows, not taken to be in the user's folder: OneDrive and Parallels
both move them, and leave empty ones of the same name behind (2026-12-23: a browser on a virtual machine showed
nothing at all). Every drive is listed by its letter, mapped network ones included. Volume names are not asked for, as
an absent disc or network drive can take seconds to answer. Paths are in the ANSI code page, as `fopen()` and
`std::filesystem` have them.

## 9. Keys for the list (2026-12-29)

Up and Down move the list a row, Page Up and Page Down a screenful. They scroll and choose nothing, so Return still acts
on what was clicked. Left, Right, Home and End stay with the filename.

## 10. The places on Linux (2027-01-01)

The root is "Computer", and drives are those mounted under `/media/<user>`, or `/run/media/<user>`.

## 11. `file_browser_places()` (2027-01-01)

The sidebar's own list, for a panel with a browser of its own (OneShot's). It looks at the disks each time: ask when the list is
opened or moves, not every frame.
