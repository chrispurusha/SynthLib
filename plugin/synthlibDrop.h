/*
 * SynthLib - files dropped onto a panel, on Windows and Linux.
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

#ifndef SYNTHLIB_DROP_H
#define SYNTHLIB_DROP_H

#include <stdbool.h>

// Both calls in the view's own pixels: over as the files move (inside false as they leave), drop with their paths
typedef struct {
    void * self;
    bool (*over)(void * self, int x, int y, bool inside);
    bool (*drop)(void * self, int x, int y, const char *const * paths, int count);
} tSynthLibDrop;

#if defined (_WIN32)
void synthlib_drop_register(void * hwnd, const tSynthLibDrop * target);   // notes §1; once, as the window is made
void synthlib_drop_revoke(void * hwnd);
#elif defined (__linux__)
#include <X11/Xlib.h>

// notes §2. One drag at a time, whichever view it is over
void synthlib_drop_x11_aware(Display * display, Window window);                                                       // as the window is made
void synthlib_drop_x11_parented(Display * display, Window window);                                                    // once it is in the host's: notes §3
void synthlib_drop_x11_gone(Display * display, Window window);                                                        // before it is destroyed
Window synthlib_drop_x11_window(const XEvent * event);                                                                // which of our windows a message is for; None when it is no drag's
void synthlib_drop_x11_event(Display * display, Window window, const XEvent * event, const tSynthLibDrop * target);   // one of those
#endif

#endif // SYNTHLIB_DROP_H
