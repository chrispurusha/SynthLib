/*
 * SynthLib - small filters and helpers shared by the effect modules (fx*.c).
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

// Notes: Docs/code-notes/fxModules.md, section "Shared parts".

#ifndef FX_FILTERS_H
#define FX_FILTERS_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#ifndef FX_PI
#define FX_PI    (3.14159265358979323846)
#endif

static inline double fx_db_to_gain(double db) {
    return pow(10.0, db / 20.0);
}

static inline double fx_clamp(double v, double lo, double hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

// One pole, trapezoidal: low-pass and high-pass outputs of the same state.
typedef struct {
    float g;   // G / (1 + G)
    float s;
} tFxOnePole;

static inline void fx_one_pole_set(tFxOnePole * f, double hz, double rate) {
    double w = tan(FX_PI * fx_clamp(hz, 1.0, 0.49 * rate) / rate);

    f->g = (float)(w / (1.0 + w));
}

static inline float fx_one_pole_lp(tFxOnePole * f, float x) {
    float v = (x - f->s) * f->g;
    float y = v + f->s;

    f->s = y + v;
    return y;
}

static inline float fx_one_pole_hp(tFxOnePole * f, float x) {
    return x - fx_one_pole_lp(f, x);
}

// Biquad, transposed direct form II.
typedef struct {
    float b0, b1, b2, a1, a2;
    float z1, z2;
} tFxBiquad;

static inline float fx_biquad(tFxBiquad * f, float x) {
    float y = (f->b0 * x) + f->z1;

    f->z1 = (f->b1 * x) - (f->a1 * y) + f->z2;
    f->z2 = (f->b2 * x) - (f->a2 * y);
    return y;
}

static inline void fx_biquad_norm(tFxBiquad * f, double b0, double b1, double b2, double a0, double a1, double a2) {
    f->b0 = (float)(b0 / a0);
    f->b1 = (float)(b1 / a0);
    f->b2 = (float)(b2 / a0);
    f->a1 = (float)(a1 / a0);
    f->a2 = (float)(a2 / a0);
}

static inline void fx_biquad_lowpass(tFxBiquad * f, double hz, double q, double rate) {
    double w = 2.0 * FX_PI * fx_clamp(hz, 10.0, 0.49 * rate) / rate;
    double c = cos(w), al = sin(w) / (2.0 * q);

    fx_biquad_norm(f, (1.0 - c) / 2.0, 1.0 - c, (1.0 - c) / 2.0, 1.0 + al, -2.0 * c, 1.0 - al);
}

// A two-pole low-pass with no zeros, its poles placed where an analogue one's land (notes §S1).
static inline void fx_biquad_two_pole(tFxBiquad * f, double hz, double q, double rate) {
    double w0 = 2.0 * FX_PI * fx_clamp(hz, 10.0, 0.45 * rate);
    double s = w0 / (2.0 * q), wd = sqrt(fmax(0.0, (w0 * w0) - (s * s)));
    double r  = exp(-s / rate);
    double a1 = -2.0 * r * cos(wd / rate), a2 = r * r;

    fx_biquad_norm(f, 1.0 + a1 + a2, 0.0, 0.0, 1.0, a1, a2);
}

static inline void fx_biquad_highpass(tFxBiquad * f, double hz, double q, double rate) {
    double w = 2.0 * FX_PI * fx_clamp(hz, 10.0, 0.49 * rate) / rate;
    double c = cos(w), al = sin(w) / (2.0 * q);

    fx_biquad_norm(f, (1.0 + c) / 2.0, -(1.0 + c), (1.0 + c) / 2.0, 1.0 + al, -2.0 * c, 1.0 - al);
}

static inline void fx_biquad_peak(tFxBiquad * f, double hz, double q, double db, double rate) {
    double w = 2.0 * FX_PI * fx_clamp(hz, 10.0, 0.49 * rate) / rate;
    double c = cos(w), al = sin(w) / (2.0 * q), a = pow(10.0, db / 40.0);

    fx_biquad_norm(f, 1.0 + al * a, -2.0 * c, 1.0 - al * a, 1.0 + al / a, -2.0 * c, 1.0 - al / a);
}

// First-order shelves with a fixed pole, the gain moving the zero (notes §S2).
static inline void fx_biquad_low_shelf(tFxBiquad * f, double poleHz, double gain, double rate) {   // gain at DC, 1 above
    double w = tan(FX_PI * fx_clamp(poleHz, 10.0, 0.45 * rate) / rate), kz = w * gain;

    fx_biquad_norm(f, 1.0 + kz, kz - 1.0, 0.0, 1.0 + w, w - 1.0, 0.0);
}

static inline void fx_biquad_high_shelf(tFxBiquad * f, double poleHz, double gain, double rate) {   // 1 at DC, gain above
    double w = tan(FX_PI * fx_clamp(poleHz, 10.0, 0.45 * rate) / rate);

    fx_biquad_norm(f, gain + w, w - gain, 0.0, 1.0 + w, w - 1.0, 0.0);
}

static inline void fx_biquad_clear(tFxBiquad * f) {
    f->z1 = 0.0f;
    f->z2 = 0.0f;
}

// A parameter's glide: one pole on a control value, per sample.
static inline float fx_glide(float * state, float target, float coef) {
    *state += (target - *state) * coef;
    return *state;
}

static inline float fx_glide_coef(double ms, double rate) {
    return (float)(1.0 - exp(-1.0 / (fx_clamp(ms, 0.01, 10000.0) * 0.001 * rate)));
}

// A gain on its way to another, evenly in decibels over a set time: two that move together never swell (notes §S3).
#define FX_RAMP_FLOOR    (1e-4f)

typedef struct {
    float now, target, step;
    int   left;
} tFxRamp;

static inline void fx_ramp_at(tFxRamp * r, float gain) {   // there at once
    r->now  = r->target = gain;
    r->left = 0;
}

static inline void fx_ramp_to(tFxRamp * r, float gain, int samples) {
    if (gain == r->target) {
        return;
    }
    r->target = gain;
    r->left   = (samples > 1) ? samples : 1;
    r->now    = (r->now > FX_RAMP_FLOOR) ? r->now : FX_RAMP_FLOOR;
    r->step   = expf(logf(((gain > FX_RAMP_FLOOR) ? gain : FX_RAMP_FLOOR) / r->now) / (float)r->left);
}

static inline float fx_ramp(tFxRamp * r) {
    if (r->left > 0) {
        r->now = (--r->left == 0) ? r->target : r->now * r->step;
    }
    return r->now;
}

// Triangle from a phase in [0, 1): 0 at 0, +1 at 0.25, -1 at 0.75, as a sine runs.
static inline float fx_triangle(double phase) {
    double p = phase - floor(phase);

    return (float)((p < 0.25) ? (4.0 * p) : ((p < 0.75) ? (2.0 - 4.0 * p) : (4.0 * p - 4.0)));
}

// Read a circular buffer `delay` samples back from `write` (power-of-two size), cubic Hermite.
static inline float fx_read_cubic(const float * buf, uint32_t mask, uint32_t write, double delay) {
    double   dInt = floor(delay);
    float    t    = (float)(delay - dInt);
    uint32_t i    = (write - (uint32_t)dInt) & mask;
    float    x0 = buf[(i + 1) & mask], x1 = buf[i], x2 = buf[(i - 1) & mask], x3 = buf[(i - 2) & mask];
    float    c1   = 0.5f * (x2 - x0);
    float    c2   = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    float    c3   = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);

    return ((c3 * t + c2) * t + c1) * t + x1;
}

static inline float fx_read_linear(const float * buf, uint32_t mask, uint32_t write, double delay) {
    double   dInt = floor(delay);
    float    t    = (float)(delay - dInt);
    uint32_t i    = (write - (uint32_t)dInt) & mask;

    return buf[i] + t * (buf[(i - 1) & mask] - buf[i]);
}

static inline uint32_t fx_pow2_at_least(double n) {
    uint32_t s = 1;

    while ((double)s < n) {
        s <<= 1;
    }
    return s;
}

// A small, fast, repeatable noise source.
static inline float fx_noise(uint32_t * seed) {
    *seed = (*seed * 1664525u) + 1013904223u;
    return (float)((int32_t)*seed) * (1.0f / 2147483648.0f);
}

#endif // FX_FILTERS_H
