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

// synthlibEditorSize.h: a size given out comes back unchanged, keeps the shape and the limits, and a drag settles

#include <stdio.h>
#include <stdlib.h>

#include "synthlibEditorSize.h"

static long gBad = 0, gDone = 0;

static void check(bool ok, const char * what, const tSynthLibEditorShape * d, double scale, int w, int h) {
    gDone++;

    if (!ok && (++gBad < 20)) {
        printf("FAIL %s: aspect %.4f scale %.2f at %d x %d\n", what, d->aspect, scale, w, h);
    }
}

static void kept(const tSynthLibEditorShape * d, double scale, int w, int h, const char * what) {
    int w2 = w, h2 = h;

    synthlib_editor_constrain(d, scale, &w2, &h2);
    check((w2 == w) && (h2 == h), what, d, scale, w, h);
}

static bool gWide;

static bool wide(void * inst, tSynthLibEditorShape * shape) {
    (void)inst;

    if (gWide) {
        *shape = (tSynthLibEditorShape){.defaultWidth = 1400.0, .minWidth = 900.0, .maxWidth = 2800.0, .aspect = 2.8};
    }
    return gWide;
}

// synthlibPlugin.h notes §25b: a second layout has its own limits, and the first gets its own back
static void two_shapes(void) {
    tSynthLibPluginDesc  desc = {.editorDefaultWidth = 860.0, .editorMinWidth = 645.0, .editorMaxWidth = 1720.0, .editorAspect = 860.0 / 612.0};
    int                  inst = 0, w = 1400, h = 500;
    tSynthLibEditorShape s    = synthlib_editor_shape(&desc, &inst);

    check(!s.alternate && (s.defaultWidth == 860.0) && (s.minWidth == 645.0) && (s.maxWidth == 1720.0) && (s.aspect == desc.editorAspect), "the descriptor's", &s, 1.0, 0, 0);
    desc.cb.editorShape = wide;
    s = synthlib_editor_shape(&desc, &inst);
    check(!s.alternate && (s.defaultWidth == 860.0), "the first layout", &s, 1.0, 0, 0);
    gWide = true;
    s     = synthlib_editor_shape(&desc, &inst);
    check(s.alternate && (s.defaultWidth == 1400.0), "the second layout", &s, 1.0, 0, 0);
    kept(&s, 1.0, w, h, "the second layout's size");
    s     = synthlib_editor_shape(&desc, NULL);
    check(!s.alternate, "no instance yet", &s, 1.0, 0, 0);
}

int main(void) {
    two_shapes();

    static const double kAspect[] = {1.0, 1.3333333333, 1.6180339, 1.7777777778, 2.35, 3.1, 0.62, 0.0};
    static const double kScale[]  = {1.0, 1.25, 1.5, 1.75, 2.0, 2.5};

    for (int a = 0; a < 8; a++) {
        for (int s = 0; s < 6; s++) {
            for (int open = 0; open < 2; open++) {
                tSynthLibEditorShape d = {0};
                double              k = kScale[s];

                d.aspect       = kAspect[a];
                d.freeAspect   = open == 1;
                d.defaultWidth = 900.0;
                d.minWidth     = 433.3;
                d.maxWidth     = 1801.7;

                for (double width = 433.3; width <= 1801.7; width += 0.7) {   // the size an editor opens at
                    int w, h;

                    synthlib_editor_pixels(&d, k, width, (d.aspect > 0.0) ? (width / d.aspect) : width, &w, &h);
                    kept(&d, k, w, h, "the opening size");
                }

                for (int w0 = 300; w0 < 5000; w0 += 37) {   // whatever a host proposes
                    for (int h0 = 200; h0 < 4000; h0 += 41) {
                        int w = w0, h = h0;

                        synthlib_editor_constrain(&d, k, &w, &h);
                        kept(&d, k, w, h, "an answer fed back");
                        check((w >= (int)lround(d.minWidth * k)) && (w <= (int)lround(d.maxWidth * k)), "limits", &d, k, w, h);
                        check((open == 1) || (d.aspect <= 0.0) || (fabs(h - (w / d.aspect)) <= 0.5001), "shape", &d, k, w, h);
                    }
                }

                if ((open == 0) && (d.aspect > 0.0)) {   // each edge dragged, the host using every answer
                    int w = (int)lround(900.0 * k), h = (int)lround(w / d.aspect), to = w + 200, down;

                    for (int i = 0; i < 40; i++) {
                        w = to;
                        synthlib_editor_constrain(&d, k, &w, &h);
                    }

                    check(abs(w - to) <= 1 + (int)d.aspect, "the side dragged", &d, k, w, h);
                    down = h - 60;

                    for (int i = 0; i < 40; i++) {
                        h = down;
                        synthlib_editor_constrain(&d, k, &w, &h);
                    }

                    check(abs(h - down) <= 1 + (int)(1.0 / d.aspect), "the bottom dragged", &d, k, w, h);
                }
            }
        }
    }

    printf("editorSizeTest: %ld checks, %ld failures\n", gDone, gBad);
    return (gBad == 0) ? 0 : 1;
}
