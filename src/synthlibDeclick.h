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
// Notes: Docs/code-notes/synthlibDeclick.h.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_DECLICK_H__
#define __SYNTHLIB_DECLICK_H__

#include <math.h>
#include <stdbool.h>

#define SYNTHLIB_DECLICK_SECONDS    (0.001)

// notes §1: a jump in a signal (a phase reset) taken out and let back in over about a millisecond
typedef struct {
    double offset;
    double decay;
    double last;
    bool   pending;
} tSynthLibDeclick;

static inline void synthlib_declick_init(tSynthLibDeclick * d, double sampleRate, double seconds) {
    d->offset  = 0.0;
    d->last    = 0.0;
    d->pending = false;
    d->decay   = ((sampleRate > 0.0) && (seconds > 0.0)) ? exp(-1.0 / (seconds * sampleRate)) : 0.0;
}

// at the jump: the next sample run is held to the last one put out
static inline void synthlib_declick_mark(tSynthLibDeclick * d) {
    d->pending = true;
}

// every sample, after the jump too: the signal with what is left of the jump
static inline double synthlib_declick_run(tSynthLibDeclick * d, double x) {
    if (d->pending) {
        d->offset  = d->last - x;
        d->pending = false;
    } else {
        d->offset *= d->decay;
    }
    d->last = x + d->offset;

    return d->last;
}

#endif
