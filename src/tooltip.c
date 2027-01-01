/*
 * SynthLib - tooltips: what the thing under the pointer does, once it has rested there.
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
// Notes: Docs/code-notes/tooltip.md - "// notes §k" refers there.

#include "tooltip.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "geometry.h"
#include "utilsGraphics.h"

#define REST_S      (0.65)       // before the first shows
#define WARM_S      (0.5)        // after one, the next shows at once
#define TEXT_MAX    (480)
#define LINES       (7)
#define LINE_MAX    (128)
#define WIDEST      (28.0)       // in text heights
#define FRAME       {0.42, 0.42, 0.45}
#define FACE        {0.12, 0.12, 0.14}
#define NAME_INK    {0.97, 0.97, 0.98}
#define HELP_INK    {0.80, 0.80, 0.83}

static struct {
    bool       off, here, down;
    bool       seen, shown;
    tCoord     at;
    double     now;
    char       text[TEXT_MAX];   // under the pointer in this frame; empty: nothing
    tRectangle place, was;       // whose it is, and the one before
    double     since, left;      // over it since then; when one last went away
    bool       hushed;           // pressed: none until the pointer is elsewhere
} gTip;

void tooltip_begin(bool here, tCoord at, double seconds) {
    gTip.here = here;

    if (here) {   // notes §3: another window's frames leave the wait alone
        gTip.at      = at;
        gTip.now     = seconds;
        gTip.text[0] = '\0';
    }
}

bool tooltip_wanted(tRectangle area) {
    return !gTip.off && gTip.here && within_rectangle(gTip.at, area);
}

void tooltip_at(tRectangle area, const char * text) {
    if ((text != NULL) && (text[0] != '\0') && tooltip_wanted(area)) {
        snprintf(gTip.text, sizeof(gTip.text), "%s", text);
        gTip.place = area;
    }
}

void tooltip_cover(void) {
    if (gTip.here) {
        gTip.text[0] = '\0';
    }
}

void tooltip_pressed(bool down) {
    gTip.hushed = gTip.hushed || down || gTip.down;   // an "up" with none before it is nothing
    gTip.down   = down;
}

void tooltip_turn(bool on) {
    gTip.off    = !on;
    gTip.hushed = false;   // turned on over a control: its own shows
}

bool tooltip_on(void) {
    return !gTip.off;
}

bool tooltip_key(unsigned int typed) {
    if (typed != (unsigned int)'?') {
        return false;
    }
    tooltip_turn(gTip.off);
    return true;
}

const char * tooltip_menu_label(void) {
    return gTip.off ? "Tooltips (?)" : "* Tooltips (?)";
}

// broken at words, and where the text says; the lines, and how many of them are the name
static int wrapped(const char * text, double textH, double widest, char out[LINES][LINE_MAX], int * name) {
    int n = 0;

    *name     = 0;
    out[0][0] = '\0';

    while (*text != '\0') {
        size_t word = strcspn(text, " \n");
        char   to[2 * LINE_MAX];

        snprintf(to, sizeof(to), "%s%s%.*s", out[n], (out[n][0] != '\0') ? " " : "", (int)((word < LINE_MAX) ? word : (LINE_MAX - 1)), text);

        if ((out[n][0] != '\0') && ((strlen(to) >= LINE_MAX) || (get_text_width(to, textH, eNoCache) > widest))) {
            if (n + 1 == LINES) {
                break;
            }
            snprintf(out[++n], LINE_MAX, "%.*s", (int)word, text);
        } else {
            snprintf(out[n], LINE_MAX, "%.*s", LINE_MAX - 1, to);
        }
        text += word;

        if (*text == '\n') {
            *name       = (*name == 0) ? (n + 1) : *name;

            if (n + 1 == LINES) {
                break;
            }
            out[++n][0] = '\0';
        }
        text += (*text != '\0') ? 1 : 0;
    }
    return n + 1;
}

static void show(double width, double height, double textH) {   // notes §2
    char   line[LINES][LINE_MAX];
    int    name = 0;
    double pad = textH * 0.65, lineH = textH * 1.25;
    int    n    = wrapped(gTip.text, textH, fmin(textH * WIDEST, width - (4.0 * pad)), line, &name);
    double w = 0.0, h = (n * lineH) - (lineH - textH) + (2.0 * pad);

    for (int i = 0; i < n; i++) {
        w = fmax(w, get_text_width(line[i], textH, eNoCache));
    }

    w += 2.0 * pad;
    double x    = fmax(3.0, fmin(gTip.at.x + 4.0, width - w - 3.0));
    double y    = fmax(gTip.place.coord.y + gTip.place.size.h + 4.0, gTip.at.y + 14.0);

    y  = fmin(y, gTip.at.y + 44.0);  // of something tall, by the pointer

    if (y + h > height - 3.0) {
        y = fmax(3.0, fmin(gTip.place.coord.y, gTip.at.y) - h - 4.0);
    }
    set_rgb_colour((tRgb)FRAME);
    render_rectangle(mainArea, (tRectangle){{x - 1.0, y - 1.0}, {w + 2.0, h + 2.0}});
    set_rgb_colour((tRgb)FACE);
    render_rectangle(mainArea, (tRectangle){{x, y}, {w, h}});

    for (int i = 0; i < n; i++) {
        set_rgb_colour(((i < name) || (name == 0)) ? (tRgb)NAME_INK : (tRgb)HELP_INK);
        render_text(mainArea, (tRectangle){{x + pad, y + pad + (i * lineH)}, {0.0, textH}}, line[i]);
    }

    set_rgb_colour((tRgb)RGB_BLACK);
}

void tooltip_draw(double width, double height, double textH) {
    if (!gTip.here) {
        return;
    }

    if (gTip.text[0] == '\0') {
        gTip.left   = gTip.shown ? gTip.now : gTip.left;
        gTip.seen   = gTip.shown = false;
        gTip.hushed = gTip.down;
        return;
    }

    if (!gTip.seen || (memcmp(&gTip.was, &gTip.place, sizeof(tRectangle)) != 0)) {
        bool warm = gTip.shown || ((gTip.now - gTip.left) < WARM_S);

        gTip.since  = warm ? (gTip.now - REST_S) : gTip.now;
        gTip.hushed = gTip.hushed && !gTip.seen;
        gTip.was    = gTip.place;
        gTip.seen   = true;
    }
    gTip.shown = !gTip.down && !gTip.hushed && ((gTip.now - gTip.since) >= REST_S);

    if (gTip.shown) {
        show(width, height, (textH > 0.0) ? textH : 12.0);
    }
}

double tooltip_due(void) {
    if (!gTip.here || !gTip.seen || gTip.shown || gTip.down || gTip.hushed) {
        return -1.0;
    }
    return fmax(0.0, REST_S - (gTip.now - gTip.since));
}
