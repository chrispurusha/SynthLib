/*
 * SynthLib - a half-band low-pass that halves a signal's rate: for voices run at twice the host's.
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
// Notes: Docs/code-notes/halfband.c.md - "// notes §k" refers there.

#ifndef SYNTHLIB_HALFBAND_H
#define SYNTHLIB_HALFBAND_H

#define HALFBAND_TAPS       (139)                      // notes §1: 4k + 3
#define HALFBAND_LATENCY    ((HALFBAND_TAPS - 1) / 4)  // output samples, rounded down from 34.5

typedef struct {
    float hist[2 * HALFBAND_TAPS];   // the input, twice over, so a window never wraps
    int   at;
} tHalfband;

void hb_reset(tHalfband * h);
float hb_decimate(tHalfband * h, float a, float b);   // two input samples in, one out

#endif // SYNTHLIB_HALFBAND_H
