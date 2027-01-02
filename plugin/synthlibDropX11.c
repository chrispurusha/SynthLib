/*
 * SynthLib - files dropped onto a panel on Linux, by the XDND protocol.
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
// Notes: Docs/code-notes/synthlibDrop.md - "// notes §k" refers there.

#if defined (__linux__) && !defined (SYNTHLIB_NO_EDITOR)

#include <X11/Xatom.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "synthlibDrop.h"
#include "synthlibPanelView.h"   // SYNTHLIB_DROP_MAX

#define XDND_VERSION    (5)
#define MAX_TYPES       (64)
#define LIST_LONGS      (65536)

static struct {
    Display * display;
    Atom      aware, proxy, enter, position, status, leave, drop, finished, selection, action, types, uris;
} gAtom;

// The drag in hand
static struct {
    Window source;
    Window window;    // ours
    Window top;       // what the source calls the target: ours, or the host's window it reached us through
    long   version;
    bool   files;
    bool   taken;
    int    x, y;      // in ours
} gDrag;

static void atoms(Display * display) {
    if (gAtom.display == display) {
        return;
    }
    gAtom.display   = display;
    gAtom.aware     = XInternAtom(display, "XdndAware", False);
    gAtom.proxy     = XInternAtom(display, "XdndProxy", False);
    gAtom.enter     = XInternAtom(display, "XdndEnter", False);
    gAtom.position  = XInternAtom(display, "XdndPosition", False);
    gAtom.status    = XInternAtom(display, "XdndStatus", False);
    gAtom.leave     = XInternAtom(display, "XdndLeave", False);
    gAtom.drop      = XInternAtom(display, "XdndDrop", False);
    gAtom.finished  = XInternAtom(display, "XdndFinished", False);
    gAtom.selection = XInternAtom(display, "XdndSelection", False);
    gAtom.action    = XInternAtom(display, "XdndActionCopy", False);
    gAtom.types     = XInternAtom(display, "XdndTypeList", False);
    gAtom.uris      = XInternAtom(display, "text/uri-list", False);
}

static int ignore_error(Display * display, XErrorEvent * error) {
    (void)display;
    (void)error;
    return 0;
}

// The first value of a property of 32-bit items, 0 when it is not there
static unsigned long first_of(Display * display, Window window, Atom property, Atom type) {
    Atom            actual = None;
    int             format = 0;
    unsigned long   count = 0, left = 0, value = 0;
    unsigned char * data   = NULL;

    if (  (XGetWindowProperty(display, window, property, 0, 1, False, type, &actual, &format, &count, &left, &data) == Success)
       && (format == 32) && (count > 0)) {
        value = *(unsigned long *)(void *)data;
    }

    if (data != NULL) {
        XFree(data);
    }
    return value;
}

static Window top_level(Display * display, Window window) {
    for ( ; ;) {
        Window       root = None, parent = None, * children = NULL;
        unsigned int count = 0;

        if (XQueryTree(display, window, &root, &parent, &children, &count) == 0) {
            return None;
        }

        if (children != NULL) {
            XFree(children);
        }

        if ((parent == None) || (parent == root)) {
            return window;
        }
        window = parent;
    }
}

void synthlib_drop_x11_aware(Display * display, Window window) {
    Atom version = XDND_VERSION;

    atoms(display);
    XChangeProperty(display, window, gAtom.aware, XA_ATOM, 32, PropModeReplace, (unsigned char *)&version, 1);
}

// notes §3: a source looks no further than the window at the top, so where the host's takes no drops ours stands in
void synthlib_drop_x11_parented(Display * display, Window window) {
    int    (*previous)(Display *, XErrorEvent *) = XSetErrorHandler(ignore_error);
    Atom   version = XDND_VERSION;
    Window top     = top_level(display, window);

    atoms(display);

    if ((top != None) && (top != window) && (first_of(display, top, gAtom.aware, XA_ATOM) == 0) && (first_of(display, top, gAtom.proxy, XA_WINDOW) == 0)) {
        XChangeProperty(display, window, gAtom.proxy, XA_WINDOW, 32, PropModeReplace, (unsigned char *)&window, 1);
        XChangeProperty(display, top, gAtom.proxy, XA_WINDOW, 32, PropModeReplace, (unsigned char *)&window, 1);
        XChangeProperty(display, top, gAtom.aware, XA_ATOM, 32, PropModeReplace, (unsigned char *)&version, 1);
    }
    XSync(display, False);
    XSetErrorHandler(previous);
}

void synthlib_drop_x11_gone(Display * display, Window window) {
    int    (*previous)(Display *, XErrorEvent *) = XSetErrorHandler(ignore_error);
    Window top = top_level(display, window);

    atoms(display);

    if ((top != None) && (top != window) && (first_of(display, top, gAtom.proxy, XA_WINDOW) == window)) {
        XDeleteProperty(display, top, gAtom.proxy);
        XDeleteProperty(display, top, gAtom.aware);
    }

    if (gDrag.window == window) {
        memset(&gDrag, 0, sizeof(gDrag));
    }
    XSync(display, False);
    XSetErrorHandler(previous);
}

static void tell_source(Display * display, Atom what, long flags, long action) {
    XEvent reply = {0};

    reply.xclient.type         = ClientMessage;
    reply.xclient.display      = display;
    reply.xclient.window       = gDrag.source;
    reply.xclient.message_type = what;
    reply.xclient.format       = 32;
    reply.xclient.data.l[0]    = (long)gDrag.top;
    reply.xclient.data.l[1]    = flags;

    if (what == gAtom.status) {
        reply.xclient.data.l[4] = action;
    } else {
        reply.xclient.data.l[2] = action;
    }
    XSendEvent(display, gDrag.source, False, NoEventMask, &reply);
    XFlush(display);
}

static bool offers_files(Display * display, const XClientMessageEvent * e) {
    if ((e->data.l[1] & 1) == 0) {
        return ((Atom)e->data.l[2] == gAtom.uris) || ((Atom)e->data.l[3] == gAtom.uris) || ((Atom)e->data.l[4] == gAtom.uris);
    }
    Atom            actual = None;   // more than three: they are on the source's window
    int             format = 0;
    unsigned long   count = 0, left = 0;
    unsigned char * data   = NULL;
    bool            found  = false;

    if (  (XGetWindowProperty(display, gDrag.source, gAtom.types, 0, MAX_TYPES, False, XA_ATOM, &actual, &format, &count, &left, &data) == Success)
       && (format == 32)) {
        for (unsigned long i = 0; i < count; i++) {
            found = found || (((Atom *)(void *)data)[i] == gAtom.uris);
        }
    }

    if (data != NULL) {
        XFree(data);
    }
    return found;
}

static int hex(char c) {
    return ((c >= '0') && (c <= '9')) ? c - '0' : ((((c | 0x20) >= 'a') && ((c | 0x20) <= 'f')) ? (c | 0x20) - 'a' + 10 : -1);
}

// notes §4: a line of a uri-list to a path, in place; NULL for what is not a file here
static char * path_of(char * uri) {
    char * from = uri, * to;

    if (strncasecmp(uri, "file:", 5) == 0) {
        from += 5;

        if (strncmp(from, "//", 2) == 0) {   // file://host/path
            from = strchr(from + 2, '/');
        }
    }

    if ((from == NULL) || (*from != '/')) {
        return NULL;
    }
    to  = uri;

    while (*from != '\0') {
        if ((from[0] == '%') && (hex(from[1]) >= 0) && (hex(from[2]) >= 0)) {
            *to++ = (char)((hex(from[1]) * 16) + hex(from[2]));
            from += 3;
        } else {
            *to++ = *from++;
        }
    }
    *to = '\0';
    return uri;
}

static bool take(Display * display, const XSelectionEvent * e, const tSynthLibDrop * target) {
    const char *    paths[SYNTHLIB_DROP_MAX] = {NULL};
    int             count = 0, format = 0;
    Atom            actual                   = None;
    unsigned long   items = 0, left = 0;
    unsigned char * data                     = NULL;
    char *          next                     = NULL;
    bool            taken                    = false;

    if (  (e->property == None)
       || (XGetWindowProperty(display, gDrag.window, e->property, 0, LIST_LONGS, True, AnyPropertyType, &actual, &format, &items, &left, &data) != Success)) {
        return false;
    }

    if (format == 8) {   // XGetWindowProperty() ends it with a zero of its own
        for (char * line = strtok_r((char *)data, "\r\n", &next); (line != NULL) && (count < SYNTHLIB_DROP_MAX); line = strtok_r(NULL, "\r\n", &next)) {
            const char * path = (line[0] == '#') ? NULL : path_of(line);

            if (path != NULL) {
                paths[count++] = path;
            }
        }

        taken = (count > 0) && target->drop(target->self, gDrag.x, gDrag.y, paths, count);
    }

    if (data != NULL) {
        XFree(data);
    }
    return taken;
}

static void finish(Display * display, const tSynthLibDrop * target, bool taken) {
    (void)target->over(target->self, 0, 0, false);
    tell_source(display, gAtom.finished, taken ? 1 : 0, taken ? (long)gAtom.action : None);
    memset(&gDrag, 0, sizeof(gDrag));
}

Window synthlib_drop_x11_window(const XEvent * event) {
    if (gAtom.display == NULL) {
        return None;
    }

    if (event->type == SelectionNotify) {
        return (event->xselection.selection == gAtom.selection) ? event->xselection.requestor : None;
    }

    if (event->type != ClientMessage) {
        return None;
    }
    Atom   type  = event->xclient.message_type;

    if ((type != gAtom.enter) && (type != gAtom.position) && (type != gAtom.leave) && (type != gAtom.drop)) {
        return None;
    }
    // notes §3: it may be addressed to the host's window, whose proxy is ours
    Window proxy = (Window)first_of(gAtom.display, event->xclient.window, gAtom.proxy, XA_WINDOW);

    return (proxy != None) ? proxy : event->xclient.window;
}

void synthlib_drop_x11_event(Display * display, Window window, const XEvent * event, const tSynthLibDrop * target) {
    int (*previous)(Display *, XErrorEvent *) = XSetErrorHandler(ignore_error);   // a source that has gone

    if (event->type == SelectionNotify) {
        if (gDrag.window == window) {
            finish(display, target, take(display, &event->xselection, target));
        }
    } else {
        const XClientMessageEvent * e = &event->xclient;

        if (e->message_type == gAtom.enter) {
            memset(&gDrag, 0, sizeof(gDrag));
            gDrag.source  = (Window)e->data.l[0];
            gDrag.window  = window;
            gDrag.top     = e->window;
            gDrag.version = (e->data.l[1] >> 24) & 0xFF;
            gDrag.files   = offers_files(display, e);
        } else if ((gDrag.window != window) || (gDrag.source != (Window)e->data.l[0])) {
            // nothing: a message of a drag that has ended
        } else if (e->message_type == gAtom.position) {
            Window child = None;

            (void)XTranslateCoordinates(display, DefaultRootWindow(display), window, (int)((e->data.l[2] >> 16) & 0xFFFF), (int)(e->data.l[2] & 0xFFFF),
                                        &gDrag.x, &gDrag.y, &child);
            gDrag.taken = gDrag.files && target->over(target->self, gDrag.x, gDrag.y, true);
            tell_source(display, gAtom.status, gDrag.taken ? 1 : 0, gDrag.taken ? (long)gAtom.action : None);
        } else if (e->message_type == gAtom.leave) {
            (void)target->over(target->self, 0, 0, false);
            memset(&gDrag, 0, sizeof(gDrag));
        } else if (!gDrag.taken) {
            finish(display, target, false);
        } else {
            XConvertSelection(display, gAtom.selection, gAtom.uris, gAtom.selection, window, (gDrag.version >= 1) ? (Time)e->data.l[2] : CurrentTime);
        }
    }
    XSync(display, False);
    XSetErrorHandler(previous);
}

#endif // __linux__
