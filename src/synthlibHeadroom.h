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
// Notes: Docs/code-notes/synthlibHeadroom.h.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_HEADROOM_H__
#define __SYNTHLIB_HEADROOM_H__

#include <math.h>

// notes §1: a plug-in's output level under its instrument's, a dial of eight steps
#define SYNTHLIB_HEADROOM_STEPS      (8)
#ifndef SYNTHLIB_HEADROOM_DEFAULT   // an MPC build: the top, 0 dB
#define SYNTHLIB_HEADROOM_DEFAULT    (5)   // -6 dB
#endif

static inline int synthlib_headroom_db(long step) {   // notes §2: clockwise raises the level, 0 dB at the top
    static const int kDb[SYNTHLIB_HEADROOM_STEPS] = {30, 24, 18, 12, 9, 6, 3, 0};

    return kDb[(step < 0) ? 0 : ((step >= SYNTHLIB_HEADROOM_STEPS) ? SYNTHLIB_HEADROOM_STEPS - 1 : step)];
}

static inline float synthlib_headroom_gain(long step) {
    return (float)pow(10.0, -synthlib_headroom_db(step) / 20.0);
}

// a step from the parameter's normalised value
static inline long synthlib_headroom_step(double normalized) {
    return lround(normalized * (SYNTHLIB_HEADROOM_STEPS - 1));
}

#endif
