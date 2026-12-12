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
// Notes: Docs/code-notes/envelopeView.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>

#include "envelopeView.h"
#include "utilsGraphics.h"

#define HELD_SHARE      (0.16)     // of the width, for the held stage
#define TIME_KNEE       (0.010)    // notes §2: seconds; the scale is linear below, logarithmic above
#define CURVE_STEPS     (16)
#define POINT_RADIUS    (4.5)
#define HIT_RADIUS      (8.0)
#define FINE_FACTOR     (0.2)
#define INSET           (6.0)      // keeps the points inside the frame

typedef struct {
    double     x[SYNTHLIB_ENV_MAX_STAGES + 1]; // [0] the start, [i + 1] stage i's end
    double     level[SYNTHLIB_ENV_MAX_STAGES + 1];
    double     stageWidth;                     // the most a timed stage can take
    tRectangle plot;
} tEnvShape;

static double value_of(const tEnvValues * v, uint32_t id) {
    return ((id == SYNTHLIB_ENV_NONE) || (v->value == NULL)) ? 0.0 : v->value(id, v->user);
}

static double seconds_of(const tEnvelope * env, const tEnvValues * v, uint32_t id, double normalized) {
    return (v->seconds != NULL) ? v->seconds(id, normalized, v->user) : (normalized * env->maxSeconds);
}

static double level_of(const tEnvValues * v, uint32_t id, double normalized) {
    return (v->level != NULL) ? v->level(id, normalized, v->user) : normalized;
}

static int32_t steps_of(const tEnvValues * v, uint32_t id) {
    int32_t steps = (v->steps != NULL) ? v->steps(id, v->user) : 127;

    return (steps > 0) ? steps : 127;
}

// notes §2: one scale for every stage and every patch
static double time_width(const tEnvelope * env, double seconds, double stageWidth) {
    double full = log1p(env->maxSeconds / TIME_KNEE);

    return stageWidth * fmin(1.0, log1p(fmax(0.0, seconds) / TIME_KNEE) / full);
}

static double stage_level(const tEnvStage * s, const tEnvValues * v) {
    return (s->levelParam == SYNTHLIB_ENV_NONE) ? s->level : fmin(1.0, fmax(0.0, level_of(v, s->levelParam, value_of(v, s->levelParam))));
}

static void shape_of(tRectangle r, const tEnvelope * env, const tEnvValues * v, tEnvShape * shape) {
    uint32_t count = (env->count < SYNTHLIB_ENV_MAX_STAGES) ? env->count : SYNTHLIB_ENV_MAX_STAGES;
    int      timed = 0;
    bool     held  = false;

    for (uint32_t i = 0; i < count; i++) {
        if (env->stages[i].timeParam == SYNTHLIB_ENV_NONE) {
            held = true;
        } else {
            timed++;
        }
    }

    shape->plot       = (tRectangle){{
                                         r.coord.x + INSET, r.coord.y + INSET
                                     }, {
                                         r.size.w - (2.0 * INSET), r.size.h - (2.0 * INSET)
                                     }
    };
    shape->stageWidth = (shape->plot.size.w * (held ? (1.0 - HELD_SHARE) : 1.0)) / ((timed > 0) ? timed : 1);
    shape->x[0]       = shape->plot.coord.x;
    shape->level[0]   = (env->startParam == SYNTHLIB_ENV_NONE) ? env->startLevel
                                                               : fmin(1.0, fmax(0.0, level_of(v, env->startParam, value_of(v, env->startParam))));

    for (uint32_t i = 0; i < count; i++) {
        const tEnvStage * s = &env->stages[i];
        double            w = (s->timeParam == SYNTHLIB_ENV_NONE) ? (shape->plot.size.w * HELD_SHARE)
                                                                  : time_width(env, seconds_of(env, v, s->timeParam, value_of(v, s->timeParam)), shape->stageWidth);

        shape->x[i + 1]     = shape->x[i] + w;
        shape->level[i + 1] = stage_level(s, v);
    }
}

static double y_of(const tEnvShape * shape, double level) {
    return shape->plot.coord.y + ((1.0 - level) * shape->plot.size.h);
}

static double curve_at(tEnvCurve curve, double t) {   // 0..1 of the way from one level to the next
    switch (curve) {
        case eEnvCurveFalling:
            return (1.0 - exp(-4.0 * t)) / (1.0 - exp(-4.0));

        case eEnvCurveRising:
            return t * t * t;

        default:
            return t;
    }
}

