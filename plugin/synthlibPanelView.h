/*
 * SynthLib - common library for synthesizer editor applications.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/synthlibPanelView.h.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_PANEL_VIEW_H__
#define __SYNTHLIB_PANEL_VIEW_H__

// notes §1

#include <stdbool.h>

#define SYNTHLIB_WHEEL_NOTCH    (60.0)   // one notch of a wheel in logical units: three rows of a list. X11 notes §11

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    // The panel's logical width. Every coordinate the plug-in sees is in these units, scaled to
    // whatever size the host makes the view, so the panel is the same shape at any size.
    double canvasWidth;

    // OPTIONAL, notes §4: the width now, for a panel with a second layout; NULL for canvasWidth always.
    double (*canvasWidthNow)(void * user);

    // Once per view, after its drawing surface exists.
    void (*init)(void);

    // BEFORE EVERY FRAME AND EVERY CLICK, on the main thread: put THIS editor's state into the draw
    // layer. Both siblings keep that state file-scope, so with two editors open whichever set it last
    // would otherwise draw - and, worse, hit-test - for both.
    void (*sync)(void * user);

    // One frame, in PHYSICAL pixels.
    void (*frame)(void * user, int pixelWidth, int pixelHeight);

    // A click, in LOGICAL units. True if it hit something; the plug-in acts on it itself - the view
    // only redraws.
    bool (*click)(void * user, double x, double y);

    // Where the pointer is, in logical units, so an open drop-down can highlight under it.
    void (*pointer)(double x, double y);

    // Is a drop-down open? A bare mouse move repaints only then.
    bool (*menuActive)(void);
    // OPTIONAL. True while the panel has asked for no repainting - the view then stops its timer as it does
    // for a hidden window, and draws only after a click, so a click on the panel's own toggle resumes it.
    // NULL means never paused, which is every panel written before this existed.
    bool (*paused)(void * user);

    // OPTIONAL: a real press, drag and release, for a panel with dials. With press set, a drag is no longer
    // a stream of clicks: press says whether it grabbed something to drag, and if it did the pointer is
    // hidden and held still, and dragBy reports the movement in logical units (y positive downward) until
    // release, when the pointer reappears where it was. Shift and the other modifiers are kept current in
    // SynthLib's inputState throughout, so dial_drag_pixels_for_full_range() slows a Shift-drag. NULL keeps
    // the click-stream behaviour every panel before it was written for.
    bool (*press)(void * user, double x, double y);
    void (*dragBy)(void * user, double dx, double dy);
    void (*release)(void * user, double x, double y);

    // OPTIONAL: the scroll wheel or a trackpad's two-finger scroll, in logical units at (x, y); dy is
    // positive when the content should move up (scrolling down a list). NULL ignores scrolling.
    void (*scroll)(void * user, double x, double y, double dy);

    // OPTIONAL: a drag that keeps the pointer, as a rotary dial wants. Asked at each grab: true leaves the pointer
    // visible and free, and dragTo then reports where it is, in logical units, instead of dragBy. NULL (or a
    // missing dragTo) keeps the hidden-pointer drag above.
    bool (*keepsPointer)(void * user);
    void (*dragTo)(void * user, double x, double y);

    // OPTIONAL: a key while the view has the keyboard (it takes it on a click). An editing key arrives as its GLFW
    // key code (Escape, Return, Tab, Backspace, Delete, the arrows, Home/End, Page Up/Down) with codepoint 0; any
    // other key as GLFW_KEY_UNKNOWN (-1) and the character it typed - the two SynthLib's popups take. True if
    // the panel used it; otherwise the key goes on to the host. NULL leaves every key to the host.
    bool (*key)(void * user, int glfwKey, unsigned int codepoint, bool isRepeat);

    // OPTIONAL, notes §2: a drag out of the view as a file, such as a MIDI clip onto a host's track. Asked once, when a
    // press that grabbed nothing starts to move, with where it was pressed: true with the path of a file written for
    // it, which the view hands to the system's drag. NULL: nothing is dragged out (and on Windows and Linux, so far).
    bool (*dragOut)(void * user, double x, double y, char * path, size_t len);

    // OPTIONAL, notes §3: a right-click (or Control-click) at (x, y), for a menu of the panel's own. True if it used it;
    // false passes a right-click on to the host and a Control-click on as an ordinary press. NULL: neither is offered.
    bool (*contextPress)(void * user, double x, double y);

    // OPTIONAL, notes §5: files dragged onto the view from the system or another window. dropOver is asked as they move,
    // and once with inside false when they leave: true where a drop would be taken. drop has their paths, in UTF-8 on
    // the Mac and Linux and in the system's code page on Windows, as fopen() wants them. NULL: nothing can be dropped.
    bool (*dropOver)(void * user, double x, double y, bool inside);
    bool (*drop)(void * user, double x, double y, const char *const * paths, int count);
} tSynthLibPanel;

#define SYNTHLIB_DROP_MAX    (32)    // files taken from one drop

static inline double synthlib_panel_canvas_width(const tSynthLibPanel * panel, void * user) {
    double width = (panel == NULL) ? 0.0 : ((panel->canvasWidthNow != NULL) ? panel->canvasWidthNow(user) : panel->canvasWidth);

    return (width > 0.0) ? width : 1.0;
}

// An NSView *, RETAINED (+1), as a void * - which is what SynthLib's createView() contract wants. The
// panel description is NOT copied: pass something with static storage. `user` goes back to every call.
void * synthlib_panel_view_create(const tSynthLibPanel * panel, void * user, double width, double height);

// notes §17: the `user` of the view the pointer is over, or NULL. Main thread
void * synthlib_panel_view_pointed_at(void);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_PANEL_VIEW_H__
