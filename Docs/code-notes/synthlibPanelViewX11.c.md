# synthlibPanelViewX11.c - notes

The Linux counterpart to `synthlibPanelView.m` and `synthlibPanelViewWin.c`: the same `tSynthLibPanel` contract,
drawn into an X11 child window with OpenGL (GLX) through `renderBackendGL.c`, and handed to the VST3 wrapper as a
`tSynthLibViewX11` (synthlibViewX11.h notes §1). It follows the Windows file piece by piece. All of it is under
`#if defined (__linux__)`, as the Windows file is under `_WIN32`, since every `plugin/*.c` is compiled everywhere.
First run 2026-12-19: Sn2Alike in REAPER 7.86, Ubuntu 26.04 aarch64 VM, under XWayland.

## 1. The view and the wrapper

`synthlib_panel_view_create()` makes the window as a child of the root, unmapped, and returns the struct.
`attach()` reparents it into the host's window and maps it; `destroy()` gives everything back. Events are read only
when the host's run loop says the connection has something (`dispatch()`) or on the 30 Hz `tick()`. Both run on
the host's UI thread, so every X and GL call is on one thread and XInitThreads() is not needed.

## 2. One connection and one root context

As Windows' hidden root context (Windows notes §2): a GLX context that every editor's context shares lists with,
so the glyph atlas outlives any one editor. GLX shares only within one Display connection, so there is one
connection for every view this library makes. `dispatch()` drains it and routes each event to its view by Window,
so two editors on one fd do no harm. The connection and the root context stay open until the library itself is
unloaded (a destructor), not until the last editor closes: closing them would free textures the renderer still
holds the names of.

## 3. A window the host has already destroyed

When a host destroys its own window before calling `removed()`, ours goes with it, and `XDestroyWindow()` then
fails with BadWindow. Xlib's default error handler ends the process, the host's included. So destroying goes
through `x_quietly()`, which swaps in a handler that ignores the error for that one call and puts the host's back.
Only destroying is guarded. A host that destroyed its window and then went on resizing or drawing the editor before
`removed()` would still reach Xlib's default handler, the next X call failing. Normal hosts call `removed()` first.
No permanent handler is installed instead, since it would be process-wide: the host's as well as ours.

## 4. The GLX format

As Windows notes §5: `GFX_MSAA_SAMPLES` (4) samples if the driver has a format with them, a plain double-buffered
one if not. Of the formats offered, the first with a 24-bit visual is taken. A 32-bit one has an alpha channel that
a compositor may show through the host's window.

## 5. A dial drag where the pointer is absolute

Windows notes §6, unchanged: each move counts from the one before, the pointer is put back (`XWarpPointer`) only
past `WARP_RADIUS`, and a put-back that does not hold turns put-backs off for the process. Under XWayland a warp
holds only while the pointer is locked, so on a Wayland desktop it never does, and the first drag turns put-backs
off. The pointer is hidden with a blank cursor rather than the XFixes extension, so the core protocol is enough.

## 6. Key repeat

X reports a held key as a release followed by a press with the same time. A release whose next event is such a
press marks that press as a repeat, which is what the panel's `key()` is told.

## 7. No vertical sync

`glXSwapBuffers()` would otherwise wait for a vertical blank, holding up the host's UI thread, which every editor
and the host itself share. The swap interval is set to 0 through GLX_EXT_swap_control, or the MESA one, when the
driver has either.

## 8. Not yet working: virgl inside REAPER (2026-12-19)

In the Parallels VM (Mesa's virgl driver), nothing GL draws lands inside REAPER's process: the window stays black.
A glClear() reads back as black, even into a fresh top-level window and context the plug-in makes itself. The same
file in a standalone test program draws correctly on virgl, with or without GTK initialised first and built
non-PIE like REAPER. REAPER with Mesa's software renderer (`LIBGL_ALWAYS_SOFTWARE=1`) draws the panel correctly.
Not changed by LIBGL_DRI3_DISABLE, mesa_glthread=false, the shader cache or the locale. So it is virgl in REAPER's
process, not this file. To be checked on real hardware.

## 9. The focus a press takes (2026-12-22)

A click makes the window manager focus the top-level window, and the press then moves the focus on to the view. As the
pointer is inside the view, X sends the view a FocusOut with detail NotifyPointer just before its FocusIn. That is not a
loss of focus, and ending the drag on it stopped every drag as it began. Any other FocusOut still ends one.

## 10. A right-click (2026-12-22)

Button 3 asks the panel's `contextPress` at the point clicked, as the Mac and Windows views do (Windows notes §7), and a
right-click during a drag is dropped. One difference: a click the panel does not take goes no further. X gives a button
event to the innermost window that asked for button presses, which is this one, so the host never sees it.

## 11. Pop-ups: the scrollbar and the wheel (2026-12-29)

Reported on Debian 13 in REAPER: no list in a pop-up could be scrolled, by its scrollbar or the wheel. Two faults, both
in the Windows view too.

- **Scrollbar.** A pop-up takes a press without grabbing, so the view held nothing, and `move()` passed a move with the
  button down to `dragTo` or `dragBy` only while something was held. The bar follows the pointer
  (`synthlibPanelUi.md` §20), which was never told. A move with nothing held now goes to `pointer`, as on the Mac.
- **Wheel.** `scroll` takes logical units, and a row of a list is 20 of them; a notch was sent as 1, a twentieth of a
  row. It is `SYNTHLIB_WHEEL_NOTCH`, 60: three rows, the usual step on both systems.
