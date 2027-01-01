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
// Notes: Docs/code-notes/meterView.c.md - "// notes §k" refers there.

#include <math.h>
#include <time.h>

#include "meterView.h"
#include "tooltip.h"
#include "utilsGraphics.h"

#define FLOOR_DB           (-48.0)
#define FALL_DB_S          (24.0)
#define HOLD_S             (1.2)
#define AMBER_DB           (-12.0)
#define RED_DB             (-3.0)
#define SEGMENT            (2.5)  // points per LED, gap included
#define SCOPE_SAMPLES      (4096)
#define CORR_WINDOW        (1024)
#define LAG_SPREAD         (0.08) // notes §3: how far from a multiple of the note's period the cycle is looked for
#define CORR_GOOD          (0.8)
#define QUIET              (1e-4f)
#define SCOPE_FALL_DB      (2.0)  // notes §3: per second, how fast the oscilloscope's scale follows a quieter sound
#define FREE_WINDOW        (512)  // notes §3: the search with no note to go by
#define FREE_MIN_LAG       (16)
#define FREE_MAX_LAG       (3000)
#define FREE_STEP          (2)
#define NO_CYCLE_LENGTH    (1024.0) // notes §3: what is shown when no cycle repeats - a free-running window
#define LEVELS_METER_W     (6.0)
#define LEVELS_GAP         (2.0)

void synthlib_meter_update(tSynthLibMeter * m, float peak, double now) {
    double db = (peak > 0.0f) ? fmax(FLOOR_DB, 20.0 * log10(peak)) : FLOOR_DB;
    double dt = (m->at > 0.0) ? fmax(0.0, now - m->at) : 0.0;

    if (m->at <= 0.0) {   // notes §1: a zeroed meter reads 0 dB - full scale; its first reading starts from silence
        m->level = m->hold = FLOOR_DB;
    }
    m->at    = now;
    m->level = fmax(db, fmax(FLOOR_DB, m->level - (FALL_DB_S * dt)));

    if ((db >= m->hold) || ((now - m->holdAt) > HOLD_S)) {
        m->hold   = (db > m->hold) ? db : fmax(FLOOR_DB, m->level);
        m->holdAt = now;
    }
}

static void sunk_frame(tRectangle r) {   // as the envelope drawing's
    set_rgb_colour((tRgb){0.13, 0.13, 0.14});
    render_rectangle(mainArea, r);
    set_rgba_colour((tRgba){0.0, 0.0, 0.0, 0.45});
    render_rectangle(mainArea, (tRectangle){r.coord, {r.size.w, 1.0}});
    render_rectangle(mainArea, (tRectangle){r.coord, {1.0, r.size.h}});
    set_rgba_colour((tRgba){1.0, 1.0, 1.0, 0.12});
    render_rectangle(mainArea, (tRectangle){{r.coord.x, r.coord.y + r.size.h - 1.0}, {r.size.w, 1.0}});
    render_rectangle(mainArea, (tRectangle){{r.coord.x + r.size.w - 1.0, r.coord.y}, {1.0, r.size.h}});
}

static tRgb segment_colour(double db) {
    return (db >= RED_DB) ? (tRgb){
        0.95, 0.20, 0.15
    }
                                                     : ((db >= AMBER_DB) ? (tRgb){0.95, 0.70, 0.15}
                                                                                                    : (tRgb){0.25, 0.85, 0.30});
}

// notes §2
void synthlib_meter_draw(tRectangle r, const tSynthLibMeter * m) {
    tooltip_at(r, "How loud it is now, in dB below full level. The line stays a moment at the loudest peak.");
    tRectangle inner = {{r.coord.x + 1.5, r.coord.y + 1.5}, {r.size.w - 3.0, r.size.h - 3.0}};
    int        count = (int)floor(inner.size.h / SEGMENT);

    sunk_frame(r);

    for (int i = 0; i < count; i++) {   // from the bottom
        double     top  = FLOOR_DB * (1.0 - ((double)(i + 1) / count));
        double     from = FLOOR_DB * (1.0 - ((double)i / count));
        bool       lit  = m->level > from;
        bool       held = (m->hold > from) && (m->hold <= top + 0.001) && (m->hold > FLOOR_DB);
        tRgb       c    = segment_colour(top);
        tRectangle led  = {{inner.coord.x, inner.coord.y + inner.size.h - ((i + 1) * SEGMENT) + 0.5}, {inner.size.w, SEGMENT - 0.8}};

        if (lit || held) {
            set_rgb_colour(c);
            render_rectangle(mainArea, led);
            set_rgba_colour((tRgba){1.0, 1.0, 1.0, 0.35});   // lit from the upper left, as the knobs are
            render_rectangle(mainArea, (tRectangle){led.coord, {led.size.w * 0.5, led.size.h * 0.45}});
        } else {
            set_rgb_colour((tRgb){c.red * 0.22, c.green * 0.22, c.blue * 0.22});
            render_rectangle(mainArea, led);
        }
    }
}

