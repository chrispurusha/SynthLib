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

static void check(bool ok, const char * what, const tSynthLibPluginDesc * d, double scale, int w, int h) {
    gDone++;

    if (!ok && (++gBad < 20)) {
        printf("FAIL %s: aspect %.4f scale %.2f at %d x %d\n", what, d->editorAspect, scale, w, h);
    }
}

static void kept(const tSynthLibPluginDesc * d, double scale, int w, int h, const char * what) {
    int w2 = w, h2 = h;

    synthlib_editor_constrain(d, scale, &w2, &h2);
    check((w2 == w) && (h2 == h), what, d, scale, w, h);
}

int main(void) {
    static const double kAspect[] = {1.0, 1.3333333333, 1.6180339, 1.7777777778, 2.35, 3.1, 0.62, 0.0};
    static const double kScale[]  = {1.0, 1.25, 1.5, 1.75, 2.0, 2.5};

    for (int a = 0; a < 8; a++) {
        for (int s = 0; s < 6; s++) {
            for (int open = 0; open < 2; open++) {
                tSynthLibPluginDesc d = {0};
                double              k = kScale[s];

                d.editorAspect       = kAspect[a];
                d.editorFreeAspect   = open == 1;
                d.editorDefaultWidth = 900.0;
                d.editorMinWidth     = 433.3;
                d.editorMaxWidth     = 1801.7;

                for (double width = 433.3; width <= 1801.7; width += 0.7) {   // the size an editor opens at
                    int w, h;

                    synthlib_editor_pixels(&d, k, width, (d.editorAspect > 0.0) ? (width / d.editorAspect) : width, &w, &h);
                    kept(&d, k, w, h, "the opening size");
                }

                for (int w0 = 300; w0 < 5000; w0 += 37) {   // whatever a host proposes
                    for (int h0 = 200; h0 < 4000; h0 += 41) {
                        int w = w0, h = h0;

                        synthlib_editor_constrain(&d, k, &w, &h);
                        kept(&d, k, w, h, "an answer fed back");
                        check((w >= (int)lround(d.editorMinWidth * k)) && (w <= (int)lround(d.editorMaxWidth * k)), "limits", &d, k, w, h);
                        check((open == 1) || (d.editorAspect <= 0.0) || (fabs(h - (w / d.editorAspect)) <= 0.5001), "shape", &d, k, w, h);
                    }
                }

                if ((open == 0) && (d.editorAspect > 0.0)) {   // each edge dragged, the host using every answer
                    int w = (int)lround(900.0 * k), h = (int)lround(w / d.editorAspect), to = w + 200, down;

                    for (int i = 0; i < 40; i++) {
                        w = to;
                        synthlib_editor_constrain(&d, k, &w, &h);
                    }

                    check(abs(w - to) <= 1 + (int)d.editorAspect, "the side dragged", &d, k, w, h);
                    down = h - 60;

                    for (int i = 0; i < 40; i++) {
                        h = down;
                        synthlib_editor_constrain(&d, k, &w, &h);
                    }

                    check(abs(h - down) <= 1 + (int)(1.0 / d.editorAspect), "the bottom dragged", &d, k, w, h);
                }
            }
        }
    }

    printf("editorSizeTest: %ld checks, %ld failures\n", gDone, gBad);
    return (gBad == 0) ? 0 : 1;
}
