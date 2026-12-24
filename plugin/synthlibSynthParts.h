/*
 * SynthLib - small parts a synthesizer plug-in needs.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If
 * not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/synthlibSynthParts.h.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_SYNTH_PARTS_H__
#define __SYNTHLIB_SYNTH_PARTS_H__

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#define SYNTHLIB_SMOOTH_S          (2048.0 / 46875.0)   // notes §3
#define SYNTHLIB_VELOCITY_FLOOR    (0.0157)             // notes §5
#define SYNTHLIB_VELOCITY_RANGE    (0.98)

// notes §1
static inline double synthlib_now_seconds(void) {
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (t.tv_nsec * 1e-9);
}

// notes §2: the frames of silence so far, after a block. r may be NULL
static inline uint32_t synthlib_count_quiet(uint32_t quiet, float quietBelow, const float * l, const float * r, uint32_t frames) {
    float peak = 0.0f;

    for (uint32_t i = 0; i < frames; i++) {
        peak = fmaxf(peak, fmaxf(fabsf(l[i]), (r != NULL) ? fabsf(r[i]) : 0.0f));
    }

    return (peak < quietBelow) ? (quiet + frames) : 0u;
}

// notes §3: a control gliding to its new value
typedef struct {
    bool   started;
    double current, target, step;
    double left;          // samples to go
} tSynthLibSmooth;

static inline void synthlib_smooth_toward(tSynthLibSmooth * s, double target, double rate) {
    if (!s->started) {
        s->started = true;
        s->current = s->target = target;
        s->left    = 0.0;
    } else if (target != s->target) {
        s->target = target;
        s->left   = SYNTHLIB_SMOOTH_S * rate;
        s->step   = (target - s->current) / s->left;
    }
}

static inline double synthlib_smooth_advance(tSynthLibSmooth * s, uint32_t frames) {
    if (s->left > (double)frames) {
        s->current += s->step * frames;
        s->left    -= frames;
    } else {
        s->current = s->target;
        s->left    = 0.0;
    }
    return s->current;
}

// notes §4: -1 to 1. The seed must not be 0
static inline double synthlib_next_random(uint32_t * seed) {
    uint32_t x = *seed;

    x    ^= x << 13;
    x    ^= x >> 17;
    x    ^= x << 5;
    *seed = x;
    return ((double)x / 2147483648.0) - 1.0;
}

// notes §5: a level from a velocity (0-1) and its amount (0-127, 64 none)
static inline double synthlib_velocity_level(double velocity, double amount) {
    double curve = SYNTHLIB_VELOCITY_FLOOR + (SYNTHLIB_VELOCITY_RANGE * velocity * velocity * velocity);

    if (amount >= 64.0) {
        double a = (amount - 64.0) / 63.0;

        return 1.0 - a + (a * curve);
    }
    return 1.0 - (((64.0 - amount) / 64.0) * curve);
}

// notes §6: a value in its unit. Always true, so a parameter's text function can end with one
static inline bool synthlib_db_text(double gain, char * out, size_t len) {
    if (gain <= 0.0) {
        snprintf(out, len, "-inf dB");
    } else {
        double db = 20.0 * log10(gain);

        snprintf(out, len, "%.1f dB", (fabs(db) < 0.05) ? 0.0 : db);
    }
    return true;
}

static inline bool synthlib_ms_text(double ms, char * out, size_t len) {
    if (ms < 10.0) {
        snprintf(out, len, "%.1f ms", ms);
    } else if (ms < 999.5) {
        snprintf(out, len, "%.0f ms", ms);
    } else {
        snprintf(out, len, (ms < 9995.0) ? "%.2f s" : "%.1f s", ms / 1000.0);
    }
    return true;
}

static inline bool synthlib_hz_text(double hz, char * out, size_t len) {
    if (hz < 0.01) {
        snprintf(out, len, "%.4f Hz", hz);
    } else if (hz < 1.0) {
        snprintf(out, len, "%.3f Hz", hz);
    } else if (hz < 100.0) {
        snprintf(out, len, "%.2f Hz", hz);
    } else if (hz < 999.5) {
        snprintf(out, len, "%.0f Hz", hz);
    } else {
        snprintf(out, len, "%.2f kHz", hz / 1000.0);
    }
    return true;
}

static inline bool synthlib_signed_text(double value, int places, const char * unit, char * out, size_t len) {
    bool none = fabs(value) < (0.5 * pow(10.0, -places));

    snprintf(out, len, none ? "%.*f %s" : "%+.*f %s", places, none ? 0.0 : value, unit);
    return true;
}

#endif // __SYNTHLIB_SYNTH_PARTS_H__
