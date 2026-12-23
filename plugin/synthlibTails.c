/*
 * SynthLib - the old sound left to ring out under the new one when a preset changes.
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
// Notes: Docs/code-notes/synthlibTails.md - "// notes §k" refers there.

#include <math.h>
#include <stddef.h>
#include <time.h>

#include "synthlibTails.h"

#define FADE_SECONDS         (0.005)
#define WAIT_MILLISECONDS    (100)
#define FLOOR                (1e-5f)   // -100 dB

void synthlib_tails_init(tSynthLibTails * t) {
    atomic_init(&t->wanted, false);
    t->on       = false;
    t->stopping = false;
    t->gain     = 1.0f;
    t->quiet    = 0u;
}

void synthlib_tails_begin(tSynthLibTails * t) {
    const struct timespec tick = {0, 1000000};

    atomic_store(&t->wanted, true);

    for (int ms = 0; (ms < WAIT_MILLISECONDS) && atomic_load(&t->wanted); ms++) {
        nanosleep(&tick, NULL);
    }

    atomic_store(&t->wanted, false);   // the host is not playing: nothing to keep
}

bool synthlib_tails_wanted(tSynthLibTails * t) {
    return atomic_load(&t->wanted);
}

bool synthlib_tails_ready(tSynthLibTails * t) {
    t->stopping = t->on;
    return !t->on;
}

void synthlib_tails_start(tSynthLibTails * t) {
    t->on       = true;
    t->stopping = false;
    t->gain     = 1.0f;
    t->quiet    = 0u;
    atomic_store(&t->wanted, false);
}

void synthlib_tails_none(tSynthLibTails * t) {
    atomic_store(&t->wanted, false);
}

bool synthlib_tails_add(tSynthLibTails * t, float *const * out, const float *const * tail, uint32_t channels, uint32_t frames,
                        double rate, double silence) {
    float step = (float)(1.0 / (rate * FADE_SECONDS));

    for (uint32_t i = 0; i < frames; i++) {
        float peak = 0.0f;

        if (t->stopping) {
            t->gain = (t->gain > step) ? t->gain - step : 0.0f;
        }

        for (uint32_t c = 0; c < channels; c++) {
            if ((out[c] != NULL) && (tail[c] != NULL)) {
                out[c][i] += tail[c][i] * t->gain;
                peak       = fmaxf(peak, fabsf(tail[c][i]));
            }
        }

        t->quiet = (peak < FLOOR) ? t->quiet + 1u : 0u;
    }

    t->on = (t->gain > 0.0f) && ((double)t->quiet < silence * rate);
    return t->on;
}
