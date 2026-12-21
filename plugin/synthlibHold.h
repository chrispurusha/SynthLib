/*
 * SynthLib - a button inside a press handler that acts on the release over it.
 *
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If not, see
 * <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/synthlibHold.h.md - "// notes §k" refers there.

#ifndef SYNTHLIB_HOLD_H
#define SYNTHLIB_HOLD_H

#include <stdbool.h>

#include "geometry.h"
#include "buttonPress.h"

// notes Docs/code-notes/synthlibHold.h.md §1: a button in a press handler acts on the release over it, as SynthLib's do.
// In the handler: `if (slhold_act(&h, rect, at)) { act; } return true;`. On the release: slhold_release(), and
// if it answers true, run the handler again at *replay with h.acting set, then clear it.
typedef struct {
    tRectangle at;
    tCoord     pressedAt;
    bool       acting;
} tSlHold;

static inline bool slhold_act(tSlHold * h, tRectangle r, tCoord pressedAt) {
    if (h->acting) {
        return true;
    }
    h->at        = r;
    h->pressedAt = pressedAt;
    synthlib_button_press(h);
    return false;
}

static inline bool slhold_inside(tRectangle r, tCoord at) {
    return (at.x >= r.coord.x) && (at.x <= r.coord.x + r.size.w) && (at.y >= r.coord.y) && (at.y <= r.coord.y + r.size.h);
}

// true: the held button was released over itself; run the handler at *replay with h->acting set
static inline bool slhold_release(tSlHold * h, const void * held, tCoord at, tCoord * replay) {
    if ((held != h) || !slhold_inside(h->at, at)) {
        return false;
    }
    *replay = h->pressedAt;   // where it was pressed: a half of it may mean down, the other up
    return true;
}

#endif // SYNTHLIB_HOLD_H
