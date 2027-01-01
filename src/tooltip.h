/*
 * SynthLib - tooltips: what the thing under the pointer does, once it has rested there.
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

#ifndef __SYNTHLIB_TOOLTIP_H__
#define __SYNTHLIB_TOOLTIP_H__

#include <stdbool.h>

#include "synthlibTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

// Notes: Docs/code-notes/tooltip.md. A text is the thing's name, a line break, and what it does; or only what it does.

void tooltip_begin(bool here, tCoord at, double seconds);     // each frame, before anything is drawn; here: the pointer is in this window
void tooltip_at(tRectangle area, const char * text);          // of something just drawn, in the pointer's units; the last one over the pointer wins
bool tooltip_wanted(tRectangle area);                         // true if tooltip_at() would take it: for a text that has to be made
void tooltip_cover(void);                                     // what is drawn from here on covers what was
void tooltip_draw(double width, double height, double textH); // last of all but the menus; textH 0: 12
double tooltip_due(void);                                     // seconds until one shows, -1 for none: when a window that sleeps must draw again
void tooltip_pressed(bool down);
void tooltip_turn(bool on);
bool tooltip_on(void);
bool tooltip_key(unsigned int typed);                         // notes §5: a character nothing else wanted; true if it turned them on or off: save it
const char * tooltip_menu_label(void);                        // "* Tooltips (?)"

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_TOOLTIP_H__