static tEnvCurve curve_of(const tEnvStage * s, const tEnvValues * v) {
    return ((s->curveParam != SYNTHLIB_ENV_NONE) && (value_of(v, s->curveParam) >= 0.5)) ? s->curveOn : s->curve;
}

// notes §4: a lit, raised circle, as the knobs are
static void draw_point(tCoord c, tRgb colour, bool lit) {
    double r = POINT_RADIUS * (lit ? 1.25 : 1.0);

    set_rgba_colour((tRgba){0.0, 0.0, 0.0, 0.40});
    render_circle_part(mainArea, (tCoord){c.x + 1.0, c.y + 1.0}, r, 24, 0, 24);
    set_rgb_colour((tRgb){0.10, 0.10, 0.10});
    render_circle_part(mainArea, c, r, 24, 0, 24);
    set_rgb_colour((tRgb){colour.red * 0.75, colour.green * 0.75, colour.blue * 0.75});
    render_circle_part(mainArea, c, r - 1.0, 24, 0, 24);
    set_rgb_colour(lit ? (tRgb){fmin(1.0, colour.red + 0.35), fmin(1.0, colour.green + 0.35), fmin(1.0, colour.blue + 0.35)}
                                                                                                                             : colour);
    render_circle_part(mainArea, (tCoord){c.x - (r * 0.15), c.y - (r * 0.15)}, r * 0.65, 24, 0, 24);
    set_rgba_colour((tRgba){1.0, 1.0, 1.0, 0.55});
    render_circle_part(mainArea, (tCoord){c.x - (r * 0.35), c.y - (r * 0.35)}, r * 0.25, 12, 0, 12);
}

void synthlib_envelope_draw(tRectangle r, const tEnvelope * env, const tEnvValues * v, tRgb colour, int hover, int held) {
    tEnvShape shape;
    uint32_t  count = (env->count < SYNTHLIB_ENV_MAX_STAGES) ? env->count : SYNTHLIB_ENV_MAX_STAGES;
    double    floor;

    shape_of(r, env, v, &shape);
    floor = y_of(&shape, 0.0);

    set_rgb_colour((tRgb){0.16, 0.16, 0.17});   // the frame, sunk into the panel
    render_rectangle(mainArea, r);
    set_rgba_colour((tRgba){0.0, 0.0, 0.0, 0.45});
    render_rectangle(mainArea, (tRectangle){r.coord, {r.size.w, 1.0}});
    render_rectangle(mainArea, (tRectangle){r.coord, {1.0, r.size.h}});
    set_rgba_colour((tRgba){1.0, 1.0, 1.0, 0.12});
    render_rectangle(mainArea, (tRectangle){{r.coord.x, r.coord.y + r.size.h - 1.0}, {r.size.w, 1.0}});
    render_rectangle(mainArea, (tRectangle){{r.coord.x + r.size.w - 1.0, r.coord.y}, {1.0, r.size.h}});

    for (int pass = 0; pass < 2; pass++) {   // the area under the curve, then the curve over it
        for (uint32_t i = 0; i < count; i++) {
            tEnvCurve curve = curve_of(&env->stages[i], v);
            double    x0 = shape.x[i], x1 = shape.x[i + 1];
            double    l0 = shape.level[i], l1 = shape.level[i + 1];
            tCoord    prev  = {x0, y_of(&shape, l0)};

            for (int k = 1; k <= CURVE_STEPS; k++) {
                double t    = (double)k / CURVE_STEPS;
                tCoord next = {x0 + ((x1 - x0) * t), y_of(&shape, l0 + ((l1 - l0) * curve_at(curve, t)))};

                if (pass == 0) {
                    set_rgba_colour((tRgba){colour.red, colour.green, colour.blue, 0.22});
                    render_triangle(mainArea, (tTriangle){prev, {next.x - prev.x, next.y - prev.y}, {next.x - prev.x, floor - prev.y}});
                    render_triangle(mainArea, (tTriangle){prev, {next.x - prev.x, floor - prev.y}, {0.0, floor - prev.y}});
                } else {
                    set_rgb_colour(colour);
                    render_line(mainArea, prev, next, 1.5);
                }
                prev = next;
            }
        }
    }

    if (env->startParam != SYNTHLIB_ENV_NONE) {
        draw_point((tCoord){shape.x[0], y_of(&shape, shape.level[0])}, colour, ((int)env->count == hover) || ((int)env->count == held));
    }

    for (uint32_t i = 0; i < count; i++) {
        draw_point((tCoord){shape.x[i + 1], y_of(&shape, shape.level[i + 1])}, colour, ((int)i == hover) || ((int)i == held));
    }
}

