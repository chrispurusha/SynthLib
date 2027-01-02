/*
 * SynthLib - a plug-in's own drawn panel on Linux, the X11 counterpart to synthlibPanelView.m.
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
// Notes: Docs/code-notes/synthlibPanelViewX11.c.md - "// notes §k" refers there.

#if defined (__linux__)

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <GL/gl.h>
#include <GL/glx.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "renderBackend.h"
#include "inputState.h"
#include "synthlibPanelView.h"
#include "synthlibDrop.h"
#include "synthlibViewX11.h"
#include "synthlibLog.h"

#define KEY_UNKNOWN    (-1)       // GLFW's codes, written out as synthlibPanelView.m does
#define WARP_RADIUS    (150)      // pixels from the anchor before a drag puts the pointer back - notes §5

typedef struct tPanelX11 {
    tSynthLibViewX11       view;        // what the VST3 wrapper sees; view.self is this
    const tSynthLibPanel * panel;
    void *                 user;
    Window                 window;
    GLXContext             context;
    int                    width;       // pixels, from the last ConfigureNotify or resize
    int                    height;
    bool                   ticking;
    bool                   shown;       // mapped: a hidden editor is not drawn, as Windows' IsWindowVisible()
    bool                   dirty;       // a redraw is owed: drawn once the events in hand are done
    bool                   captured;    // press() grabbed a control; the pointer is hidden and held
    bool                   following;   // press() grabbed one that keeps the pointer visible
    int                    anchorX;     // where a captured drag holds the pointer, window coordinates
    int                    anchorY;
    int                    lastX;       // the pointer at the previous move of a captured drag
    int                    lastY;
    bool                   warped;      // this drag has put the pointer back at the anchor
    struct tPanelX11 *     next;
} tPanelX11;

// notes §2: one connection, one root context and one blank cursor for every view this library makes
static Display *   gDisplay      = NULL;
static GLXFBConfig gConfig       = NULL;
static XVisualInfo gVisual;
static Colormap    gColormap     = 0;
static GLXContext  gRootContext  = NULL;
static Cursor      gBlankCursor  = 0;
static tPanelX11 * gViews        = NULL;
static bool        gWarpIgnored  = false;    // the pointer is absolute here (a VM, XWayland): never put it back
static bool        gNextIsRepeat = false;    // notes §6

static int ignore_x_error(Display * display, XErrorEvent * error) {
    (void)display;
    (void)error;
    return 0;
}

// notes §3: a window the host has already destroyed (with ours inside it) must not end the host's process
static void x_quietly(void ( *call )(tPanelX11 * w), tPanelX11 * w) {
    int (*previous)(Display *, XErrorEvent *) = XSetErrorHandler(ignore_x_error);

    call(w);
    XSync(gDisplay, False);
    XSetErrorHandler(previous);
}

// notes §4: GFX_MSAA_SAMPLES if the driver has it, a plain double-buffered format if not; and a 24-bit visual,
// not a 32-bit one whose alpha a compositor would show through
static bool choose_config(void) {
    for (int multisample = (GFX_MSAA_SAMPLES > 1) ? 1 : 0; multisample >= 0; multisample--) {
        const int     attributes[] = {
            GLX_X_RENDERABLE,   True,
            GLX_DRAWABLE_TYPE,  GLX_WINDOW_BIT,
            GLX_RENDER_TYPE,    GLX_RGBA_BIT,
            GLX_X_VISUAL_TYPE,  GLX_TRUE_COLOR,
            GLX_RED_SIZE,                                        8,
            GLX_GREEN_SIZE,                                      8,
            GLX_BLUE_SIZE,                                       8,
            GLX_DOUBLEBUFFER,   True,
            GLX_SAMPLE_BUFFERS, multisample,
            GLX_SAMPLES,        multisample ? GFX_MSAA_SAMPLES : 0,
            None
        };
        int           count        = 0;
        GLXFBConfig * configs      = glXChooseFBConfig(gDisplay, DefaultScreen(gDisplay), attributes, &count);

        for (int i = 0; (configs != NULL) && (i < count); i++) {
            XVisualInfo * visual = glXGetVisualFromFBConfig(gDisplay, configs[i]);

            if ((visual != NULL) && (visual->depth == 24)) {
                gConfig = configs[i];
                gVisual = *visual;
                XFree(visual);
                XFree(configs);
                return true;
            }

            if (visual != NULL) {
                XFree(visual);
            }
        }

        if (configs != NULL) {
            XFree(configs);
        }
    }

    return false;
}

static bool ensure_display(void) {
    if (gRootContext != NULL) {
        return true;
    }

    if (gDisplay == NULL) {
        gDisplay = XOpenDisplay(NULL);
    }

    if ((gDisplay == NULL) || !choose_config()) {
        synthlib_log_line("panel X11: %s\n", (gDisplay == NULL) ? "no X display" : "no GLX format");
        return false;
    }
    gColormap    = XCreateColormap(gDisplay, RootWindow(gDisplay, gVisual.screen), gVisual.visual, AllocNone);
    gRootContext = glXCreateNewContext(gDisplay, gConfig, GLX_RGBA_TYPE, NULL, True);

    if (gRootContext == NULL) {
        synthlib_log_line("panel X11: no GLX context\n");
        return false;
    }
    char   nothing[8] = {0};
    Pixmap blank      = XCreateBitmapFromData(gDisplay, RootWindow(gDisplay, gVisual.screen), nothing, 8, 8);
    XColor black      = {0};

    gBlankCursor = XCreatePixmapCursor(gDisplay, blank, blank, &black, &black, 0, 0);
    XFreePixmap(gDisplay, blank);
    return true;
}

// notes §2: let go of the connection and the root context only as the library itself is unloaded
__attribute__((destructor)) static void close_display(void) {
    if (gDisplay == NULL) {
        return;
    }

    if (gRootContext != NULL) {
        glXMakeCurrent(gDisplay, None, NULL);
        glXDestroyContext(gDisplay, gRootContext);
    }

    if (gBlankCursor != 0) {
        XFreeCursor(gDisplay, gBlankCursor);
    }

    if (gColormap != 0) {
        XFreeColormap(gDisplay, gColormap);
    }
    XCloseDisplay(gDisplay);
    gDisplay = NULL;
}

static tPanelX11 * view_for(Window window) {
    for (tPanelX11 * w = gViews; w != NULL; w = w->next) {
        if (w->window == window) {
            return w;
        }
    }

    return NULL;
}

static void make_current(tPanelX11 * w) {
    if (glXGetCurrentContext() != w->context) {
        glXMakeCurrent(gDisplay, w->window, w->context);
    }
}

static double logical_per_pixel(tPanelX11 * w) {
    double width = synthlib_panel_canvas_width(w->panel, w->user);

    return (w->width > 0) ? (width / (double)w->width) : 1.0;
}

static void sync(tPanelX11 * w) {
    if (w->panel->sync != NULL) {
        w->panel->sync(w->user);
    }
}

static void draw_now(tPanelX11 * w) {
    w->dirty = false;

    if (!w->shown || (w->width < 1) || (w->height < 1) || (w->panel->frame == NULL)) {
        return;
    }
    make_current(w);
    sync(w);
    w->panel->frame(w->user, w->width, w->height);
    glXSwapBuffers(gDisplay, w->window);
}

static void redraw(tPanelX11 * w) {
    w->dirty = true;
}

// Files dragged onto the view: synthlibDrop.h
static bool drop_over(void * self, int x, int y, bool inside) {
    tPanelX11 * w     = (tPanelX11 *)self;
    double      k     = logical_per_pixel(w);

    sync(w);
    bool        taken = (w->panel->dropOver == NULL) || w->panel->dropOver(w->user, x * k, y * k, inside);

    redraw(w);
    return taken;
}

static bool drop_files(void * self, int x, int y, const char *const * paths, int count) {
    tPanelX11 * w     = (tPanelX11 *)self;
    double      k     = logical_per_pixel(w);

    sync(w);
    bool        taken = w->panel->drop(w->user, x * k, y * k, paths, count);

    redraw(w);
    return taken;
}

static bool paused(tPanelX11 * w) {
    return (w->panel->paused != NULL) && w->panel->paused(w->user);
}

// The Mac view's 30 Hz timer, stood down while the panel asks for no repainting. The host's run loop calls
// tick() whatever this says; a view not ticking ignores it.
static void update_timer(tPanelX11 * w) {
    bool wanted = !paused(w);

    if (wanted && !w->ticking) {
        redraw(w);
    }
    w->ticking = wanted;
}

static void push_modifiers(unsigned int state) {
    uint32_t bits = (uint32_t)eModifierNone;

    if ((state & ShiftMask) != 0) {
        bits |= (uint32_t)eModifierShift;
    }

    if ((state & Mod4Mask) != 0) {    // the Super (Windows) key, as Windows' VK_LWIN
        bits |= (uint32_t)eModifierCmd;
    }

    if ((state & Mod1Mask) != 0) {
        bits |= (uint32_t)eModifierAlt;
    }

    if ((state & ControlMask) != 0) {
        bits |= (uint32_t)eModifierCtrl;
    }
    set_modifier_state(bits);
}

static int glfw_key_for_keysym(KeySym sym) {
    switch (sym) {
        case XK_Escape:    return 256;

        case XK_Return:    return 257;

        case XK_KP_Enter:  return 257;

        case XK_Tab:       return 258;

        case XK_BackSpace: return 259;

        case XK_Delete:    return 261;

        case XK_Right:     return 262;

        case XK_Left:      return 263;

        case XK_Down:      return 264;

        case XK_Up:        return 265;

        case XK_Prior:     return 266;

        case XK_Next:      return 267;

        case XK_Home:      return 268;

        case XK_End:       return 269;

        default:           return KEY_UNKNOWN;
    }
}

// The character a key typed, from its keysym: Latin-1 keysyms are their own code points, and Unicode ones
// carry theirs below 0x01000000
static unsigned int codepoint_for_keysym(KeySym sym) {
    if (((sym >= 0x20) && (sym <= 0x7E)) || ((sym >= 0xA0) && (sym <= 0xFF))) {
        return (unsigned int)sym;
    }

    if ((sym & 0xFF000000) == 0x01000000) {
        return (unsigned int)(sym & 0x00FFFFFF);
    }
    return 0u;
}

static void put_pointer(tPanelX11 * w, int x, int y) {
    XWarpPointer(gDisplay, None, w->window, 0, 0, 0, 0, x, y);
}

static void end_drag(tPanelX11 * w) {
    w->following = false;

    if (w->captured) {
        w->captured = false;
        put_pointer(w, w->anchorX, w->anchorY);
        XUndefineCursor(gDisplay, w->window);
    }
}

static void * gPointedAt;   // synthlibPanelView.m notes §17

void * synthlib_panel_view_pointed_at(void) {
    return gPointedAt;
}

static void point_at(tPanelX11 * w, double x, double y) {
    gPointedAt = w->user;
    w->panel->pointer(x, y);
}

static void press(tPanelX11 * w, int px, int py) {
    double k = logical_per_pixel(w);
    double x = px * k;
    double y = py * k;

    sync(w);

    if (w->panel->pointer != NULL) {
        point_at(w, x, y);
    }

    if (w->panel->press != NULL) {
        bool grabbed = w->panel->press(w->user, x, y);
        bool keeps   = grabbed && (w->panel->keepsPointer != NULL) && (w->panel->dragTo != NULL) && w->panel->keepsPointer(w->user);

        w->following = keeps;
        w->captured  = grabbed && !keeps;

        if (w->captured) {
            w->anchorX = px;
            w->anchorY = py;
            w->lastX   = px;
            w->lastY   = py;
            w->warped  = false;
            XDefineCursor(gDisplay, w->window, gBlankCursor);
        }
    } else if (w->panel->click != NULL) {
        (void)w->panel->click(w->user, x, y);
    }
}

static void move(tPanelX11 * w, int px, int py, bool buttonDown) {
    double k = logical_per_pixel(w);

    if (!buttonDown) {
        if (w->panel->pointer != NULL) {
            point_at(w, px * k, py * k);

            if ((w->panel->menuActive != NULL) && w->panel->menuActive()) {
                redraw(w);
            }
        }
        return;
    }

    if (w->panel->press == NULL) {
        press(w, px, py);    // a drag is a stream of clicks, as on the Mac
        redraw(w);
        return;
    }

    // a pop-up's scrollbar follows only the pointer, nothing on the panel being held. notes §11
    if (!w->following && !w->captured && (w->panel->pointer != NULL)) {
        point_at(w, px * k, py * k);

        if ((w->panel->menuActive != NULL) && w->panel->menuActive()) {
            redraw(w);
        }
        return;
    }

    if (w->following) {
        sync(w);
        w->panel->dragTo(w->user, px * k, py * k);
        redraw(w);
    } else if (w->captured && (w->panel->dragBy != NULL)) {
        // notes §5: each move from the one before, never from the anchor
        int dx = px - w->lastX;
        int dy = py - w->lastY;

        if ((dx == 0) && (dy == 0)) {
            return;    // the warp back below arrives as a move of its own
        }
        w->lastX = px;
        w->lastY = py;

        if (w->warped && ((abs(dx) > (WARP_RADIUS / 2)) || (abs(dy) > (WARP_RADIUS / 2)))) {
            gWarpIgnored = true;    // put back, it came straight back from where it really is
            w->warped    = false;
            return;
        }
        sync(w);
        w->panel->dragBy(w->user, dx * k, dy * k);

        if (!gWarpIgnored && ((abs(px - w->anchorX) > WARP_RADIUS) || (abs(py - w->anchorY) > WARP_RADIUS))) {
            put_pointer(w, w->anchorX, w->anchorY);
            w->lastX  = w->anchorX;
            w->lastY  = w->anchorY;
            w->warped = true;
        }
        redraw(w);
    }
}

static void release(tPanelX11 * w, int px, int py) {
    double k           = logical_per_pixel(w);

    if (w->panel->press == NULL) {
        return;
    }
    bool   wasCaptured = w->captured;

    end_drag(w);

    if (w->panel->release != NULL) {
        sync(w);
        w->panel->release(w->user, wasCaptured ? w->anchorX * k : px * k, wasCaptured ? w->anchorY * k : py * k);
    }
}

// notes §10: a right-click, offered to the panel's contextPress
static void context(tPanelX11 * w, int px, int py) {
    double k = logical_per_pixel(w);

    if ((w->panel->contextPress == NULL) || w->captured || w->following) {
        return;
    }
    sync(w);

    if (w->panel->contextPress(w->user, px * k, py * k)) {
        redraw(w);
        update_timer(w);
    }
}

static void key(tPanelX11 * w, XKeyEvent * event, bool isRepeat) {
    char         text[16];
    KeySym       sym       = NoSymbol;

    push_modifiers(event->state);
    XLookupString(event, text, sizeof(text), &sym, NULL);

    if (w->panel->key == NULL) {
        return;
    }
    int          glfwKey   = glfw_key_for_keysym(sym);
    unsigned int codepoint = (glfwKey == KEY_UNKNOWN) ? codepoint_for_keysym(sym) : 0u;

    if ((glfwKey == KEY_UNKNOWN) && (codepoint == 0u)) {
        return;    // Shift and the other modifiers alone, the function keys
    }
    sync(w);

    if (w->panel->key(w->user, glfwKey, codepoint, isRepeat)) {
        redraw(w);
    }
}

static void handle(tPanelX11 * w, XEvent * event) {
    switch (event->type) {
        case Expose:

            if (event->xexpose.count == 0) {
                redraw(w);
            }
            break;

        case MapNotify:
            w->shown = true;
            redraw(w);
            break;

        case UnmapNotify:
            w->shown = false;
            break;

        case ConfigureNotify:

            if ((event->xconfigure.width != w->width) || (event->xconfigure.height != w->height)) {
                w->width  = event->xconfigure.width;
                w->height = event->xconfigure.height;
                redraw(w);
            }
            break;

        case ButtonPress:
            push_modifiers(event->xbutton.state);

            if (event->xbutton.button == Button1) {
                if (w->panel->key != NULL) {
                    // the keyboard is claimed by a click, so a host keeps its keys until then
                    XSetInputFocus(gDisplay, w->window, RevertToParent, event->xbutton.time);
                }
                press(w, event->xbutton.x, event->xbutton.y);
                redraw(w);
                update_timer(w);    // a click may have paused or resumed the panel
            } else if (event->xbutton.button == Button3) {
                context(w, event->xbutton.x, event->xbutton.y);
            } else if (((event->xbutton.button == Button4) || (event->xbutton.button == Button5)) && (w->panel->scroll != NULL)) {
                double k = logical_per_pixel(w);

                sync(w);
                // notes §11: downward positive
                w->panel->scroll(w->user, event->xbutton.x * k, event->xbutton.y * k,
                                 (event->xbutton.button == Button5) ? SYNTHLIB_WHEEL_NOTCH : -SYNTHLIB_WHEEL_NOTCH);
                redraw(w);
            }
            break;

        case ButtonRelease:

            if (event->xbutton.button == Button1) {
                push_modifiers(event->xbutton.state);
                release(w, event->xbutton.x, event->xbutton.y);
                redraw(w);
            }
            break;

        case MotionNotify:
            push_modifiers(event->xmotion.state);
            move(w, event->xmotion.x, event->xmotion.y, (event->xmotion.state & Button1Mask) != 0);
            break;

        case LeaveNotify:

            if (!w->captured && !w->following && (w->panel->pointer != NULL)) {
                point_at(w, -1.0e6, -1.0e6);
                gPointedAt = NULL;
                redraw(w);
            }
            break;

        case KeyPress:
            key(w, &event->xkey, gNextIsRepeat);
            gNextIsRepeat = false;
            break;

        case KeyRelease:
            push_modifiers(event->xkey.state);

            // notes §6: a held key repeats as a release and a press at the same moment; the press is a repeat
            if (XEventsQueued(gDisplay, QueuedAfterReading) > 0) {
                XEvent following;

                XPeekEvent(gDisplay, &following);
                gNextIsRepeat = (following.type == KeyPress) && (following.xkey.keycode == event->xkey.keycode)
                                && (following.xkey.time == event->xkey.time);
            }
            break;

        case FocusOut:

            // notes §9: NotifyPointer is only the press's own XSetInputFocus() passing by
            if ((w->captured || w->following) && (event->xfocus.detail != NotifyPointer)) {
                end_drag(w);    // notes §3 of the Windows view: a release that never came
                redraw(w);
            }
            break;

        default:
            break;
    }
}

// ── The tSynthLibViewX11 calls ───────────────────────────────────────────────────────────────────

static void view_attach(void * self, unsigned long parent) {
    tPanelX11 * w = (tPanelX11 *)self;

    XReparentWindow(gDisplay, w->window, (Window)parent, 0, 0);
    XMapWindow(gDisplay, w->window);

    if (w->panel->drop != NULL) {
        synthlib_drop_x11_parented(gDisplay, w->window);
    }
    XFlush(gDisplay);
    redraw(w);
}

static void view_dispatch(void * self) {
    (void)self;    // the connection is shared: every view's events are read here, each to its own view

    while (XPending(gDisplay) > 0) {
        XEvent      event;
        tPanelX11 * w;

        XNextEvent(gDisplay, &event);

        Window      dropped = synthlib_drop_x11_window(&event);

        w = view_for((dropped != None) ? dropped : event.xany.window);

        if (dropped != None) {
            if ((w != NULL) && (w->panel->drop != NULL)) {
                synthlib_drop_x11_event(gDisplay, dropped, &event, &(tSynthLibDrop){w, drop_over, drop_files});
            }
            continue;
        }

        if (w != NULL) {
            handle(w, &event);
        }
    }

    for (tPanelX11 * w = gViews; w != NULL; w = w->next) {
        if (w->dirty) {
            draw_now(w);
        }
    }
}

static void view_tick(void * self) {
    tPanelX11 * w = (tPanelX11 *)self;

    if (w->ticking) {
        redraw(w);
    }
    view_dispatch(self);    // whatever has come in, then every view owed a frame, this one with them
}

static void view_resize(void * self, int pixelWidth, int pixelHeight) {
    tPanelX11 * w = (tPanelX11 *)self;

    if ((pixelWidth < 1) || (pixelHeight < 1)) {
        return;
    }
    w->width  = pixelWidth;
    w->height = pixelHeight;
    XResizeWindow(gDisplay, w->window, (unsigned int)pixelWidth, (unsigned int)pixelHeight);
    XFlush(gDisplay);
    redraw(w);
}

static void destroy_window(tPanelX11 * w) {
    XDestroyWindow(gDisplay, w->window);
}

static void view_destroy(void * self) {
    tPanelX11 * w = (tPanelX11 *)self;

    for (tPanelX11 ** link = &gViews; *link != NULL; link = &(*link)->next) {
        if (*link == w) {
            *link = w->next;
            break;
        }
    }

    end_drag(w);    // a host closing the editor mid-drag must not leave it without a pointer

    if (w->panel->drop != NULL) {
        synthlib_drop_x11_gone(gDisplay, w->window);
    }
    gfx_detach_window((void *)(uintptr_t)w->window);

    if (glXGetCurrentContext() == w->context) {
        glXMakeCurrent(gDisplay, None, NULL);
    }
    glXDestroyContext(gDisplay, w->context);    // its textures live on in the root context it shares with
    x_quietly(destroy_window, w);
    free(w);
}

// notes §7: drawing waits for no vertical blank, so one editor's frame cannot hold up the host's interface
static void no_vsync(tPanelX11 * w) {
    typedef void (*tSwapIntervalExt)(Display *, GLXDrawable, int);
    typedef int (*tSwapIntervalMesa)(unsigned int);
    tSwapIntervalExt  ext  = (tSwapIntervalExt)glXGetProcAddress((const GLubyte *)"glXSwapIntervalEXT");
    tSwapIntervalMesa mesa = (tSwapIntervalMesa)glXGetProcAddress((const GLubyte *)"glXSwapIntervalMESA");
    const char *      list = glXQueryExtensionsString(gDisplay, gVisual.screen);

    if ((ext != NULL) && (list != NULL) && (strstr(list, "GLX_EXT_swap_control") != NULL)) {
        ext(gDisplay, w->window, 0);
    } else if ((mesa != NULL) && (list != NULL) && (strstr(list, "GLX_MESA_swap_control") != NULL)) {
        mesa(0u);
    }
}

// A tSynthLibViewX11 * as a void *, for createView() to return. The VST3 wrapper puts it in the host's window
// with attach() and ends it with destroy() (notes §1).
void * synthlib_panel_view_create(const tSynthLibPanel * panel, void * user, double width, double height) {
    if ((panel == NULL) || !ensure_display()) {
        return NULL;
    }
    tPanelX11 *          w          = (tPanelX11 *)calloc(1, sizeof(tPanelX11));

    if (w == NULL) {
        return NULL;
    }
    XSetWindowAttributes attributes = {0};

    attributes.colormap          = gColormap;
    attributes.border_pixel      = 0;
    attributes.background_pixmap = None;
    attributes.event_mask        = ExposureMask | StructureNotifyMask | ButtonPressMask | ButtonReleaseMask |
                                   PointerMotionMask | LeaveWindowMask | KeyPressMask | KeyReleaseMask | FocusChangeMask;
    w->panel                     = panel;
    w->user                      = user;
    w->width                     = (width >= 1.0) ? (int)width : 1;
    w->height                    = (height >= 1.0) ? (int)height : 1;
    w->window                    = XCreateWindow(gDisplay, RootWindow(gDisplay, gVisual.screen), 0, 0, (unsigned int)w->width,
                                                 (unsigned int)w->height, 0, gVisual.depth, InputOutput, gVisual.visual,
                                                 CWColormap | CWBorderPixel | CWBackPixmap | CWEventMask, &attributes);
    w->context                   = (w->window != 0) ? glXCreateNewContext(gDisplay, gConfig, GLX_RGBA_TYPE, gRootContext, True) : NULL;

    if (w->context == NULL) {
        if (w->window != 0) {
            XDestroyWindow(gDisplay, w->window);
        }
        free(w);
        return NULL;
    }

    if (panel->drop != NULL) {
        synthlib_drop_x11_aware(gDisplay, w->window);
    }
    make_current(w);
    no_vsync(w);
    gfx_backend_choose(eRenderBackendOpenGL);
    gfx_init();    // blending: GL state is per context, and every editor has its own

    GLint sampleBuffers = 0;
    GLint samples       = 0;

    glGetIntegerv(GL_SAMPLE_BUFFERS, &sampleBuffers);
    glGetIntegerv(GL_SAMPLES, &samples);
    synthlib_log_line("panel view: %d x %d, %s | %s | %s, sample buffers %d, samples %d\n", w->width, w->height,
                      (const char *)glGetString(GL_VENDOR), (const char *)glGetString(GL_RENDERER),
                      (const char *)glGetString(GL_VERSION), sampleBuffers, samples);
    gfx_attach_window((void *)(uintptr_t)w->window);

    if (panel->init != NULL) {
        panel->init();
    }
    w->view.window   = (unsigned long)w->window;
    w->view.fd       = ConnectionNumber(gDisplay);
    w->view.self     = w;
    w->view.attach   = view_attach;
    w->view.dispatch = view_dispatch;
    w->view.tick     = view_tick;
    w->view.resize   = view_resize;
    w->view.destroy  = view_destroy;
    w->next          = gViews;
    gViews           = w;
    update_timer(w);
    return &w->view;
}

#endif // __linux__
