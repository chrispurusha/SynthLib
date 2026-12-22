/*
 * SynthLib - reading a sound between its samples.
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
// Notes: Docs/code-notes/synthlibBetween.c.md

#include "synthlibBetween.h"

#include <math.h>
#include <pthread.h>
#include <stdlib.h>

#define PHASES    (512)

static float          gKernel[(PHASES + 1) * SYNTHLIB_BETWEEN_TAPS];
static pthread_once_t gMade = PTHREAD_ONCE_INIT;

static double bessel(double x) {
    double sum = 1.0, term = 1.0;

    for (int k = 1; k < 24; k++) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum  += term;
    }

    return sum;
}

static void make_kernel(float * k, double cut) {   // a windowed sinc for each part of a frame
    for (int p = 0; p <= PHASES; p++) {
        double sum = 0.0, v[SYNTHLIB_BETWEEN_TAPS];

        for (int i = 0; i < SYNTHLIB_BETWEEN_TAPS; i++) {
            double x = i - (SYNTHLIB_BETWEEN_TAPS / 2 - 1) - (double)p / PHASES, w = x / (SYNTHLIB_BETWEEN_TAPS / 2);

            v[i] = (fabs(w) < 1.0) ? bessel(9.0 * sqrt(1.0 - w * w)) * ((fabs(x) < 1e-9) ? cut : sin(M_PI * cut * x) / (M_PI * x)) : 0.0;
            sum += v[i];
        }

        for (int i = 0; i < SYNTHLIB_BETWEEN_TAPS; i++) {
            k[p * SYNTHLIB_BETWEEN_TAPS + i] = (float)(v[i] / sum);
        }
    }
}

static void make_shared(void) {
    make_kernel(gKernel, 0.96);
}

void synthlib_between_prepare(void) {
    pthread_once(&gMade, make_shared);
}

float * synthlib_between_kernel(float * old, double band) {
    float * k = (old != NULL) ? old : malloc(sizeof(gKernel));

    make_kernel(k, band);
    return k;
}

void synthlib_between_read(const float * kernel, const float * left, const float * right, int64_t frames, double pos, float * l, float * r) {
    double        base = floor(pos), part = (pos - base) * PHASES;
    int64_t       at   = (int64_t)base;

    *l = *r = 0.0f;

    if ((part < 1e-6) && (kernel == NULL)) {
        if ((at >= 0) && (at < frames)) {
            *l = left[at];
            *r = right[at];
        }
        return;
    }
    const float * k    = ((kernel != NULL) ? kernel : gKernel) + (int)part * SYNTHLIB_BETWEEN_TAPS;
    float         f    = (float)(part - floor(part));
    int64_t       from = at - (SYNTHLIB_BETWEEN_TAPS / 2 - 1);
    int           i0   = (from < 0) ? (int)fmin(SYNTHLIB_BETWEEN_TAPS, (double)-from) : 0;
    int           i1   = (from + SYNTHLIB_BETWEEN_TAPS > frames) ? (int)fmax(0.0, (double)(frames - from)) : SYNTHLIB_BETWEEN_TAPS;

    for (int i = i0; i < i1; i++) {
        float g = k[i] + f * (k[i + SYNTHLIB_BETWEEN_TAPS] - k[i]);

        *l += g * left[from + i];
        *r += g * right[from + i];
    }
}

void synthlib_between_ring(const float * kernel, const float * left, const float * right, int64_t mask, double pos, float * l, float * r) {
    double        base = floor(pos), part = (pos - base) * PHASES;
    int64_t       at = (int64_t)base;

    if ((part < 1e-6) && (kernel == NULL)) {
        *l = left[at & mask];
        *r = right[at & mask];
        return;
    }
    const float * k  = ((kernel != NULL) ? kernel : gKernel) + (int)part * SYNTHLIB_BETWEEN_TAPS;
    float         f  = (float)(part - floor(part));

    *l = *r = 0.0f;

    for (int i = 0; i < SYNTHLIB_BETWEEN_TAPS; i++) {
        float   g = k[i] + f * (k[i + SYNTHLIB_BETWEEN_TAPS] - k[i]);
        int64_t n = (at - (SYNTHLIB_BETWEEN_TAPS / 2 - 1) + i) & mask;

        *l += g * left[n];
        *r += g * right[n];
    }
}
