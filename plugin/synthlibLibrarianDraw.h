/*
 * SynthLib - shared code for Chris Purusha's applications and plug-ins.
 *
 * Copyright (C) 2026 Chris Turner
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
// Notes: Docs/code-notes/synthlibLibrarian.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_LIBRARIAN_DRAW_H__
#define __SYNTHLIB_LIBRARIAN_DRAW_H__

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// The librarian's window, as a tSynthLibPanel calls it
void librarian_draw_init(void);
void librarian_draw_frame(void * user, int pixelWidth, int pixelHeight);
bool librarian_draw_press(void * user, double x, double y);
bool librarian_draw_keeps_pointer(void * user);
void librarian_draw_drag_to(void * user, double x, double y);
void librarian_draw_release(void * user, double x, double y);
void librarian_draw_pointer(double x, double y);
void librarian_draw_scroll(void * user, double x, double y, double dy);
bool librarian_draw_key(void * user, int glfwKey, unsigned int codepoint, bool isRepeat);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_LIBRARIAN_DRAW_H__