int synthlib_envelope_hit(tRectangle r, const tEnvelope * env, const tEnvValues * v, tCoord at) {
    tEnvShape shape;
    uint32_t  count = (env->count < SYNTHLIB_ENV_MAX_STAGES) ? env->count : SYNTHLIB_ENV_MAX_STAGES;
    int       best  = -1;
    double    near  = HIT_RADIUS * HIT_RADIUS;

    shape_of(r, env, v, &shape);

    if (env->startParam != SYNTHLIB_ENV_NONE) {
        double dx = at.x - shape.x[0], dy = at.y - y_of(&shape, shape.level[0]);

        if (((dx * dx) + (dy * dy)) <= near) {
            best = (int)env->count;
            near = (dx * dx) + (dy * dy);
        }
    }

    for (uint32_t i = 0; i < count; i++) {   // the last of points on top of each other wins, as it is drawn last
        double dx = at.x - shape.x[i + 1], dy = at.y - y_of(&shape, shape.level[i + 1]);

        if (((dx * dx) + (dy * dy)) <= near) {
            best = (int)i;
            near = (dx * dx) + (dy * dy);
        }
    }

    return best;
}

// notes §5: the dial step whose drawing lands nearest `target`
static double nearest_time(const tEnvelope * env, const tEnvValues * v, uint32_t id, double target, double stageWidth) {
    int32_t steps = steps_of(v, id);
    double  best = 0.0, near = INFINITY;

    for (int32_t k = 0; k <= steps; k++) {
        double n = (double)k / steps;
        double d = fabs(time_width(env, seconds_of(env, v, id, n), stageWidth) - target);

        if (d < near) {
            near = d;
            best = n;
        }
    }

    return best;
}

static double nearest_level(const tEnvValues * v, uint32_t id, double target) {
    int32_t steps = steps_of(v, id);
    double  best = 0.0, near = INFINITY;

    for (int32_t k = 0; k <= steps; k++) {
        double n = (double)k / steps;
        double d = fabs(level_of(v, id, n) - target);

        if (d < near) {
            near = d;
            best = n;
        }
    }

    return best;
}

int synthlib_envelope_drag(tRectangle r, const tEnvelope * env, const tEnvValues * v, int point, tCoord grabAt, tCoord at, bool fine, tEnvEdit edits[2]) {
    tEnvShape         shape;
    const tEnvStage * s;
    int               n = 0;

    if ((point == (int)env->count) && (env->startParam != SYNTHLIB_ENV_NONE)) {   // the start: its level only
        shape_of(r, env, v, &shape);

        if (fine) {
            at.y = grabAt.y + ((at.y - grabAt.y) * FINE_FACTOR);
        }
        edits[0] = (tEnvEdit){
            env->startParam, nearest_level(v, env->startParam, fmin(1.0, fmax(0.0, 1.0 - ((at.y - shape.plot.coord.y) / shape.plot.size.h))))
        };
        return 1;
    }

    if ((point < 0) || ((uint32_t)point >= env->count) || (point >= SYNTHLIB_ENV_MAX_STAGES)) {
        return 0;
    }

    if (fine) {
        at = (tCoord){
            grabAt.x + ((at.x - grabAt.x) * FINE_FACTOR), grabAt.y + ((at.y - grabAt.y) * FINE_FACTOR)
        };
    }
    shape_of(r, env, v, &shape);
    s = &env->stages[point];

    if (s->timeParam != SYNTHLIB_ENV_NONE) {
        edits[n++] = (tEnvEdit){
            s->timeParam, nearest_time(env, v, s->timeParam, at.x - shape.x[point], shape.stageWidth)
        };
    }

    if (s->levelParam != SYNTHLIB_ENV_NONE) {
        double level = 1.0 - ((at.y - shape.plot.coord.y) / shape.plot.size.h);

        edits[n++] = (tEnvEdit){
            s->levelParam, nearest_level(v, s->levelParam, fmin(1.0, fmax(0.0, level)))
        };
    }
    return n;
}
