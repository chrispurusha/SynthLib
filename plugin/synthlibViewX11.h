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
// Notes: Docs/code-notes/synthlibViewX11.h.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_VIEW_X11_H__
#define __SYNTHLIB_VIEW_X11_H__

#if defined (__linux__)

// notes §1: what createView() returns on Linux, where the Mac returns an NSView and Windows an HWND. Any editor
// fills one in - synthlibPanelViewX11.c's panel, or a product's own canvas - and the VST3 wrapper needs nothing else.

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned long window;   // the editor's X11 Window
    int           fd;       // the connection its events arrive on, for the host's run loop to watch

    void * self;            // given back to every call below

    // Into the host's window, at (0, 0), and shown. `parent` is the X11 Window the host passed to attached().
    void (*attach)(void * self, unsigned long parent);

    // Something can be read on fd: read every event waiting and act on it. Two views on one connection may
    // both be called for the same events; the second then finds none.
    void (*dispatch)(void * self);

    // The 30 Hz timer, as the Mac and Windows views have their own.
    void (*tick)(void * self);

    // The window's new size, in pixels.
    void (*resize)(void * self, int pixelWidth, int pixelHeight);

    // Unmap, destroy and free everything, this struct included.
    void (*destroy)(void * self);
} tSynthLibViewX11;

#ifdef __cplusplus
}
#endif

#endif // __linux__

#endif // __SYNTHLIB_VIEW_X11_H__
