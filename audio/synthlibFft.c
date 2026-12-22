/*
 * SynthLib - a real Fourier transform in plain C.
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
// Notes: Docs/code-notes/synthlibFft.c.md - "// notes §k" refers there.

#include "synthlibFft.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

#define ORDERS    (24)

typedef struct {
    float * turns;          // each stage's: w, w^2 and w^3 for each p, cosines then sines. notes §1
    float * cosine, * sine; // of the real half
} tTable;

struct tSynthLibFft {
    int     least, most;
    tTable  table[ORDERS];
    float * work[4];
};

static bool make_table(tTable * t, int order) {
    int half = 1 << (order - 1), at = 0;

    t->turns  = malloc(sizeof(float) * (size_t)half * 2 + 64);
    t->cosine = malloc(sizeof(float) * (size_t)half);
    t->sine   = malloc(sizeof(float) * (size_t)half);

    if ((t->turns == NULL) || (t->cosine == NULL) || (t->sine == NULL)) {
        return false;
    }

    for (int n = half; n >= 4; n /= 4) {
        int m = n / 4;

        for (int p = 0; p < m; p++) {
            for (int k = 0; k < 3; k++) {
                double a = -2.0 * M_PI * (k + 1) * p / n;

                t->turns[at + k * m + p]       = (float)cos(a);
                t->turns[at + (k + 3) * m + p] = (float)sin(a);
            }
        }

        at += 6 * m;
    }

    for (int k = 0; k < half; k++) {
        double a = -M_PI * k / half;

        t->cosine[k] = (float)cos(a);
        t->sine[k]   = (float)sin(a);
    }

    return true;
}

tSynthLibFft * synthlib_fft_create(int least, int most) {
    tSynthLibFft * f  = calloc(1, sizeof(*f));
    bool           ok = (f != NULL) && (least >= 3) && (most < ORDERS) && (least <= most);

    if (ok) {
        f->least = least;
        f->most  = most;
    }

    for (int o = least; ok && (o <= most); o++) {
        ok = make_table(&f->table[o], o);
    }

    for (int i = 0; ok && (i < 4); i++) {
        f->work[i] = malloc(sizeof(float) << (most - 1));
        ok         = f->work[i] != NULL;
    }

    if (!ok) {
        synthlib_fft_destroy(f);
        return NULL;
    }
    return f;
}

void synthlib_fft_destroy(tSynthLibFft * f) {
    if (f == NULL) {
        return;
    }

    for (int o = 0; o < ORDERS; o++) {
        free(f->table[o].turns);
        free(f->table[o].cosine);
        free(f->table[o].sine);
    }

    for (int i = 0; i < 4; i++) {
        free(f->work[i]);
    }

    free(f);
}

// ---- the complex transform: notes §1 ------------------------------------------------------------------------------

// Four points to four, at p: a, b, c and d a quarter apart in, side by side out
#define QUARTERS(i, o, c1, c2, c3, s1, s2, s3)                                                   \
   float ar        = xr[i] + xr[(i) + 2 * m * s], ai = xi[i] + xi[(i) + 2 * m * s];              \
   float br = xr[i] - xr[(i) + 2 * m * s], bi = xi[i] - xi[(i) + 2 * m * s];                     \
   float cr = xr[(i) + m * s] + xr[(i) + 3 * m * s], ci = xi[(i) + m * s] + xi[(i) + 3 * m * s]; \
   float dr = xr[(i) + m * s] - xr[(i) + 3 * m * s], di = xi[(i) + m * s] - xi[(i) + 3 * m * s]; \
   float er = br + di, ei = bi - dr, fr = ar - cr, fi = ai - ci, gr = br - di, gi = bi + dr;     \
   yr[o]           = ar + cr;                                                                    \
   yi[o]           = ai + ci;                                                                    \
   yr[(o) + s]     = er * (c1) - ei * (s1);                                                      \
   yi[(o) + s]     = er * (s1) + ei * (c1);                                                      \
   yr[(o) + 2 * s] = fr * (c2) - fi * (s2);                                                      \
   yi[(o) + 2 * s] = fr * (s2) + fi * (c2);                                                      \
   yr[(o) + 3 * s] = gr * (c3) - gi * (s3);                                                      \
   yi[(o) + 3 * s] = gr * (s3) + gi * (c3);

static void first_stage(const float *restrict xr, const float *restrict xi, float *restrict yr, float *restrict yi, const float *restrict w, int m) {
    const int s = 1;

    for (int p = 0; p < m; p++) {
        QUARTERS(p, 4 * p, w[p], w[m + p], w[2 * m + p], w[3 * m + p], w[4 * m + p], w[5 * m + p])
    }
}

static void stage(const float *restrict xr, const float *restrict xi, float *restrict yr, float *restrict yi, const float *restrict w, int m, int s) {
    for (int p = 0; p < m; p++) {
        float c1 = w[p], c2 = w[m + p], c3 = w[2 * m + p], s1 = w[3 * m + p], s2 = w[4 * m + p], s3 = w[5 * m + p];

        for (int q = 0; q < s; q++) {
            QUARTERS(q + s * p, q + 4 * s * p, c1, c2, c3, s1, s2, s3)
        }
    }
}

static void last_pair(const float *restrict xr, const float *restrict xi, float *restrict yr, float *restrict yi, int s) {
    for (int q = 0; q < s; q++) {
        yr[q]     = xr[q] + xr[q + s];
        yi[q]     = xi[q] + xi[q + s];
        yr[q + s] = xr[q] - xr[q + s];
        yi[q + s] = xi[q] - xi[q + s];
    }
}

// work[0] and [1] in; which pair it ends in comes back
static int transform(tSynthLibFft * f, int order) {
    const float * w = f->table[order].turns;
    int           at = 0, s = 1, n;

    for (n = 1 << (order - 1); n >= 4; n /= 4) {
        if (s == 1) {
            first_stage(f->work[at], f->work[at + 1], f->work[2 - at], f->work[3 - at], w, n / 4);
        } else {
            stage(f->work[at], f->work[at + 1], f->work[2 - at], f->work[3 - at], w, n / 4, s);
        }
        w += 6 * (n / 4);
        s *= 4;
        at = 2 - at;
    }

    if (n == 2) {
        last_pair(f->work[at], f->work[at + 1], f->work[2 - at], f->work[3 - at], s);
        at = 2 - at;
    }
    return at;
}

// ---- the real one, as a complex one of half the length: notes §2 --------------------------------------------------

void synthlib_fft_forward(tSynthLibFft * f, int order, const float * in, float * re, float * im) {
    int           half = 1 << (order - 1);
    const float * c = f->table[order].cosine, * s = f->table[order].sine;

    for (int k = 0; k < half; k++) {
        f->work[0][k] = in[2 * k];
        f->work[1][k] = in[2 * k + 1];
    }

    int           at   = transform(f, order);
    const float * zr = f->work[at], * zi = f->work[at + 1];

    re[0] = zr[0] + zi[0];
    im[0] = zr[0] - zi[0];

    for (int k = 1; k < half; k++) {
        float ar = 0.5f * (zr[k] + zr[half - k]), ai = 0.5f * (zi[k] - zi[half - k]);
        float br = 0.5f * (zi[k] + zi[half - k]), bi = 0.5f * (zr[half - k] - zr[k]);

        re[k] = ar + br * c[k] - bi * s[k];
        im[k] = ai + br * s[k] + bi * c[k];
    }
}

void synthlib_fft_inverse(tSynthLibFft * f, int order, const float * re, const float * im, float * out) {
    int           half = 1 << (order - 1);
    const float * c = f->table[order].cosine, * s = f->table[order].sine;

    f->work[1][0] = re[0] + im[0];   // real and imaginary exchanged, in and out, turn the transform round
    f->work[0][0] = re[0] - im[0];

    for (int k = 1; k < half; k++) {
        float ar = re[k] + re[half - k], ai = im[k] - im[half - k];
        float br = re[k] - re[half - k], bi = im[k] + im[half - k];
        float dr = br * c[k] + bi * s[k], di = bi * c[k] - br * s[k];

        f->work[1][k] = ar - di;
        f->work[0][k] = ai + dr;
    }

    int           at   = transform(f, order);
    const float * zr = f->work[at + 1], * zi = f->work[at];

    for (int k = 0; k < half; k++) {
        out[2 * k]     = zr[k];
        out[2 * k + 1] = zi[k];
    }
}
