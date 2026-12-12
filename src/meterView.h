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
// Notes: Docs/code-notes/meterView.c.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_METER_VIEW_H__
#define __SYNTHLIB_METER_VIEW_H__

#include <stdbool.h>
#include "synthlibTypes.h"
#include "synthlibTap.h"

#ifdef __cplusplus
extern "C" {
#endif

// notes §1: a peak meter's reading as the panel shows it - rising at once, falling at a steady rate, a held peak
typedef struct {
    double level;    // dBFS shown
    double hold;     // dBFS of the held peak
    double holdAt;   // when it was set, seconds
    double at;       // the last update, seconds
} tSynthLibMeter;

// notes §4: a tap with the two meters that read it - what a panel needs to own for one output
typedef struct {
    tSynthLibTap   tap;
    tSynthLibMeter left, right;
} tSynthLibLevels;

void synthlib_meter_update(tSynthLibMeter * meter, float peak, double now);
void synthlib_meter_draw(tRectangle rectangle, const tSynthLibMeter * meter);           // notes §2: upright, LED segments
void synthlib_scope_draw(tRectangle rectangle, const tSynthLibTap * tap, tRgb colour);  // notes §3: one cycle, steady
void synthlib_levels_draw(tRectangle rectangle, tSynthLibLevels * levels, tRgb colour); // notes §4: the scope, then left and right meters
bool synthlib_levels_moving(const tSynthLibLevels * levels);                            // notes §5: worth another frame

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_METER_VIEW_H__
