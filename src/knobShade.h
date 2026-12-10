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
// Notes: Docs/code-notes/knobShade.c.md - "// notes §k" refers there.

#ifndef __KNOB_SHADE_H__
#define __KNOB_SHADE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#include "synthlibTypes.h"

// Geometry of the shaded knob, as fractions of the dial's radius (notes §2)
#define KNOB_SHADE_CAP_RADIUS     (0.645)
#define KNOB_SHADE_SKIRT_INNER    (0.725)
#define KNOB_SHADE_SKIRT_OUTER    (0.90)
#define KNOB_SHADE_MIN_PIXELS     (14)     // below this a dial is drawn Classic

// One knob at one pixel size: three cells of one atlas texture, texture coordinates 0-1 (notes §1)
typedef struct {
    uint32_t   texture;
    tRectangle body;     // shadow, skirt and cap rim - drawn white
    tRectangle cap;      // cap shading, grey - drawn in the dial's colour
    tRectangle shine;    // highlights - drawn white, over the tinted cap
} tKnobCells;

bool knob_shade_cells(int diameterPixels, tKnobCells * cells);

#ifdef __cplusplus
}
#endif

#endif // __KNOB_SHADE_H__
