# synthlibWindow.c notes

The longer comments from `synthlibWindow.c`, moved here 2026-09-12 so the code reads cleanly. The code points at each as `// notes §k`. Verbatim and in file order; each is titled by what it documents.

## 1. file scope

THE ONE PLACE A BACKEND CHANGES WHAT THE WINDOW IS, and it is a window concern rather than a
drawing one. OpenGL wants GLFW to create a context alongside the window and make it current.
Metal wants GLFW to create NO context at all — GLFW_NO_API, the same hint a Vulkan application
uses — and then takes the NSWindow and puts a CAMetalLayer on it.

The tests below are RUNTIME, not #ifs, because both backends are in the binary and the choice
comes from a saved setting. This function being the difference between them is also why the
choice must be made before the window is created and cannot change while running.

## 2. `SYNTHLIB_WINDOW_MIN_DIVISOR`

The window minimum, as a divisor of the design size. 640x360 for a 2560x1440 target, and still
exactly the locked 16:9. The old TARGET/8 allowed a 320pt window, which on a 1x display is a 320px
framebuffer — gGlobalGuiScale 0.25, putting body text at ~3px and the small labels at ~2px,
unreadable however well they are rendered. At 640pt the 1x case bottoms out at ~6px, which is not.

## 3. `gCallbacks`

Which optional callbacks were actually registered, so the close handler can unregister exactly
those and nothing else. Kept rather than re-derived because "unregister everything" would call
glfwSet*Callback on a window during teardown for events the app never asked about — harmless
today, but the reason EmuUtility's hand-written copy of this had already gone stale was that the
register and unregister lists were two separate hand-maintained things. Here they are one.

## 4. `content_scale_callback()`

Fires when the window moves to a display with a different HiDPI scale (e.g. dragging from a Retina
built-in display to a non-Retina external one, or vice versa) — see synthlibScale.h's own comment
for the bug this fixes (gContentScale used to be hardcoded 2.0f, so anything deriving a screen
position from gGlobalGuiScale landed mispositioned wherever the real scale was not 2.0).

## 5. `gHandlers`

── The normalised shims ─────────────────────────────────────────────────────

The boilerplate that used to be repeated around every event in every app, once. See
tSynthLibInputHandlers in the header for what this deliberately does NOT take over.

## 6. in `synthlib_window_create()`

GLFW_SCALE_FRAMEBUFFER, not GLFW_COCOA_RETINA_FRAMEBUFFER. The old name is a LEGACY ALIAS,
not a deprecated behaviour: glfwWindowHint() falls both through to the same
_glfw.hints.window.scaleFramebuffer (glfw/src/window.c), so this is a rename and nothing more.
The new name is the honest one — the hint stopped being macOS-specific in GLFW 3.4, and a
Windows or Linux build wants it too, which is the point at which the Cocoa name would have
started to mislead. Needs GLFW >= 3.4; the bundled copy is 3.5.1.

## 7. `shim_cursor_enter()`

AN OPEN MENU DOES NOT SURVIVE THE POINTER LEAVING THE WINDOW (2026-09-18, CT: "if cursor moves
outside of window, open menus could close"). Before this, a menu opened and then abandoned sat there
until something else was clicked - there was no cursor-enter callback anywhere in the library or in
any of the three applications.

CLOSING IS SAFE BECAUSE MENUS ARE CLAMPED. `clamp_menu_to_screen()` keeps every frame inside the
window, so leaving the window IS leaving the menu: there is nothing left to aim at, and the usual
objection to closing on leave - that the user is only overshooting an item near the edge - cannot
arise. No guard on a held mouse button is needed for the same reason.

SYNTHLIB'S OWN DOING, NOT THE APPLICATION'S. The menu belongs to contextMenu.c, so this shim closes
it directly and is registered unconditionally, unlike every other shim here, which exists only when
the app supplied a handler. An app that also wants to know the pointer crossed the edge supplies
`cursorEnter`; it does not have to, and none of the three does today.

ENTERING DOES NOTHING. A menu closed on the way out should not reappear on the way back in.

Unregistered in `synthlib_window_close()` with the rest: GLFW can deliver events between the close
request and the loop noticing, and this one would reach into menu state the app is tearing down.

## 8. `freeAspect` (2026-11-16)
An app whose canvas copes with any shape can set it, and the window is then held only to its minimum size, not to
target width:height. G2Alike does (its module area shows more or less of the patch, as its plug-in's does since
synthlibPlugin.h notes §25a); SynthPatchLibEdit and EmuUtility leave it false and keep the locked ratio.

## 9. in `synthlib_window_create()`, Windows and Linux

GLFW_SCALE_TO_MONITOR: on Windows a window's size is in physical pixels, where macOS's is in points, so
the same `targetWidth / SYNTHLIB_WINDOW_MIN_DIVISOR` opened at half the Mac's size on a 200% display (the
Parallels VM, 192 dpi). The hint multiplies the size asked for by the monitor's content scale, and keeps
it right when the window moves to a monitor with a different one. Cocoa ignores it; it is under `_WIN32`
all the same, so the Mac compiles what it did. A size saved from an earlier run (`windowWidth`) is in the
same pixels and still wins. The minimum size, `glfwSetWindowSizeLimits`, is not scaled: on a 200% display
the window can be dragged smaller than on a Mac.

Linux has it too (2026-12-22): under X11 a window's size is in physical pixels as well, and the scale is `Xft.dpi`.
