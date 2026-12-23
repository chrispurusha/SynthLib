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
// Notes: Docs/code-notes/animation.md - "// notes §k" refers there.

#include <math.h>
#include <time.h>

#include "animation.h"
#include "synthlibGlobals.h"

double animation_now(void) {
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + ((double)t.tv_nsec * 1e-9);
}

void animation_start(tAnimation * a, double seconds, tEase ease) {
    a->start   = animation_now();
    a->seconds = seconds;
    a->ease    = ease;
    a->running = seconds > 0.0;
    synthlib_request_redraw();
}

void animation_finish(tAnimation * a) {
    a->running = false;
    synthlib_request_redraw();
}

bool animation_running(tAnimation * a) {
    if (a->running && ((animation_now() - a->start) >= a->seconds)) {
        a->running = false;
        synthlib_request_redraw();     // the frame that shows the end
    }
    return a->running;
}

double animation_progress(tAnimation * a) {
    double p = 0.0;

    if (!animation_running(a)) {
        return 1.0;
    }
    synthlib_request_redraw();
    p = (animation_now() - a->start) / a->seconds;
    p = fmin(fmax(p, 0.0), 1.0);

    switch (a->ease) {
        case eEaseInOut:
            return p * p * (3.0 - (2.0 * p));

        case eEaseOut:
            return 1.0 - ((1.0 - p) * (1.0 - p));

        case eEaseLinear:
        default:
            return p;
    }
}

double animation_mix(double from, double to, double progress) {
    return from + ((to - from) * progress);
}

tCoord animation_mix_coord(tCoord from, tCoord to, double progress) {
    return (tCoord){
               animation_mix(from.x, to.x, progress), animation_mix(from.y, to.y, progress)
    };
}

tRgba animation_mix_colour(tRgba from, tRgba to, double progress) {
    return (tRgba){
               animation_mix(from.red, to.red, progress), animation_mix(from.green, to.green, progress),
               animation_mix(from.blue, to.blue, progress), animation_mix(from.alpha, to.alpha, progress)
    };
}

tCoord animation_along(const tCoord * points, int count, double progress) {
    double total = 0.0;

    if (count <= 0) {
        return (tCoord){
                   0.0, 0.0
        };
    }

    for (int i = 1; i < count; i++) {
        total += hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
    }

    total *= progress;

    for (int i = 1; i < count; i++) {
        double leg = hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);

        if ((total <= leg) && (leg > 0.0)) {
            return animation_mix_coord(points[i - 1], points[i], total / leg);
        }
        total -= leg;
    }

    return points[count - 1];
}
