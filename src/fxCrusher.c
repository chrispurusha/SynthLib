/*
 * SynthLib - a crusher: the signal held at a lower rate and rounded to coarse steps.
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

// Notes: Docs/code-notes/fxModules.md, section "fxCrusher".

#include "fxCrusher.h"
#include <string.h>

// Voicing, by ear and measurement (notes §C1).
#define CRUSH_LOG_HZ_0       (8.8387)
#define CRUSH_LOG_HZ_1       (-7.490e-3)
#define CRUSH_LOG_HZ_2       (-5.741e-6)
#define CRUSH_STEPS          (128.0)   // steps per unit of full scale
#ifndef CRUSH_SMOOTH_HZ
#define CRUSH_SMOOTH_HZ      (14000.0) // notes §C1: the held steps are rounded off
#endif
#define CRUSH_FADE_AMOUNT    (32.0)    // notes §C1: below this the crushed signal is faded in

double fx_crusher_hold_hz(int amount) {
    double v = fx_clamp(amount, 0, 255);

    return exp(CRUSH_LOG_HZ_0 + (CRUSH_LOG_HZ_1 * v) + (CRUSH_LOG_HZ_2 * v * v));
}

static void update(tFxCrusher * c) {
    c->holdStep = fx_crusher_hold_hz(c->amount) / c->rate;
    c->mix      = (float)fx_clamp(c->amount / CRUSH_FADE_AMOUNT, 0.0, 1.0);
    fx_one_pole_set(&c->smooth[0], fmin(CRUSH_SMOOTH_HZ, 0.45 * c->rate), c->rate);
    fx_one_pole_set(&c->smooth[1], fmin(CRUSH_SMOOTH_HZ, 0.45 * c->rate), c->rate);
}

void fx_crusher_init(tFxCrusher * c, double rate) {
    memset(c, 0, sizeof(*c));
    c->rate = rate;
    c->step = 1.0 / CRUSH_STEPS;
    update(c);
}

void fx_crusher_set_rate(tFxCrusher * c, double rate) {
    c->rate = rate;
    update(c);
}

void fx_crusher_reset(tFxCrusher * c) {
    c->phase       = 1.0; // take the first sample at once
    c->held        = 0.0f;
    c->smooth[0].s = 0.0f;
    c->smooth[1].s = 0.0f;
}

void fx_crusher_set(tFxCrusher * c, int amount) {
    c->amount = (int)fx_clamp(amount, 0, 255);
    update(c);
}

void fx_crusher_set_full_scale(tFxCrusher * c, double fullScale) {
    c->step = fullScale / CRUSH_STEPS;
}

void fx_crusher_process(tFxCrusher * c, float * io, int frames) {
    if (c->amount == 0) {
        return;
    }
    const float step = (float)c->step, inv = 1.0f / step, mix = c->mix;

    for (int i = 0; i < frames; i++) {
        float x = io[i];

        c->phase += c->holdStep;

        if (c->phase >= 1.0) {   // notes §C1: the hold clock, then the steps
            c->phase -= floor(c->phase);
            c->held   = step * roundf(x * inv);
        }
        float h = fx_one_pole_lp(&c->smooth[1], fx_one_pole_lp(&c->smooth[0], c->held));

        io[i]     = x + (mix * (h - x));
    }
}