static double correlation_over(const float * x, uint32_t n, uint32_t lag, uint32_t width) {
    uint32_t window = (n - lag < width) ? (n - lag) : width;
    double   xy = 0.0, xx = 0.0, yy = 0.0;

    for (uint32_t i = n - window; i < n; i++) {
        double a = x[i], b = x[i - lag];

        xy += a * b;
        xx += a * a;
        yy += b * b;
    }

    return ((xx > 0.0) && (yy > 0.0)) ? (xy / sqrt(xx * yy)) : 0.0;
}

static double correlation(const float * x, uint32_t n, uint32_t lag) {
    return correlation_over(x, n, lag, CORR_WINDOW);
}

// notes §3: no note to go by - the first lag past the first dip that repeats well, coarse then exact
static double cycle_free(const float * x, uint32_t n) {
    uint32_t top    = ((n - FREE_WINDOW) < FREE_MAX_LAG) ? (n - FREE_WINDOW) : FREE_MAX_LAG;
    bool     dipped = false;
    double   prev   = 1.0;
    uint32_t at     = 0;

    for (uint32_t lag = FREE_MIN_LAG; lag <= top; lag += FREE_STEP) {
        double c = correlation_over(x, n, lag, FREE_WINDOW);

        if (dipped && (prev >= CORR_GOOD) && (c < prev)) {   // just past the peak
            at = lag - FREE_STEP;
            break;
        }
        dipped = dipped || (c < 0.0);
        prev   = c;
    }

    if (at == 0) {
        return 0.0;
    }
    double   peak   = -2.0;
    uint32_t lag    = at;

    for (uint32_t l = at - FREE_STEP; l <= at + FREE_STEP; l++) {
        double c = correlation(x, n, l);

        if (c > peak) {
            peak = c;
            lag  = l;
        }
    }

    return lag;
}

// notes §3: the cycle's length - a multiple of the note's period, the first that repeats well
static double cycle_length(const float * x, uint32_t n, double period) {
    double best = 0.0, bestCorr = -2.0;

    for (int k = 1; (k <= 4) && ((k * period * (1.0 + LAG_SPREAD)) < (n - CORR_WINDOW)); k++) {
        uint32_t lo = (uint32_t)floor(k * period * (1.0 - LAG_SPREAD)), hi = (uint32_t)ceil(k * period * (1.0 + LAG_SPREAD));
        double   kBest = 0.0, kCorr = -2.0;

        for (uint32_t lag = (lo > 1) ? lo : 2; lag <= hi; lag++) {
            double c = correlation(x, n, lag);

            if (c > kCorr) {
                kCorr = c;
                kBest = lag;
            }
        }

        if (kCorr >= CORR_GOOD) {
            return kBest;
        }

        if (kCorr > bestCorr) {
            bestCorr = kCorr;
            best     = kBest;
        }
    }

    return best;
}

// notes §3: the level the trace is scaled to - up at once to a louder cycle, down slowly, never below this one
static float scope_level(tSynthLibTap * tap, float peak) {
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    double          seconds = (double)now.tv_sec + ((double)now.tv_nsec * 1e-9);
    double          fallen  = tap->scopeLevel * pow(10.0, (-SCOPE_FALL_DB / 20.0) * fmax(0.0, seconds - tap->scopeLevelAt));

    tap->scopeLevel   = (float)fmax(fallen, (double)peak);
    tap->scopeLevelAt = seconds;
    return tap->scopeLevel;
}

