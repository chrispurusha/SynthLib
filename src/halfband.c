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

#include <math.h>
#include <string.h>

#include "halfband.h"

#define KAISER_BETA    (10.06)   // notes §1: 100 dB

static float gTap[HALFBAND_TAPS];
static int   gReady;

static double bessel_i0(double x) {
    double sum = 1.0, term = 1.0;

    for (int k = 1; k < 40; k++) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum  += term;
    }

    return sum;
}

static void design(void) {   // notes §1: a windowed sinc at a quarter of the rate
    int    mid = HALFBAND_TAPS / 2;
    double sum = 0.0;

    for (int i = 0; i < HALFBAND_TAPS; i++) {
        int    n = i - mid;
        double r = (double)n / mid;
        double w = bessel_i0(KAISER_BETA * sqrt(fmax(0.0, 1.0 - r * r))) / bessel_i0(KAISER_BETA);
        double s = (n == 0) ? 0.5 : ((n % 2 == 0) ? 0.0 : sin(M_PI * n / 2.0) / (M_PI * n));

        gTap[i] = (float)(s * w);
        sum    += s * w;
    }

    for (int i = 0; i < HALFBAND_TAPS; i++) {
        gTap[i] = (float)(gTap[i] / sum);
    }

    gReady = 1;
}

void hb_reset(tHalfband * h) {
    if (!gReady) {
        design();
    }
    memset(h, 0, sizeof(*h));
}

static void push(tHalfband * h, float x) {
    h->hist[h->at]                 = x;
    h->hist[h->at + HALFBAND_TAPS] = x;
    h->at                          = (h->at + 1) % HALFBAND_TAPS;
}

static float filter(const tHalfband * h) {   // the window, oldest first: every other tap is zero but the middle
    const float * x   = &h->hist[h->at];
    float         out = gTap[HALFBAND_TAPS / 2] * x[HALFBAND_TAPS / 2];

    for (int i = 0; i < HALFBAND_TAPS; i += 2) {
        out += gTap[i] * x[i];
    }

    return out;
}

float hb_decimate(tHalfband * h, float a, float b) {
    push(h, a);
    push(h, b);
    return filter(h);
}
