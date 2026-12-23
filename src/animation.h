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
// Notes: Docs/code-notes/animation.md - "// notes §k" refers there.

#ifndef __ANIMATION_H__
#define __ANIMATION_H__

#include <stdbool.h>

#include "synthlibTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    eEaseLinear = 0,
    eEaseInOut,        // starts and stops gently: something travelling
    eEaseOut,          // starts at full speed: something answering a click
} tEase;

// Something that takes a while. All zeros is a finished one
typedef struct {
    double start;
    double seconds;
    tEase  ease;
    bool   running;
} tAnimation;

double animation_now(void);                                                   // seconds, from no particular moment
void animation_start(tAnimation * a, double seconds, tEase ease);             // no seconds at all finishes it at once
void animation_finish(tAnimation * a);

// notes §1: how far along, 0 to 1 and eased. Asks for another frame while it is running, so call it while drawing
double animation_progress(tAnimation * a);
bool animation_running(tAnimation * a);

double animation_mix(double from, double to, double progress);
tCoord animation_mix_coord(tCoord from, tCoord to, double progress);
tRgba animation_mix_colour(tRgba from, tRgba to, double progress);

// notes §2: the place part of the way along a line of points, at an even speed whatever their spacing
tCoord animation_along(const tCoord * points, int count, double progress);

#ifdef __cplusplus
}
#endif

#endif // __ANIMATION_H__