void synthlib_scope_draw(tRectangle r, const tSynthLibTap * tap, tRgb colour) {
    static float x[SCOPE_SAMPLES];

    tooltip_at(r, "The shape of the sound as it plays, one cycle held still.");
    uint32_t     n      = synthlib_tap_read(tap, x, SCOPE_SAMPLES);
    double       period = atomic_load(&((tSynthLibTap *)tap)->period);
    double       mid    = r.coord.y + (r.size.h / 2.0);
    float        peak   = 0.0f;
    double       length;
    double       start  = -1.0;

    sunk_frame(r);
    set_rgba_colour((tRgba){colour.red, colour.green, colour.blue, 0.18});
    render_line(mainArea, (tCoord){r.coord.x + 2.0, mid}, (tCoord){r.coord.x + r.size.w - 2.0, mid}, 1.0);

    if (n < SCOPE_SAMPLES) {
        return;
    }
    length = (period >= 2.0) ? cycle_length(x, n, period) : cycle_free(x, n);

    if (length < 2.0) {   // chords, noise, a sweep, a note's first moments: still a trace, never a blank
        length = NO_CYCLE_LENGTH;
    }

    for (uint32_t i = (uint32_t)(n - length - 1); i > (uint32_t)(n - (2.0 * length) - 2); i--) {   // the newest rising zero crossing a cycle back
        if ((x[i - 1] < 0.0f) && (x[i] >= 0.0f)) {
            start = (i - 1) + (x[i - 1] / (x[i - 1] - x[i]));
            break;
        }
    }

    if (start < 1.0) {
        start = n - length - 1;
    }

    for (uint32_t i = (uint32_t)start; i < (uint32_t)(start + length) + 1; i++) {
        peak = fmaxf(peak, fabsf(x[i]));
    }

    if (peak < QUIET) {
        return;
    }
    double scale = (r.size.h * 0.42) / scope_level((tSynthLibTap *)tap, peak);   // notes §3: in proportion to the loudest lately
    int    steps = (int)fmax(16.0, fmin(r.size.w * 2.0, length));
    tCoord prev  = {0};

    for (int pass = 0; pass < 2; pass++) {     // a soft glow, then the trace
        set_rgba_colour(pass == 0 ? (tRgba){colour.red, colour.green, colour.blue, 0.25}
                                                                                         : (tRgba){colour.red, colour.green, colour.blue, 1.0});

        for (int s = 0; s <= steps; s++) {
            double   t  = start + ((length * s) / steps);
            uint32_t i  = (uint32_t)t;
            double   f  = t - i;
            double   v  = (i + 1 < n) ? ((x[i] * (1.0 - f)) + (x[i + 1] * f)) : x[n - 1];
            tCoord   at = {r.coord.x + 2.0 + (((r.size.w - 4.0) * s) / steps), mid - (v * scale)};

            if (s > 0) {
                render_line(mainArea, prev, at, pass == 0 ? 2.5 : 1.0);
            }
            prev = at;
        }
    }
}

// notes §4
void synthlib_levels_draw(tRectangle r, tSynthLibLevels * levels, tRgb colour) {
    struct timespec now;
    float           l, rr;
    double          meters  = (2.0 * LEVELS_METER_W) + (3.0 * LEVELS_GAP);
    tRectangle      scope   = {r.coord, {r.size.w - meters, r.size.h}};
    double          x       = r.coord.x + scope.size.w + (2.0 * LEVELS_GAP);

    clock_gettime(CLOCK_MONOTONIC, &now);
    double          seconds = (double)now.tv_sec + ((double)now.tv_nsec * 1e-9);

    synthlib_tap_take_peaks(&levels->tap, &l, &rr);
    synthlib_meter_update(&levels->left, l, seconds);
    synthlib_meter_update(&levels->right, rr, seconds);
    synthlib_scope_draw(scope, &levels->tap, colour);
    synthlib_meter_draw((tRectangle){{x, r.coord.y}, {LEVELS_METER_W, r.size.h}}, &levels->left);
    synthlib_meter_draw((tRectangle){{x + LEVELS_METER_W + LEVELS_GAP, r.coord.y}, {LEVELS_METER_W, r.size.h}}, &levels->right);
}

// notes §5
bool synthlib_levels_moving(const tSynthLibLevels * levels) {
    return synthlib_tap_sounding(&levels->tap) || (levels->left.level > FLOOR_DB) || (levels->right.level > FLOOR_DB)
           || (levels->left.hold > FLOOR_DB) || (levels->right.hold > FLOOR_DB);
}
