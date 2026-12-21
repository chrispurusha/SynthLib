/*
 * SynthLib - a scale shown as a keyboard octave, its keys lit or not, for a sequencer or randomizer panel.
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
// Notes: Docs/code-notes/synthlibScaleKeys.c.md.

#ifndef SYNTHLIB_SCALE_KEYS_H
#define SYNTHLIB_SCALE_KEYS_H

#include <stdint.h>
#include "utilsGraphics.h"

// at: the top left of a SCALE NOTES section's heading. lit: twelve values from C, on at 0.5 and above.
void slsk_draw(tCoord at, const double * lit);
int slsk_hit(tCoord at, tCoord press);   // the pitch class pressed, or -1

#endif // SYNTHLIB_SCALE_KEYS_H
