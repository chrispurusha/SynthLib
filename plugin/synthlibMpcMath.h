/*
 * SynthLib - small maths functions in place, for the 32-bit MPC and Force.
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

// The small maths functions as code in place, for the 32-bit MPC and Force. Their processor (ARMv7) has no instructions for a minimum,
// a maximum or rounding, so each became a call, and exp() a slow one. Included before everything by the build; C only.
#ifndef SYNTHLIB_MPC_MATH_H
#define SYNTHLIB_MPC_MATH_H
#if defined(__arm__) && !defined(__cplusplus)
#include <math.h>
#include <stdint.h>
#include <string.h>
#define MM static inline __attribute__((always_inline, unused))
MM double mm_min(double a, double b) { return (a < b) ? a : b; }
MM double mm_max(double a, double b) { return (a > b) ? a : b; }
MM float mm_minf(float a, float b) { return (a < b) ? a : b; }
MM float mm_maxf(float a, float b) { return (a > b) ? a : b; }
MM double mm_floor(double x) {
    if (!(__builtin_fabs(x) < 2147483000.0)) return __builtin_floor(x);
    double t = (double)(int32_t)x; return (t > x) ? t - 1.0 : t;
}
MM double mm_ceil(double x) { return -mm_floor(-x); }
MM float mm_floorf(float x) {
    if (!(__builtin_fabsf(x) < 2147483000.0f)) return __builtin_floorf(x);
    float t = (float)(int32_t)x; return (t > x) ? t - 1.0f : t;
}
MM float mm_ceilf(float x) { return -mm_floorf(-x); }
MM double mm_scale(double y, int32_t k) { uint64_t b = (uint64_t)(uint32_t)(k + 1023) << 52; double s; memcpy(&s, &b, 8); return y * s; }
static __attribute__((noinline, unused)) double mm_exp(double x) {   // within 1e-15 or so
    if (!((x > -700.0) && (x < 700.0))) return __builtin_exp(x);
    double  q = x * 1.4426950408889634; int32_t k = (int32_t)(q + ((q < 0.0) ? -0.5 : 0.5));
    double  r = (x - ((double)k * 6.93147180369123816490e-01)) - ((double)k * 1.90821492927058770002e-10), y = 1.0 / 6227020800.0;
    static const double c[] = {1.0 / 479001600.0, 1.0 / 39916800.0, 1.0 / 3628800.0, 1.0 / 362880.0, 1.0 / 40320.0, 1.0 / 5040.0, 1.0 / 720.0, 1.0 / 120.0, 1.0 / 24.0, 1.0 / 6.0, 0.5, 1.0, 1.0};
    for (int i = 0; i < 13; i++) y = (y * r) + c[i];
    return mm_scale(y, k);
}
#define fmin   mm_min
#define fmax   mm_max
#define fminf  mm_minf
#define fmaxf  mm_maxf
#define floor  mm_floor
#define ceil   mm_ceil
#define floorf mm_floorf
#define ceilf  mm_ceilf
#define exp    mm_exp
#endif
#endif
