/*
 * SynthLib - shared code for Chris Purusha's applications and plug-ins.
 *
 * Copyright (C) 2026 Chris Turner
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
// Notes: Docs/code-notes/synthlibSimpleWindow.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "geometry.h"
#include "synthlibDefs.h"
#include "synthlibGlobals.h"
#include "synthlibHost.h"
#include "synthlibSimpleWindow.h"
#include "utilsGraphics.h"

#if defined (_WIN32)
#define FONT_PATH            "C:/Windows/Fonts/arial.ttf"
#elif defined (__linux__)
#include "synthlibFontLinux.h"
#define FONT_PATH            synthlib_linux_font_path()
#else
#define FONT_PATH            "/System/Library/Fonts/Supplemental/Arial.ttf"
#endif
#define FONT_PRELOAD_SIZE    (16.0)
#define BAR_GAP              (8.0)
#define BAR_W                (8.0)
#define BUTTON_TEXT          (12.0)

const tRgb gSimpleWhite       = {0.95, 0.95, 0.97};
const tRgb gSimpleSoft        = {0.72, 0.72, 0.74};
const tRgb gSimpleRow         = {0.24, 0.24, 0.26};
const tRgb gSimpleAmber       = {0.95, 0.68, 0.28};
const tRgb gSimpleGreen       = {0.50, 0.80, 0.54};
const tRgb gSimpleButtonGreen = {0.30, 0.50, 0.36};
const tRgb gSimpleButtonAmber = {0.62, 0.44, 0.18};
const tRgb gSimpleButtonGrey  = {0.40, 0.40, 0.43};
const tRgb gSimpleButtonRed   = {0.50, 0.30, 0.29};

void simple_window_init(tSimpleWindow * w, const tSimpleList * lists, int count) {
    memset(w, 0, sizeof(*w));
    memcpy(w->lists, lists, (size_t)count * sizeof(*lists));
    w->listCount = count;
    w->drawing   = -1;
    w->dragging  = -1;
}

bool simple_window_set_up(void ( *mouseCoord )(tCoord * coord)) {
    configure_synthlib_theme((tSynthLibTheme){
        .topBarHeight   = 0.0,
        .orange1        = (tRgb)RGB_ORANGE_1,
        .orange2        = (tRgb)RGB_ORANGE_2,
        .greenOn        = (tRgb)RGB_GREEN_ON,
        .backgroundGrey = (tRgb)RGB_BACKGROUND_GREY,
    });
    synthlib_host_init((tSynthLibHost){.mouseCoord = mouseCoord, .pointerCaptured = NULL});
    set_dial_style(eDialStyleShaded);
    return preload_glyph_textures(FONT_PATH, FONT_PRELOAD_SIZE);
}

bool simple_window_begin(tSimpleWindow * w, int pixelWidth, int pixelHeight, double canvasWidth) {
    if ((pixelWidth <= 0) || (pixelHeight <= 0)) {
        return false;
    }
    render_backend_set_surface(pixelWidth, pixelHeight);
    set_render_width(pixelWidth);
    set_render_height(pixelHeight);
    gGlobalGuiScale = (double)pixelWidth / canvasWidth;
    render_backend_clear((tRgb)RGB_BACKGROUND_GREY);
    w->hitCount     = 0;
    return true;
}

void simple_window_end(void) {
    render_backend_flush();
}

// Cut short with "..." when it is wider than there is room for
void simple_text(double x, double y, double height, double room, tRgb colour, const char * s) {
    char   shown[400];
    size_t n = strlen(s);

    snprintf(shown, sizeof(shown), "%s", s);
    n = strlen(shown);

    while ((n > 0) && (get_text_width(shown, height, eNoCache) > room)) {
        n--;
        snprintf(shown, sizeof(shown), "%.*s...", (int)n, s);
    }
    set_rgb_colour(colour);
    render_text(mainArea, (tRectangle){{x, y}, {0.0, height}}, shown);
}

void simple_button(tSimpleWindow * w, int kind, int row, double x, double y, double width, tRgb colour, const char * label) {
    tRectangle r     = draw_button_bounds((tRectangle){{x, y}, {width, SIMPLE_BUTTON_H}});
    double     shown = get_text_width(label, BUTTON_TEXT, eNoCache);

    draw_button_face(mainArea, r, colour);
    simple_text(x + fmax(2.0, (r.size.w - shown) * 0.5), y + ((r.size.h - BUTTON_TEXT) * 0.5), BUTTON_TEXT, width, gSimpleWhite, label);

    if (w->hitCount < SIMPLE_HITS_MAX) {
        w->hits[w->hitCount++] = (tSimpleHit){
            r, kind, row, w->drawing
        };
    }
}

// ---- lists ----------------------------------------------------------------------------------------------------

static double view_height(const tSimpleList * l) {
    return l->bottom - l->top;
}

static double max_scroll(const tSimpleList * l) {
    return fmax(0.0, l->contentHeight - view_height(l));
}

static tRectangle thumb(const tSimpleList * l) {
    double view = view_height(l);
    double h    = (max_scroll(l) > 0.0) ? fmax(30.0, view * view / l->contentHeight) : view;
    double y    = l->top + ((max_scroll(l) > 0.0) ? ((view - h) * l->scroll / max_scroll(l)) : 0.0);

    return (tRectangle){{
                            l->x + l->w + BAR_GAP, y
                        }, {
                            BAR_W, h
                        }
    };
}

double simple_list_begin(tSimpleWindow * w, int list) {
    const tSimpleList * l = &w->lists[list];

    w->drawing = list;
    render_clip_begin((tRectangle){{l->x, l->top}, {l->w + BAR_GAP, view_height(l)}});
    return l->top - l->scroll;
}

bool simple_list_shows(const tSimpleWindow * w, double y, double height) {
    const tSimpleList * l = &w->lists[w->drawing];

    return ((y + height) > l->top) && (y < l->bottom);
}

void simple_list_end(tSimpleWindow * w, double contentHeight) {
    tSimpleList * l = &w->lists[w->drawing];

    render_clip_end();
    l->contentHeight = contentHeight;
    l->scroll        = fmin(l->scroll, max_scroll(l));
    w->drawing       = -1;

    if (max_scroll(l) > 0.0) {
        set_rgb_colour((tRgb){0.22, 0.22, 0.24});
        render_rectangle(mainArea, (tRectangle){{l->x + l->w + BAR_GAP, l->top}, {BAR_W, view_height(l)}});
        set_rgb_colour((tRgb){0.52, 0.52, 0.56});
        render_rectangle(mainArea, thumb(l));
    }
}

void simple_list_reveal(tSimpleWindow * w, int list, double from, double height, bool atTop) {
    tSimpleList * l = &w->lists[list];

    if (atTop || (from < l->scroll)) {
        l->scroll = from;
    } else if ((from + height) > (l->scroll + view_height(l))) {
        l->scroll = from + height - view_height(l);
    }
    l->scroll = fmin(fmax(l->scroll, 0.0), max_scroll(l));
}

// ---- the pointer ----------------------------------------------------------------------------------------------

static bool within(tRectangle r, double x, double y) {
    return (x >= r.coord.x) && (x <= (r.coord.x + r.size.w)) && (y >= r.coord.y) && (y <= (r.coord.y + r.size.h));
}

// A button in a list answers only where the list shows it
const tSimpleHit * simple_window_hit(const tSimpleWindow * w, double x, double y) {
    for (int i = 0; i < w->hitCount; i++) {
        const tSimpleHit * h = &w->hits[i];

        if (within(h->where, x, y) && ((h->list < 0) || ((y > w->lists[h->list].top) && (y < w->lists[h->list].bottom)))) {
            return h;
        }
    }

    return NULL;
}

int simple_window_list_at(const tSimpleWindow * w, double x, double y) {
    for (int i = 0; i < w->listCount; i++) {
        const tSimpleList * l = &w->lists[i];

        if (within((tRectangle){{l->x, l->top}, {l->w, view_height(l)}}, x, y)) {
            return i;
        }
    }

    return -1;
}

bool simple_window_press_bar(tSimpleWindow * w, double x, double y) {
    for (int i = 0; i < w->listCount; i++) {
        const tSimpleList * l = &w->lists[i];
        tRectangle          t = thumb(l);

        if ((max_scroll(l) > 0.0) && within((tRectangle){{t.coord.x - 4.0, l->top}, {BAR_W + 8.0, view_height(l)}}, x, y)) {
            w->grab     = ((y >= t.coord.y) && (y <= (t.coord.y + t.size.h))) ? (y - t.coord.y) : (t.size.h * 0.5);
            w->dragging = i;
            simple_window_drag_bar(w, y);
            return true;
        }
    }

    return false;
}

void simple_window_drag_bar(tSimpleWindow * w, double y) {
    if (w->dragging >= 0) {
        tSimpleList * l    = &w->lists[w->dragging];
        double        room = view_height(l) - thumb(l).size.h;

        l->scroll = (room > 0.0) ? (fmin(fmax((y - w->grab - l->top) / room, 0.0), 1.0) * max_scroll(l)) : 0.0;
    }
}

// The list under the pointer, or the only one
void simple_window_scroll(tSimpleWindow * w, double x, double y, double dy) {
    int at = (w->listCount == 1) ? 0 : simple_window_list_at(w, x, y);

    if (at >= 0) {
        w->lists[at].scroll = fmin(fmax(w->lists[at].scroll + dy, 0.0), max_scroll(&w->lists[at]));
    }
}
