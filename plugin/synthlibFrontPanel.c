/*
 * SynthLib - an instrument's own front panel as a page of the drawn plug-in panel.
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
// Notes: Docs/code-notes/synthlibFrontPanel.md - "// notes §k" refers there.
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "synthlibFrontPanel.h"

#include "synthlibDefs.h"
#include "synthlibGlobals.h"
#include "geometry.h"
#include "utilsGraphics.h"
#include "buttonPress.h"

#define MAX_SHOWN          (160)
#define TOUCHED_S          (2.5)   // how long the display stays on a control let go
#define KNOB_DOTS          (11)
#define DOME_STEPS         (12)
#define DOME_DOTS          (3)
#define KNOB_FROM          (-135.0) // degrees from the top, as the dials' own travel
#define KNOB_TRAVEL        (270.0)
#define TEXT_MIN_H         (4.5)
#define LEGEND_GAP         (3.0)
#define LINE_STEP          (1.15)
#define DISPLAY_PAD        (7.0)
#define MENU_NONE          (-1)
#define MENU_SHOWN         (-2)       // a product's own, synthlib_front_panel_show()
#define BLANK_COLOUR       (0x26282C) // notes §7
#define BLANK_EDGE         (0x3A3D43)
#define SCREW_COLOUR       (0x70747C)
#define BLANK_GAP          (2.0)
#define SCREW_R            (3.0)
#define SCREW_IN           (9.0)
#define PRESS_DOWN_S       (0.03) // notes §5: the cap's way down, how long it is seen there at least, and its way up
#define PRESS_HOLD_S       (0.12)
#define PRESS_UP_S         (0.09)
#define CAP_RAISED         (0.9) // above and below its middle, canvas units
#define CAP_SUNK           (0.35)
#define SUNK_DARKER        (0.10)
#define SELECTOR_FROM      (-75.0) // notes §8
#define SELECTOR_SWEEP     (150.0)
#define SELECTOR_CAP       (0.42)
#define PLACE_GAP          (2.5)
#define PLACE_LIFT         (1.2)   // the top ones, clear of their neighbours
#define ROCKER_EDGE        (1.0)
#define WHEEL_RIBS         (15)    // notes §9
#define WHEEL_SLICES       (24)
#define WHEEL_TURN         (100.0) // degrees from end to end
#define BLACK_LENGTH       (0.62)
#define BLACK_WIDTH        (0.58)
#define KEY_SOFT           (0.35) // a key's velocity at its far end; at the near one, full
#define DIAL_STEPS         (127)  // a finely stepped dial moves as one of these many
#define RING_LEDS          (15)   // notes §11
#define RING_SWEEP         (280.0)
#define RING_IN            (0.61) // of its radius
#define RING_OUT           (0.90)
#define RING_CAP           (0.53)
#define DIGIT_SLANT        (0.12)
#define SCALE_GAP          (1.6)
#define STICK_THROW        (0.3)  // of its slot, either way
#define STICK_WIDTH        (0.36)
#define SLIDER_CAP         (0.27) // notes §12: of its height
#define FIGURES_AT         (1.68) // notes §13: of the knob's radius
#define FIGURES_H          (0.36)
#define DOT_ROWS           (9.9)  // of a character: seven, a gap and the cursor
#define SEGMENT_FIGURES    (4)    // notes §14
#define STEEL_RAYS         (48)
#define SPUN_RING       (1.72)                 // of the knob's radius
#define SPUN_LAMPS      (21)
#define TICKS              (11)   // notes §15
#define FLUTES             (36)
#define SLIDER_PART        (0.55) // a slider's cap, at most so much of its length
#define SLIDER_SHAPE       (2.6)  // and of its width
#define SWITCH_PLACES      (5)    // a slider of as many steps or fewer is a switch
#define TAG_H              (13.0)
#define TAG_TEXT           (8.0)
#define MAP_FRAME          (0xFFFFFF)

static const tSynthLibFrontPanel *  gPanel;
static const tSynthLibFrontSource * gSource;              // notes §6
static int32_t                      gGroup[SYNTHLIB_FRONT_GROUPS];
static int32_t                      gMenu    = MENU_NONE; // notes §4: the open one's place in the product's table
static uint32_t                     gShownPage;
static tSynthLibFrontMenu           gShown;               // MENU_SHOWN's
static tSynthLibFrontItem           gShownItems[MAX_SHOWN];
static uint32_t                     gTouched = SYNTHLIB_FRONT_NONE;
static const char *                 gMissing;                       // a control with no counterpart, pressed or turned last
static bool                         gHeld;
static uint32_t                     gTouchedOwn;                    // the part's id, while gTouched is SYNTHLIB_FRONT_OWN
static uint32_t                     gCurrent = SYNTHLIB_FRONT_NONE; // of the display's own, turned last
static double                       gTouchedAt;
static const tSynthLibFrontPart *   gTouchedPart;                   // notes §15: where its value is shown
static const tSynthLibFrontPart *   gDown;                          // notes §5: the button pressed last
static double                       gDownAt;
static double                       gUpAt;                          // 0 while it is held

static const tSynthLibFrontPart *   gMoving;                        // notes §9: the wheel, pad or keyboard held
static double                       gMoveFrom;                      // where the wheel stood, and the pointer
static tCoord                       gMoveAt;
static int                          gKey     = -1;                  // the key held
static double                       gSlide;                         // notes §12: how far the panel is slid to the left, canvas units
static bool                         gSliding;                       // its map is held

static const char * host_name(void) {
    return (gSource->host != NULL) ? gSource->host : "plug-in";
}

static double now_s(void) {
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + ((double)t.tv_nsec * 1e-9);
}

static tRgb rgb(uint32_t c) {
    return (tRgb){
        ((c >> 16) & 0xFF) / 255.0, ((c >> 8) & 0xFF) / 255.0, (c & 0xFF) / 255.0
    };
}

static tRgba rgba(uint32_t c) {
    tRgb k = rgb(c);

    return (tRgba){
        k.red, k.green, k.blue, 1.0
    };
}

static tRgb between(tRgb a, tRgb b, double t) {
    return (tRgb){
        a.red + ((b.red - a.red) * t), a.green + ((b.green - a.green) * t), a.blue + ((b.blue - a.blue) * t)
    };
}

static double at_x(double x) {
    return gPanel->x + ((x - gPanel->originX) * gPanel->scaleX) - ((gPanel->viewWidth > 0.0) ? gSlide : 0.0);
}

static double at_y(double y) {
    return gPanel->y + (y * gPanel->scaleY);
}

static tRectangle around(const tSynthLibFrontPart * p, double w, double h) {
    return (tRectangle){{
                            at_x(p->x) - (w / 2.0), at_y(p->y) - (h / 2.0)
                        }, {
                            w, h
                        }
    };
}

static tRectangle area_of(const tSynthLibFrontPart * p) {
    return (tRectangle){{
                            at_x(p->x), at_y(p->y)
                        }, {
                            p->w * gPanel->scaleX, p->h * gPanel->scaleY
                        }
    };
}

static double knob_size(const tSynthLibFrontPart * p) {
    return (p->w > 0.0) ? p->w : gPanel->knobSize;
}

static double button_h(const tSynthLibFrontPart * p) {
    return ((gPanel->slotButtons || gPanel->metalButtons || gPanel->capButtons) && (p->h > 0.0)) ? p->h : gPanel->buttonH;
}

static double button_w(const tSynthLibFrontPart * p) {
    return (p->w > 0.0) ? p->w : gPanel->buttonW;
}

static bool shifted(void) {
    return (gPanel->shiftGroup >= 0) && (gGroup[gPanel->shiftGroup] != 0);
}

// ---- The display's parameters - notes §4 --------------------------------------------------------------------

static uint32_t values_a_page(void) {
    return (gPanel->displayValues > 0) ? gPanel->displayValues : 1;
}

static bool is_own_item(uint32_t id) {   // notes §20
    return (id >= SYNTHLIB_FRONT_OWN_ITEM(0)) && (id < SYNTHLIB_FRONT_OWN) && (gPanel->own != NULL) && (gPanel->turn != NULL);
}

static bool shows(uint32_t id) {
    return (id != SYNTHLIB_FRONT_NONE) && (is_own_item(id) || gSource->has(id));
}

// the open menu, of siblings the one its group has chosen now; NULL for none
static const tSynthLibFrontMenu * open_menu(void) {
    if (gMenu == MENU_SHOWN) {
        return &gShown;
    }

    if ((gMenu == MENU_NONE) && (gPanel->homeMenu == 0)) {
        return NULL;
    }
    const tSynthLibFrontMenu * m = &gPanel->menus[(gMenu == MENU_NONE) ? (int32_t)gPanel->homeMenu - 1 : gMenu];

    if (m->siblings > 0) {
        int32_t at = gGroup[m->group];

        m += (at < (int32_t)m->siblings) ? at : ((int32_t)m->siblings - 1);
    }
    return m;
}

static uint32_t page_count(void) {
    const tSynthLibFrontMenu * m = open_menu();

    return (m != NULL) ? ((m->count + values_a_page() - 1) / values_a_page()) : 0;
}

static uint32_t page_now(void) {
    uint32_t pages = page_count();

    return ((pages > 0) && (gShownPage >= pages)) ? (pages - 1) : gShownPage;   // a shorter sibling
}

static const tSynthLibFrontItem * item_at(uint32_t place) {
    const tSynthLibFrontMenu * m  = open_menu();
    uint32_t                   at = (page_now() * values_a_page()) + place;

    return ((m != NULL) && (place < values_a_page()) && (at < m->count)) ? &m->items[at] : NULL;
}

bool synthlib_front_panel_menu_open(void) {
    return gMenu != MENU_NONE;
}

static void set_menu(int32_t menu) {
    gMenu      = menu;
    gShownPage = 0;
    gTouched   = SYNTHLIB_FRONT_NONE;
    gMissing   = NULL;
}

void synthlib_front_panel_show(const char * title, const tSynthLibFrontItem * items, uint32_t count) {
    gShown = (tSynthLibFrontMenu){
        .title = title, .items = gShownItems, .count = (count < MAX_SHOWN) ? count : MAX_SHOWN
    };
    memcpy(gShownItems, items, gShown.count * sizeof(gShownItems[0]));
    set_menu(MENU_SHOWN);
}

void synthlib_front_panel_close(void) {
    set_menu(MENU_NONE);
}

int32_t synthlib_front_panel_text(uint32_t id, char * out, size_t len) {
    out[0] = '\0';
    return ((gSource != NULL) && gSource->has(id)) ? gSource->text(id, out, len) : 0;
}

void synthlib_front_panel_open_menu(uint32_t menu) {
    set_menu((int32_t)menu);
}

bool synthlib_front_panel_menu_is(uint32_t menu) {
    return gMenu == (int32_t)menu;
}

void synthlib_front_panel_toggle_menu(uint32_t menu) {
    set_menu(synthlib_front_panel_menu_is(menu) ? MENU_NONE : (int32_t)menu);
}

void synthlib_front_panel_select(uint32_t group, int32_t value) {
    if (group < SYNTHLIB_FRONT_GROUPS) {
        gGroup[group] = value;
    }
}

void synthlib_front_panel_page(int32_t direction) {
    int32_t pages = (int32_t)page_count();

    if (pages > 0) {
        gShownPage = (uint32_t)((((int32_t)page_now() + direction) + pages) % pages);
        gTouched   = SYNTHLIB_FRONT_NONE;
    }
}

uint32_t synthlib_front_panel_shown(uint32_t place) {
    const tSynthLibFrontItem * item = item_at(place);

    return (item != NULL) ? item->paramId : SYNTHLIB_FRONT_NONE;
}

double synthlib_front_panel_time(void) {
    return now_s();
}

uint32_t synthlib_front_panel_current(void) {
    for (uint32_t k = 0; k < gPanel->displayValues; k++) {
        if ((gCurrent != SYNTHLIB_FRONT_NONE) && (synthlib_front_panel_shown(k) == gCurrent)) {
            return gCurrent;
        }
    }

    for (uint32_t k = 0; k < gPanel->displayValues; k++) {   // else the first there is
        uint32_t id = synthlib_front_panel_shown(k);

        if (shows(id)) {
            return id;
        }
    }

    return SYNTHLIB_FRONT_NONE;
}

// ---- Drawing ------------------------------------------------------------------------------------------------

// one or more lines, each fitted to w (0: as it comes); align 0 from x, 0.5 centred on it, 1 up to it
static void draw_lines(const char * text, double x, double y, double w, double h, double align, tRgb colour) {
    double least = (gPanel->textMinH > 0.0) ? gPanel->textMinH : TEXT_MIN_H;

    set_rgb_colour(colour);

    while (*text != '\0') {
        char         line[64];
        const char * end = strchr(text, '\n');
        size_t       n   = (end != NULL) ? (size_t)(end - text) : strlen(text);
        double       th  = h;

        snprintf(line, sizeof(line), "%.*s", (int)n, text);

        while ((w > 0.0) && (th > least) && (get_text_width(line, th, eNoCache) > w)) {
            th -= 0.25;
        }

        for (size_t cut = strlen(line); (w > 0.0) && (cut > 1) && (get_text_width(line, th, eNoCache) > w);) {   // nor does it run over at its smallest
            line[--cut] = '\0';
        }

        render_text(mainArea, (tRectangle){{x - (get_text_width(line, th, eNoCache) * align), y + ((h - th) / 2.0)}, {0.0, th}}, line);
        y    += h * LINE_STEP;
        text += n + ((end != NULL) ? 1 : 0);
    }
}

// the legend under a control, and the shifted one under that: whichever is in force is bright
static void draw_legend(const tSynthLibFrontPart * p, double below, double w, bool works) {
    double y   = at_y(p->y) + below + LEGEND_GAP;
    tRgb   ink = rgb(p->ink);
    tRgb   dim = rgb(gPanel->dimInk);

    if (p->text != NULL) {
        draw_lines(p->text, at_x(p->x), y, w, gPanel->textH, 0.5, (works && !(shifted() && (p->second != NULL))) ? ink : dim);
    }

    if ((p->second != NULL) && !((p->kind == eSynthLibFrontKnob) && (gPanel->knobStyle == eSynthLibFrontKnobsLeds))) {   // there it is the ring's scale
        draw_lines(p->second, at_x(p->x), y + (gPanel->textH * LINE_STEP), w, gPanel->textH - 0.5, 0.5, shifted() ? rgb(gPanel->shiftInk) : between(rgb(gPanel->shiftInk), (tRgb)RGB_BLACK, 0.25));
    }
}

static void disc(double x, double y, double r, tRgb colour) {
    set_rgb_colour(colour);
    render_circle_part_angle(mainArea, (tCoord){x, y}, r, 0.0, 360.0, 32);
}

static bool is_knob(const tSynthLibFrontPart * p) {
    return (p->kind == eSynthLibFrontKnob) || (p->kind == eSynthLibFrontSelector) || (p->kind == eSynthLibFrontSlider);
}

static uint32_t knob_param(void * user, const tSynthLibFrontPart * p) {
    if (p->kind == eSynthLibFrontEncoder) {
        return synthlib_front_panel_shown(p->a);
    }
    return (gPanel->knob != NULL) ? gPanel->knob(user, p->id, gGroup, gSource->values()) : SYNTHLIB_FRONT_NONE;
}

// where a knob stands; false for one that turns nothing
static bool knob_state(void * user, const tSynthLibFrontPart * p, tSynthLibFrontOwn * out) {
    uint32_t id    = knob_param(user, p);

    memset(out, 0, sizeof(*out));
    out->steps = 1;

    if (((id == SYNTHLIB_FRONT_OWN) && (gPanel->own != NULL)) || is_own_item(id)) {
        gPanel->own(user, is_own_item(id) ? id : p->id, gSource->values(), out);
        return true;
    }

    if ((id == SYNTHLIB_FRONT_NONE) || (id == SYNTHLIB_FRONT_OWN) || !gSource->has(id)) {
        return false;
    }
    int32_t  shown = gSource->text(id, out->text, sizeof(out->text));

    out->steps = (gSource->steps(id) > 0) ? gSource->steps(id) : 1;
    out->at    = (double)shown / out->steps;
    return true;
}

static double selector_from(const tSynthLibFrontPart * p) {
    return (p->b > 1) ? ((double)p->a - 180.0) : SELECTOR_FROM;
}

static double selector_sweep(const tSynthLibFrontPart * p) {
    return (p->b > 1) ? p->b : SELECTOR_SWEEP;
}

// a selector's places, each turned away from the knob
static void draw_places(const tSynthLibFrontPart * p, double size, tRgb ink) {
    char   text[128];
    char * place = text;
    int    count = 1;

    snprintf(text, sizeof(text), "%s", p->second);

    for (const char * c = text; *c != '\0'; c++) {
        count += (*c == '\n');
    }

    for (int k = 0; k < count; k++) {
        char * end   = strchr(place, '\n');
        double angle = (selector_from(p) + ((selector_sweep(p) * k) / ((count > 1) ? (count - 1) : 1))) * M_PI / 180.0;
        double r     = (size / 2.0) + PLACE_GAP;
        double lines = 1.0;

        if (end != NULL) {
            *end = '\0';
        }

        for (char * c = place; *c != '\0'; c++) {
            if (*c == '|') {
                *c     = '\n';
                lines += 1.0;
            }
        }

        draw_lines(place, at_x(p->x) + (r * sin(angle)), at_y(p->y) - (r * cos(angle)) - (PLACE_LIFT * pow(cos(angle), 4.0)) - (gPanel->placeH * lines * (0.5 + (0.5 * cos(angle)))),
                   (p->h > 0.0) ? ((p->h / 2.0) - (r * fabs(sin(angle)))) : 0.0, gPanel->placeH, (angle < 0.0) ? 1.0 : 0.0, ink);
        place = (end != NULL) ? (end + 1) : place;
    }
}

// notes §8: a dark body, a bright cap and a pointer from the cap to the edge
static void draw_pointer(double x, double y, double r, double angle, tRgb ink) {
    double dx = sin(angle), dy = -cos(angle);
    tRgb   body = rgb(gPanel->buttonColour);

    disc(x, y + 1.0, r + 0.6, (tRgb)RGB_BLACK);
    disc(x, y, r, between(body, (tRgb)RGB_BLACK, 0.45));
    disc(x, y, r - 1.2, body);
    set_rgb_colour(between(body, (tRgb)RGB_BLACK, 0.55));   // the grip across it
    render_line(mainArea, (tCoord){x - (dx * r * 0.8), y - (dy * r * 0.8)}, (tCoord){x + (dx * r * 0.9), y + (dy * r * 0.9)}, r * 0.62);
    set_rgb_colour(ink);
    render_line(mainArea, (tCoord){x + (dx * r * SELECTOR_CAP), y + (dy * r * SELECTOR_CAP)}, (tCoord){x + (dx * r * 0.97), y + (dy * r * 0.97)}, 1.5);
    disc(x, y, r * SELECTOR_CAP, between(rgb(gPanel->knobColour), (tRgb)RGB_BLACK, 0.35));
    disc(x, y, (r * SELECTOR_CAP) - 0.7, rgb(gPanel->knobColour));
    disc(x - (r * 0.09), y - (r * 0.1), r * 0.2, between(rgb(gPanel->knobColour), (tRgb)RGB_WHITE, 0.45));
}

// notes §8
static void draw_dome(double x, double y, double r, double angle, tRgb ink) {
    double dx = sin(angle), dy = -cos(angle);
    tRgb   body = rgb(gPanel->buttonColour);

    disc(x + (r * 0.05), y + (r * 0.12), r * 1.05, between(body, (tRgb)RGB_BLACK, 0.6));     // its shadow
    disc(x, y, r, between(body, (tRgb)RGB_BLACK, 0.8));
    disc(x, y, r * 0.95, between(body, (tRgb)RGB_WHITE, 0.3));                               // the light along its rim
    disc(x + (r * 0.02), y + (r * 0.05), r * 0.91, between(body, (tRgb)RGB_BLACK, 0.25));

    for (int k = 1; k <= DOME_STEPS; k++) {                                                  // and over the dome
        double part = (double)k / DOME_STEPS;

        disc(x - (r * 0.12 * part), y - (r * 0.14 * part), r * (0.88 - (0.62 * part)), between(body, (tRgb)RGB_WHITE, 0.13 * part));
    }

    for (int k = 0; k < DOME_DOTS; k++) {
        double out = r * (0.36 + (0.2 * k));

        disc(x + (dx * out), y + (dy * out), r * 0.075, ink);
    }
}

// ---- Chrome, lines and sliders - notes §15 ---------------------------------------------------------------------

static void ticks(double x, double y, double r, double length, uint32_t count, tRgb ink) {
    set_rgb_colour(ink);

    for (uint32_t k = 0; k < count; k++) {
        double angle = (KNOB_FROM + (KNOB_TRAVEL * k / (count - 1))) * M_PI / 180.0;
        double dx = sin(angle), dy = -cos(angle);

        render_line(mainArea, (tCoord){x + (dx * r), y + (dy * r)}, (tCoord){x + (dx * (r + length)), y + (dy * (r + length))}, 0.8);
    }
}

static void draw_well(double x, double y, double r) {
    disc(x, y, r * 1.24, (tRgb){0.42, 0.42, 0.42});
    disc(x, y, r * 1.18, (tRgb){0.06, 0.06, 0.06});
}

static void draw_chrome(double x, double y, double r, double angle) {
    static const tRgb kBright = {0.86, 0.86, 0.87};
    double            dx = sin(angle), dy = -cos(angle), top = y - (r * 0.1);

    draw_well(x, y, r);
    disc(x, y, r, between(kBright, (tRgb)RGB_BLACK, 0.55));

    for (int k = 0; k < FLUTES; k++) {   // turning with it, lit from above
        double a = angle + (2.0 * M_PI * k / FLUTES), light = 0.5 - (0.4 * cos(a));

        set_rgb_colour(between(kBright, (tRgb)RGB_BLACK, 0.15 + (0.45 * light)));
        render_line(mainArea, (tCoord){x + (sin(a) * r * 0.6), y - (cos(a) * r * 0.6)}, (tCoord){x + (sin(a) * r * 0.97), y - (cos(a) * r * 0.97)}, r * 0.08);
    }

    disc(x, top, r * 0.74, between(kBright, (tRgb)RGB_BLACK, 0.3));
    disc(x, top - (r * 0.03), r * 0.71, kBright);
    disc(x - (r * 0.12), top - (r * 0.16), r * 0.42, between(kBright, (tRgb)RGB_WHITE, 0.6));
    set_rgb_colour((tRgb)RGB_BLACK);
    render_line(mainArea, (tCoord){x + (dx * r * 0.34), top + (dy * r * 0.34)}, (tCoord){x + (dx * r * 0.72), top + (dy * r * 0.72)}, fmax(1.0, r * 0.13));
}

static void draw_bar(double x, double y, double r, double angle) {   // a chrome selector's
    static const tRgb kBright = {0.86, 0.86, 0.87};
    double            dx = sin(angle), dy = -cos(angle);
    tCoord            tail = {x - (dx * r * 0.94), y - (dy * r * 0.94)}, tip = {x + (dx * r * 0.94), y + (dy * r * 0.94)};

    draw_well(x, y, r);
    disc(x, y, r, between(kBright, (tRgb)RGB_BLACK, 0.4));
    disc(x, y - (r * 0.05), r * 0.93, between(kBright, (tRgb)RGB_BLACK, 0.18));
    set_rgb_colour(between(kBright, (tRgb)RGB_BLACK, 0.6));
    render_line(mainArea, tail, tip, r * 0.86);
    set_rgb_colour(between(kBright, (tRgb)RGB_WHITE, 0.45));
    render_line(mainArea, tail, tip, r * 0.68);
    set_rgb_colour((tRgb)RGB_BLACK);
    render_line(mainArea, (tCoord){x + (dx * r * 0.4), y + (dy * r * 0.4)}, tip, r * 0.13);
}

static void draw_black(double x, double y, double r, double angle, tRgb line) {
    tRgb   body = (gPanel->knobColour != 0) ? rgb(gPanel->knobColour) : (tRgb){
        0.11, 0.11, 0.12
    };
    double dx = sin(angle), dy = -cos(angle);

    disc(x + (r * 0.06), y + (r * 0.14), r * 1.05, (tRgb){0.05, 0.05, 0.05});
    disc(x, y, r, between(body, (tRgb)RGB_WHITE, 0.16));
    disc(x, y, r * 0.95, body);
    disc(x, y - (r * 0.04), r * 0.72, between(body, (tRgb)RGB_WHITE, 0.12));
    disc(x, y, r * 0.66, between(body, (tRgb)RGB_WHITE, 0.05));
    set_rgb_colour(line);
    render_line(mainArea, (tCoord){x + (dx * r * 0.42), y + (dy * r * 0.42)}, (tCoord){x + (dx * r * 0.94), y + (dy * r * 0.94)}, fmax(1.0, r * 0.13));
}

static bool slides_across(const tSynthLibFrontPart * p) {
    return p->w > p->h;
}

static double slider_cap(const tSynthLibFrontPart * p) {
    return slides_across(p) ? (p->h * 0.9) : fmin(p->h * SLIDER_PART, p->w * SLIDER_SHAPE);
}

static double slider_travel(const tSynthLibFrontPart * p) {
    return fmax(p->w, p->h) - slider_cap(p);
}

static void slab(double x, double y, double w, double h, tRgb c);

static void draw_travel(void * user, const tSynthLibFrontPart * p) {
    tSynthLibFrontOwn state;
    bool              works = knob_state(user, p, &state);
    tRectangle        r     = around(p, p->w, p->h);
    double            cap = slider_cap(p), run = slider_travel(p) * ((p->b == 2) ? (1.0 - state.at) : state.at);
    tRgb              line  = works ? rgb((p->fill != 0) ? p->fill : gPanel->litColour) : rgb(gPanel->dimInk);

    if (slides_across(p)) {   // a slide switch: a round knob in its slot
        double cy = r.coord.y + (r.size.h / 2.0), end = r.size.h / 2.0;

        disc(r.coord.x + end, cy, end, (tRgb){0.04, 0.04, 0.04});
        disc(r.coord.x + r.size.w - end, cy, end, (tRgb){0.04, 0.04, 0.04});
        slab(r.coord.x + end, r.coord.y, r.size.w - (2.0 * end), r.size.h, (tRgb){0.04, 0.04, 0.04});
        disc(r.coord.x + (cap / 2.0) + run + (r.size.h * 0.05), cy, cap * 0.44, between(line, (tRgb)RGB_BLACK, 0.45));
        disc(r.coord.x + (cap / 2.0) + run + (r.size.h * 0.05) - 0.3, cy - 0.4, cap * 0.33, line);
        return;
    }
    double            x = r.coord.x, y = r.coord.y + slider_travel(p) - run, mid = y + (cap / 2.0);

    for (int k = 0; (p->a != 0) && (k < TICKS); k++) {
        double ty = r.coord.y + (cap / 2.0) + (slider_travel(p) * k / (TICKS - 1)), length = r.size.w * 0.5;

        for (int side = 0; side < 2; side++) {
            if ((p->a & (1u << side)) != 0) {
                slab((side == 0) ? (x - length) : (x + r.size.w), ty - 0.3, length, 0.6, rgb(p->ink));
            }
        }
    }

    slab(x + (r.size.w * 0.36), r.coord.y, r.size.w * 0.28, r.size.h, (tRgb){0.03, 0.03, 0.03});
    slab(x + 0.8, y + 1.0, r.size.w, cap, (tRgb){0.05, 0.05, 0.05});
    slab(x, y, r.size.w, cap, (tRgb){0.13, 0.13, 0.14});
    slab(x + 0.5, y + 0.5, r.size.w - 1.0, cap * 0.16, (tRgb){0.30, 0.30, 0.31});            // lit at its top, dished to its line
    slab(x + 0.5, y + (cap * 0.24), r.size.w - 1.0, cap * 0.26, (tRgb){0.07, 0.07, 0.08});
    slab(x + 0.5, mid, r.size.w - 1.0, cap * 0.26, (tRgb){0.22, 0.22, 0.23});
    slab(x, mid - 0.65, r.size.w, 1.3, line);
}

static void draw_metal_button(const tSynthLibFrontPart * p, double depth) {
    double w = button_w(p), h = button_h(p);
    double x = at_x(p->x) - (w / 2.0), y = at_y(p->y) - (h / 2.0);
    tRgb   face = between(rgb((p->fill != 0) ? p->fill : gPanel->buttonColour), (tRgb)RGB_BLACK, SUNK_DARKER * depth);
    double sunk = CAP_SUNK * depth, edge = fmax(0.7, fmin(w, h) * 0.09);

    slab(x - 0.7, y - 0.7, w + 1.4, h + 1.8, (tRgb){0.05, 0.05, 0.05});
    slab(x, y + sunk, w, h, between(face, (tRgb)RGB_BLACK, 0.42));
    slab(x, y + sunk, w - (edge * 0.8), h - edge, between(face, (tRgb)RGB_WHITE, 0.55 * (1.0 - (0.6 * depth))));
    slab(x + (edge * 0.8), y + sunk + edge, w - (1.6 * edge), h - (2.0 * edge), face);
}

// the value of what is held, or was a moment ago
static void draw_tag(void * user) {
    tSynthLibFrontOwn          state;
    const tSynthLibFrontPart * p    = gTouchedPart;

    if ((p == NULL) || !(gHeld || ((now_s() - gTouchedAt) < TOUCHED_S))) {
        return;
    }

    if (!is_knob(p) || !knob_state(user, p, &state)) {
        snprintf(state.text, sizeof(state.text), "NOT IN THIS PLUG-IN");
    }

    if (state.text[0] == '\0') {
        return;
    }
    double                     w    = get_text_width(state.text, TAG_TEXT, eNoCache) + 8.0;
    double                     high = (p->kind == eSynthLibFrontSlider) ? p->h : (is_knob(p) ? (knob_size(p) * 1.24) : button_h(p));
    double                     x = at_x(p->x) - (w / 2.0), y = at_y(p->y) + (high / 2.0) + 1.5; // below, clear of its name

    x = fmax(gPanel->x + 1.0, x);
    slab(x - 0.8, y - 0.8, w + 1.6, TAG_H + 1.6, (tRgb){0.75, 0.75, 0.75});
    slab(x, y, w, TAG_H, (tRgb){0.08, 0.08, 0.09});
    draw_lines(state.text, x + (w / 2.0), y + ((TAG_H - TAG_TEXT) / 2.0), 0.0, TAG_TEXT, 0.5, (tRgb)RGB_WHITE);
}

// notes §8
// notes §21
static void draw_spun(double x, double y, double r, const double * angle) {
    static const tRgb kMetal = {0.74, 0.74, 0.73};

    disc(x + (r * 0.05), y + (r * 0.1), r * 1.1, (tRgb)RGB_BLACK);
    disc(x, y, r, between(kMetal, (tRgb)RGB_BLACK, 0.3));
    disc(x, y, r * 0.95, between(kMetal, (tRgb)RGB_WHITE, 0.3));

    for (int k = 0; k < STEEL_RAYS; k++) {
        double a = 2.0 * M_PI * k / STEEL_RAYS, b = 2.0 * M_PI * (k + 1.3) / STEEL_RAYS, top = r * 0.88;
        double light = pow(fabs(cos((1.5 * a) - 0.5)), 2.0);

        set_rgb_colour(between(between(kMetal, (tRgb)RGB_BLACK, 0.16), (tRgb)RGB_WHITE, 0.75 * light));
        render_triangle(mainArea, (tTriangle){{x, y}, {top * sin(a), -top * cos(a)}, {top * sin(b), -top * cos(b)}});
    }

    if (angle != NULL) {
        double dx = sin(*angle), dy = -cos(*angle);

        set_rgb_colour((tRgb){0.07, 0.07, 0.08});
        render_line(mainArea, (tCoord){x + (dx * r * 0.42), y + (dy * r * 0.42)}, (tCoord){x + (dx * r * 0.97), y + (dy * r * 0.97)}, fmax(1.0, r * 0.12));
    }
}

static void draw_selector(void * user, const tSynthLibFrontPart * p) {
    tSynthLibFrontOwn state;
    double            size  = knob_size(p);
    double            r     = size / 2.0;
    double            x = at_x(p->x), y = at_y(p->y);
    bool              works = knob_state(user, p, &state);
    double            angle = (selector_from(p) + (selector_sweep(p) * state.at)) * M_PI / 180.0;
    tRgb              ink   = works ? rgb(p->ink) : rgb(gPanel->dimInk);

    if (gPanel->knobStyle == eSynthLibFrontKnobsChrome) {
        draw_bar(x, y, r, angle);
    } else if (gPanel->knobStyle == eSynthLibFrontKnobsLine) {
        draw_black(x, y, r, angle, rgb((p->fill != 0) ? p->fill : gPanel->litColour));
    } else if (gPanel->knobStyle == eSynthLibFrontKnobsSpun) {
        draw_spun(x, y, r, &angle);
    } else {
        draw_pointer(x, y, r, angle, ink);
    }

    if (p->second != NULL) {
        draw_places(p, size, ink);
    }

    if (p->text != NULL) {
        draw_lines(p->text, x, y - r - PLACE_GAP - (2.0 * gPanel->placeH) - gPanel->textH - 0.5, p->h, gPanel->textH, 0.5, ink);
    }
}

// notes §2: the ring of dots is lit up to the value
// notes §11: a black cap, lit from the upper left
static void draw_cap(double x, double y, double r) {
    tRgb body = rgb(gPanel->knobColour);

    disc(x + (r * 0.1), y + (r * 0.16), r * 1.06, between(body, (tRgb)RGB_BLACK, 0.65));
    disc(x, y, r, between(body, (tRgb)RGB_BLACK, 0.55));
    disc(x - (r * 0.03), y - (r * 0.04), r * 0.95, between(body, (tRgb)RGB_WHITE, 0.22));
    disc(x, y, r * 0.88, body);

    for (int k = 1; k <= DOME_STEPS; k++) {
        double part = (double)k / DOME_STEPS;

        disc(x - (r * 0.16 * part), y - (r * 0.18 * part), r * (0.74 - (0.5 * part)), between(body, (tRgb)RGB_WHITE, 0.16 * part));
    }
}

static void draw_led_knob(void * user, const tSynthLibFrontPart * p, double x, double y, double size, double at, bool works) {
    double r      = size / 2.0;
    double half   = RING_SWEEP / 2.0;
    double lit[2] = {at, 0.0};
    int    count  = -1;

    if (p->a != eSynthLibFrontLedRing) {
        draw_cap(x, y, r);

        if (p->a == eSynthLibFrontLedPot) {
            double angle = (KNOB_FROM + (KNOB_TRAVEL * at)) * M_PI / 180.0;

            set_rgb_colour(works ? rgb(p->ink) : rgb(gPanel->dimInk));
            render_line(mainArea, (tCoord){x + (r * 0.1 * sin(angle)), y - (r * 0.1 * cos(angle))}, (tCoord){x + (r * 0.86 * sin(angle)), y - (r * 0.86 * cos(angle))}, 1.4);
        }
        return;
    }

    // the ring is flat at its foot: the part of a disc, and the triangle under it
    for (int k = 0; k < 2; k++) {
        double edge = r + ((k == 0) ? 0.7 : 0.0);
        double dx = edge * sin(half * M_PI / 180.0), dy = -edge * cos(half * M_PI / 180.0);

        set_rgb_colour((k == 0) ? (tRgb)RGB_BLACK : rgb(gPanel->buttonColour));
        render_circle_part_angle(mainArea, (tCoord){x, y}, edge, 360.0 - half, half, 40);
        render_triangle(mainArea, (tTriangle){{x, y}, {dx, dy}, {-dx, dy}});
    }

    if (p->second != NULL) {   // its scale
        char   text[96];
        int    places = 1;

        snprintf(text, sizeof(text), "%s", p->second);

        for (const char * c = text; *c != '\0'; c++) {
            places += (*c == '\n');
        }

        char * place  = text;

        for (int k = 0; k < places; k++) {
            char * end   = strchr(place, '\n');
            double angle = (((RING_SWEEP * k) / ((places > 1) ? (places - 1) : 1)) - half) * M_PI / 180.0;
            double out   = r + SCALE_GAP;
            double up    = out * cos(angle);                 // of its middle; the last ones stand beside the ring's foot
            double tall  = gPanel->placeH * 0.5;

            up   += (up < 0.0) ? (tall * cos(angle) * -2.0) : (tall * cos(angle) * cos(angle));
            double side  = ((sin(angle) < 0.0) ? -1.0 : 1.0) * sqrt(fmax(0.0, (out * out) - (up * up)));
            double lean  = (fabs(sin(angle)) < 0.55) ? 0.5 : 0.0;

            side  = (up > out * 0.9) ? (out * sin(angle)) : side;
            lean  = (up < 0.0) ? 0.0 : lean;
            lean  = (lean == 0.5) ? 0.5 : ((side < 0.0) ? 1.0 : 0.0);

            if (end != NULL) {
                *end = '\0';
            }
            draw_lines(place, x + side, y - up - tall, 0.0, gPanel->placeH, lean, rgb(p->ink));
            place = (end != NULL) ? (end + 1) : place;
        }
    }

    if (gPanel->ring != NULL) {
        count = gPanel->ring(user, p->id, gSource->values(), lit);
    }
    count = (count < 0) ? 1 : count;

    for (int k = 0; k < RING_LEDS; k++) {
        double angle = (((RING_SWEEP * k) / (RING_LEDS - 1)) - half) * M_PI / 180.0;
        bool   here  = works && (((count > 0) && (lround(lit[0] * (RING_LEDS - 1)) == k)) || ((count > 1) && (lround(lit[1] * (RING_LEDS - 1)) == k)));
        tRgb   lamp  = rgb((p->fill != 0) ? p->fill : gPanel->litColour);

        set_rgb_colour(here ? lamp : between(rgb(gPanel->buttonColour), (tRgb)RGB_WHITE, 0.17));
        render_line(mainArea, (tCoord){x + (r * RING_IN * sin(angle)), y - (r * RING_IN * cos(angle))}, (tCoord){x + (r * RING_OUT * sin(angle)), y - (r * RING_OUT * cos(angle))}, r * (here ? 0.19 : 0.15));
    }

    draw_cap(x, y, r * RING_CAP);
}

// notes §12
static void draw_line_cap(double x, double y, double r, double angle, tRgb body, tRgb ink) {
    double dx = sin(angle), dy = -cos(angle);
    double in = r * 0.72;

    disc(x + (r * 0.08), y + (r * 0.16), r * 1.04, between(body, (tRgb)RGB_BLACK, 0.55));     // its shadow
    disc(x, y, r, between(body, (tRgb)RGB_BLACK, 0.62));
    disc(x, y, r * 0.93, between(body, (tRgb)RGB_BLACK, 0.2));                                // the skirt
    disc(x, y, in * 1.06, between(body, (tRgb)RGB_BLACK, 0.45));
    disc(x, y, in, body);
    disc(x - (in * 0.1), y - (in * 0.12), in * 0.8, between(body, (tRgb)RGB_WHITE, 0.3));
    set_rgb_colour(ink);
    render_line(mainArea, (tCoord){x + (dx * r * 0.18), y + (dy * r * 0.18)}, (tCoord){x + (dx * r * 0.9), y + (dy * r * 0.9)}, fmax(1.2, r * 0.17));
}

// notes §13: its scale, 0 to 10
static void draw_knob_figures(double x, double y, double r, tRgb ink) {
    for (int k = 0; k <= 10; k++) {
        double angle = (KNOB_FROM + (KNOB_TRAVEL * k / 10.0)) * M_PI / 180.0;
        double dx = sin(angle), dy = -cos(angle);
        double at = r * FIGURES_AT, h = fmax(2.6, r * FIGURES_H);
        char   figure[4];

        snprintf(figure, sizeof(figure), "%d", k);
        set_rgb_colour(ink);
        render_line(mainArea, (tCoord){x + (dx * r * 1.12), y + (dy * r * 1.12)}, (tCoord){x + (dx * r * 1.46), y + (dy * r * 1.46)}, 0.7);
        draw_lines(figure, x + (dx * at), y + (dy * at) - (h / 2.0), 0.0, h, 0.5, ink);
    }
}

// notes §14: the light on turned metal lies in opposite wedges
static void draw_steel(double x, double y, double r, const double * angle) {
    static const tRgb kSteel = {0.60, 0.60, 0.58};
    double            top    = r * 0.86;

    disc(x + (r * 0.08), y + (r * 0.16), r * 1.02, (tRgb)RGB_BLACK);
    disc(x, y, r, between(kSteel, (tRgb)RGB_BLACK, 0.45));                                  // its side
    disc(x, y - (r * 0.08), r * 0.93, between(kSteel, (tRgb)RGB_WHITE, 0.45));              // the edge of its face
    y -= r * 0.08;

    for (int k = 0; k < STEEL_RAYS; k++) {
        double a = 2.0 * M_PI * k / STEEL_RAYS, b = 2.0 * M_PI * (k + 1.3) / STEEL_RAYS;
        double light = pow(fabs(cos(a - 0.6)), 3.0);

        set_rgb_colour(between(between(kSteel, (tRgb)RGB_BLACK, 0.12), (tRgb)RGB_WHITE, 0.62 * light));
        render_triangle(mainArea, (tTriangle){{x, y}, {top * sin(a), -top * cos(a)}, {top * sin(b), -top * cos(b)}});
    }

    if (angle != NULL) {
        double dx = sin(*angle), dy = -cos(*angle);

        set_rgb_colour((tRgb){0.78, 0.10, 0.08});
        render_line(mainArea, (tCoord){x + (dx * top * 0.4), y + (dy * top * 0.4)}, (tCoord){x + (dx * top * 0.92), y + (dy * top * 0.92)}, r * 0.17);
    }
}

// notes §21
static void draw_lamp_ring(double x, double y, double r, double at, bool works) {
    disc(x, y, r * SPUN_RING, (tRgb){0.02, 0.02, 0.02});

    for (int k = 0; k < SPUN_LAMPS; k++) {
        double place = (double)k / (SPUN_LAMPS - 1);
        double angle = (KNOB_FROM + (KNOB_TRAVEL * place)) * M_PI / 180.0;
        double dx = sin(angle), dy = -cos(angle);

        set_rgb_colour((works && (place <= (at + 0.001))) ? rgb(gPanel->litColour) : (tRgb){0.20, 0.20, 0.21});
        render_line(mainArea, (tCoord){x + (dx * r * 1.28), y + (dy * r * 1.28)}, (tCoord){x + (dx * r * 1.58), y + (dy * r * 1.58)}, fmax(0.7, r * 0.13));
    }
}

static void draw_knob(void * user, const tSynthLibFrontPart * p) {
    double            size  = knob_size(p);
    double            x     = at_x(p->x);
    double            y     = at_y(p->y);
    tSynthLibFrontOwn state;
    bool              works = knob_state(user, p, &state);
    double            at    = state.at;
    tRgb              ink   = rgb(p->ink);
    tRgb              faint = between(ink, rgb(gPanel->buttonColour), 0.6);

    for (int k = 0; (gPanel->knobStyle <= eSynthLibFrontKnobsPointer) && (gPanel->knobLines < 2) && (k < KNOB_DOTS); k++) {
        double place = (double)k / (KNOB_DOTS - 1);
        double angle = (KNOB_FROM + (KNOB_TRAVEL * place)) * M_PI / 180.0;
        double r     = (size / 2.0) + (size * 0.14);

        disc(x + (r * sin(angle)), y - (r * cos(angle)), ((k == 0) || (k == (KNOB_DOTS - 1))) ? (size * 0.046) : (size * 0.032), (works && (place <= (at + 0.001))) ? ink : faint);
    }

    if (gPanel->knobStyle == eSynthLibFrontKnobsPointer) {
        if (gPanel->knobLines > 1) {   // notes §16
            ticks(x, y, size * 0.58, size * 0.24, gPanel->knobLines, works ? ink : rgb(gPanel->dimInk));
        }
        draw_pointer(x, y, size / 2.0, (KNOB_FROM + (KNOB_TRAVEL * at)) * M_PI / 180.0, works ? rgb(p->ink) : rgb(gPanel->dimInk));
    } else if (gPanel->knobStyle == eSynthLibFrontKnobsDome) {
        draw_dome(x, y, size / 2.0, (KNOB_FROM + (KNOB_TRAVEL * at)) * M_PI / 180.0, works ? rgb(p->ink) : rgb(gPanel->dimInk));
    } else if (gPanel->knobStyle == eSynthLibFrontKnobsCap) {
        draw_line_cap(x, y, size / 2.0, (KNOB_FROM + (KNOB_TRAVEL * at)) * M_PI / 180.0, rgb((p->fill != 0) ? p->fill : gPanel->knobColour), works ? (tRgb)RGB_WHITE : rgb(gPanel->dimInk));
    } else if (gPanel->knobStyle == eSynthLibFrontKnobsSteel) {
        double angle = (KNOB_FROM + (KNOB_TRAVEL * at)) * M_PI / 180.0;

        draw_steel(x, y, size / 2.0, (p->a == 1) ? &angle : NULL);
    } else if (gPanel->knobStyle == eSynthLibFrontKnobsSpun) {
        double angle = (KNOB_FROM + (KNOB_TRAVEL * at)) * M_PI / 180.0;
        bool   ring  = p->kind == eSynthLibFrontEncoder;

        if (ring) {
            draw_lamp_ring(x, y, size / 2.0, at, works);
        }
        draw_spun(x, y, size / 2.0, (ring || (p->a == 1)) ? NULL : &angle);
    } else if (gPanel->knobStyle == eSynthLibFrontKnobsChrome) {
        ticks(x, y, size * 0.7, size * 0.09, TICKS, ink);
        draw_chrome(x, y, size / 2.0, (KNOB_FROM + (KNOB_TRAVEL * at)) * M_PI / 180.0);
    } else if (gPanel->knobStyle == eSynthLibFrontKnobsLine) {
        if (p->a != 1) {
            ticks(x, y, size * 0.56, size * 0.1, TICKS, ink);
        }
        draw_black(x, y, size / 2.0, (KNOB_FROM + (KNOB_TRAVEL * at)) * M_PI / 180.0, rgb((p->fill != 0) ? p->fill : gPanel->litColour));

        if (p->b == 2) {
            disc(x, y, size * 0.24, between(rgb(p->fill), (tRgb)RGB_BLACK, 0.3));
            disc(x, y - (size * 0.01), size * 0.215, rgb(p->fill));
        }
    } else if (gPanel->knobStyle == eSynthLibFrontKnobsLeds) {
        draw_led_knob(user, p, x, y, size, at, works);
    } else {
        render_dial(mainArea, around(p, size, size), (uint32_t)lround(at * state.steps), (uint32_t)state.steps + 1u, 0, works ? rgb(gPanel->knobColour) : between(rgb(gPanel->knobColour), rgb(gPanel->buttonColour), 0.5));
    }

    if (gPanel->knobFigures) {
        if (p->a != 1) {
            draw_knob_figures(x, y, size / 2.0, ink);
        }
    } else if (!gPanel->legendsAbove) {
        draw_legend(p, (size / 2.0) + 3.0, (p->h > 0.0) ? p->h : (size + 14.0), works || (p->kind == eSynthLibFrontEncoder));
    } else if (p->text != NULL) {
        double lines = 1.0;

        for (const char * c = p->text; *c != '\0'; c++) {
            lines += (*c == '\n') ? LINE_STEP : 0.0;
        }

        draw_lines(p->text, x, y - (size * 0.68) - LEGEND_GAP - (gPanel->textH * lines), p->h, gPanel->textH, 0.5, works ? ink : rgb(gPanel->dimInk));
    }
}

static bool part_lit(void * user, const tSynthLibFrontPart * p) {
    const double * values = gSource->values();

    switch (p->does) {
        case eSynthLibFrontToggle:
            return values[p->a] >= 0.5;

        case eSynthLibFrontSet:
            return gSource->has(p->a) && (lround(values[p->a] * gSource->steps(p->a)) == p->b);

        case eSynthLibFrontSelect:
            return gGroup[p->a] == p->b;

        case eSynthLibFrontNext:
            return (p->b == 2) && (gGroup[p->a] == 1);

        case eSynthLibFrontMenu:
            return synthlib_front_panel_menu_is(p->a);

        case eSynthLibFrontProduct:
            return (gPanel->lit != NULL) && gPanel->lit(user, p->id, gGroup, values);

        default:
            return false;
    }
}

static void draw_led(const tSynthLibFrontPart * p, bool lit) {
    double x = at_x(p->x);
    double y = at_y(p->y);
    double r = ((p->w > 0.0) ? p->w : gPanel->ledSize) / 2.0;
    tRgb   c = rgb((p->fill != 0) ? p->fill : gPanel->litColour);

    if (p->h > 0.0) {   // notes §15: a window
        slab(x - r - 0.6, y - (p->h / 2.0) - 0.6, (2.0 * r) + 1.2, p->h + 1.2, (tRgb)RGB_BLACK);
        slab(x - r, y - (p->h / 2.0), 2.0 * r, p->h, lit ? c : between(c, (tRgb)RGB_BLACK, 0.72));
        return;
    }

    if (lit) {
        disc(x, y, r + 1.6, between(c, (tRgb)RGB_BLACK, 0.55));
    }
    disc(x, y, r + 0.5, (tRgb)RGB_BLACK);
    disc(x, y, r, lit ? c : between(c, (tRgb)RGB_BLACK, 0.72));
}

// notes §5: 0 raised, 1 fully down
static double press_depth(const tSynthLibFrontPart * p) {
    double now = now_s();

    if (p != gDown) {
        return 0.0;
    }

    if (synthlib_button_held(p)) {
        gUpAt = 0.0;
    } else if (gUpAt == 0.0) {
        gUpAt = fmax(now, gDownAt + PRESS_HOLD_S);
    }

    if ((gUpAt == 0.0) || (now < gUpAt)) {
        return fmin(1.0, (now - gDownAt) / PRESS_DOWN_S);
    }
    return fmax(0.0, 1.0 - ((now - gUpAt) / PRESS_UP_S));
}

static void draw_round_button(const tSynthLibFrontPart * p, double depth, bool lit) {
    double x    = at_x(p->x);
    double y    = at_y(p->y);
    double cy   = y + (CAP_SUNK * depth) - (CAP_RAISED * 0.5 * (1.0 - depth));
    double r    = button_w(p) / 2.0;
    double cap  = (r - 0.8) * (1.0 - (0.04 * depth));
    tRgb   face = between(rgb(lit ? gPanel->litColour : gPanel->buttonColour), (tRgb)RGB_BLACK, SUNK_DARKER * depth);

    if (lit) {
        disc(x, y, r + 2.0, between(rgb(gPanel->litColour), rgb(gPanel->buttonColour), 0.55));
    }
    disc(x, y, r + 0.4, (tRgb)RGB_BLACK);
    disc(x, y + 0.6, r - 0.6, between(face, (tRgb)RGB_BLACK, 0.65));   // the cap's side
    disc(x, cy, cap, face);
    disc(x - (r * 0.16), cy - (r * 0.20), r * 0.48, between(face, (tRgb)RGB_WHITE, 0.24 * (1.0 - (0.7 * depth))));
}

static void draw_square_button(const tSynthLibFrontPart * p, double depth) {
    double     w    = button_w(p);
    double     h    = gPanel->buttonH;
    tRectangle well = around(p, w + 1.6, h + 2.4);
    tRectangle side = around(p, w, h);
    tRectangle cap  = around(p, w - (0.5 * depth), h - 1.0 - CAP_RAISED);
    tRgb       face = between(rgb(gPanel->buttonColour), (tRgb)RGB_BLACK, SUNK_DARKER * depth);
    tRgb       dark = between(face, (tRgb)RGB_BLACK, 0.6);

    cap.coord.y += (CAP_SUNK * depth) - (CAP_RAISED * (1.0 - depth));
    render_panel_overlay(mainArea, well, (tRgba){0.0, 0.0, 0.0, 1.0});
    render_panel_overlay(mainArea, side, (tRgba){dark.red, dark.green, dark.blue, 1.0});

    if (depth > 0.5) {
        draw_button_next_pressed();
    }
    draw_button_face(mainArea, cap, face);
}

static tRectangle switch_area(const tSynthLibFrontPart * p, double more) {
    return around(p, p->w + more, p->h + more);
}

// notes §8: one half stands proud and catches the light, the other is pressed in
static void draw_switch(void * user, const tSynthLibFrontPart * p) {
    bool       lit   = part_lit(user, p);
    bool       first = lit == (p->b == 1);                // the left or top end is the one pressed in
    bool       wide  = p->w > p->h;
    bool       works = p->does != eSynthLibFrontNothing;
    double     depth = press_depth(p);
    tRgb       face  = rgb((p->fill != 0) ? p->fill : gPanel->switchColour);
    tRectangle half[2];
    double     more  = (first ? 1.0 : -1.0) * 0.12 * (1.0 - depth); // the raised half shows more of its side

    if (!works) {
        face = between(face, rgb(gPanel->buttonColour), 0.55);
    }
    half[0] = switch_area(p, -2.0 * ROCKER_EDGE);
    half[1] = half[0];

    if (wide) {
        half[0].size.w  *= 0.5 - more;
        half[1].coord.x += half[0].size.w;
        half[1].size.w  -= half[0].size.w;
    } else {
        half[0].size.h  *= 0.5 - more;
        half[1].coord.y += half[0].size.h;
        half[1].size.h  -= half[0].size.h;
    }
    render_panel_overlay(mainArea, switch_area(p, 1.0), (tRgba){0.0, 0.0, 0.0, 1.0});

    for (int k = 0; k < 2; k++) {
        bool       in = (k == 0) == first;
        tRgb       c  = in ? between(face, (tRgb)RGB_BLACK, 0.5 - (0.2 * depth)) : between(face, (tRgb)RGB_WHITE, 0.14 * (1.0 - depth));
        tRectangle r  = half[k];

        render_panel_overlay(mainArea, r, (tRgba){c.red, c.green, c.blue, 1.0});

        if (!in) {   // the lip at the raised end
            tRgb lip = between(face, (tRgb)RGB_WHITE, 0.42 * (1.0 - depth));

            if (wide) {
                r.coord.x += (k == 1) ? (r.size.w - 1.4) : 0.0;
                r.size.w   = 1.4;
            } else {
                r.coord.y += (k == 1) ? (r.size.h - 1.4) : 0.0;
                r.size.h   = 1.4;
            }
            render_panel_overlay(mainArea, r, (tRgba){lip.red, lip.green, lip.blue, 1.0});
        }
    }
}

// ---- Wheels, pads and keys - notes §9 -----------------------------------------------------------------------

static void slab(double x, double y, double w, double h, tRgb c) {
    set_rgb_colour(c);
    render_rectangle(mainArea, (tRectangle){{x, y}, {w, h}});
}

// notes §11
static void draw_round(const tSynthLibFrontPart * p) {
    tRectangle r     = area_of(p);
    double     round = p->b * gPanel->scaleX;
    double     first = (p->a > 0) ? (p->a * gPanel->scaleX) : round;
    double     x = r.coord.x, y = r.coord.y, w = r.size.w, h = r.size.h;
    double     most  = fmax(round, first);

    set_rgb_colour(rgb(p->fill));
    render_circle_part_angle(mainArea, (tCoord){x + first, y + first}, first, 270.0, 360.0, 16);
    render_circle_part_angle(mainArea, (tCoord){x + w - round, y + round}, round, 0.0, 90.0, 12);
    render_circle_part_angle(mainArea, (tCoord){x + w - round, y + h - round}, round, 90.0, 180.0, 12);
    render_circle_part_angle(mainArea, (tCoord){x + round, y + h - round}, round, 180.0, 270.0, 12);
    render_rectangle(mainArea, (tRectangle){{x + first, y}, {w - first - round, most}});
    render_rectangle(mainArea, (tRectangle){{x, y + first}, {first, most - first}});
    render_rectangle(mainArea, (tRectangle){{x + w - round, y + round}, {round, most - round}});
    render_rectangle(mainArea, (tRectangle){{x, y + most}, {w, h - most - round}});
    render_rectangle(mainArea, (tRectangle){{x + round, y + h - round}, {w - (2.0 * round), round}});
}

static void draw_stroke(const tSynthLibFrontPart * p) {
    tRectangle r    = around(p, p->w, p->h);
    tCoord     last = {0.0, 0.0};
    bool       down = false;

    set_rgb_colour(rgb(p->ink));

    for (const char * c = p->text; *c != '\0';) {
        if ((*c == ' ') || (c[1] == '\0')) {
            down = false;
            c++;
            continue;
        }
        tCoord to = {r.coord.x + (((c[0] - '0') / 9.0) * r.size.w), r.coord.y + (((c[1] - '0') / 9.0) * r.size.h)};

        if (down) {
            render_line(mainArea, last, to, (p->b > 0) ? p->b : 0.8);
        }
        last = to;
        down = true;
        c   += 2;
    }
}

static void draw_corner(const tSynthLibFrontPart * p) {
    double w = p->w * gPanel->scaleX, h = p->h * gPanel->scaleY;

    set_rgb_colour(rgb(p->fill));
    render_triangle(mainArea, (tTriangle){{at_x(p->x), at_y(p->y)}, {w, h}, {0.0, h}});
}

// a stick in a sideways slot
static void draw_stick(void * user, const tSynthLibFrontPart * p) {
    tRectangle r    = around(p, p->w, p->h);
    double     at = 0.5, y = 0.5;
    double     w    = r.size.w * STICK_WIDTH;
    tRgb       face = rgb(p->fill);

    if (gPanel->spot != NULL) {
        (void)gPanel->spot(user, p->id, gSource->values(), &at, &y);
    }
    slab(r.coord.x, r.coord.y, r.size.w, r.size.h, (tRgb)RGB_BLACK);
    double     x    = r.coord.x + ((r.size.w - w) / 2.0) + ((at - 0.5) * 2.0 * STICK_THROW * r.size.w);

    for (int k = 0; k < WHEEL_SLICES; k++) {   // rounded across
        double part = (k + 0.5) / WHEEL_SLICES;

        slab(x + (w * k / WHEEL_SLICES), r.coord.y + 0.8, (w / WHEEL_SLICES) + 0.3, r.size.h - 1.6, between(between(face, (tRgb)RGB_BLACK, 0.45), between(face, (tRgb)RGB_WHITE, 0.25), sin(M_PI * part)));
    }
}

static void draw_arrow(const tSynthLibFrontPart * p, bool lit) {
    double w    = ((p->w > 0.0) ? p->w : gPanel->ledSize) * ((p->b < 0) ? -1.0 : 1.0);
    double x = at_x(p->x), y = at_y(p->y);
    double half = fabs(w) * 0.62;

    set_rgb_colour(lit ? rgb((p->fill != 0) ? p->fill : gPanel->litColour) : between(rgb(gPanel->buttonColour), (tRgb)RGB_WHITE, 0.17));

    if ((p->b == 2) || (p->b == -2)) {
        if (!lit) {
            set_rgb_colour(between(rgb(p->fill), (tRgb)RGB_BLACK, 0.72));   // as an LED's
        }
        render_triangle(mainArea, (tTriangle){{x - half, y - (w / 2.0)}, {fabs(w) * 1.24, 0.0}, {half, w}});
        return;
    }
    render_triangle(mainArea, (tTriangle){{x - (w / 2.0), y - half}, {0.0, fabs(w) * 1.24}, {w, half}});
}

// one figure of seven segments, from its top left
static void draw_figure(char c, double x, double y, double w, double h, double slant, tRgb on, tRgb off) {
    static const char    kShapes[]   = "0123456789-kLHo PAEFnrtbCdUSG";
    static const uint8_t kLit[]      = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x40, 0x75, 0x38, 0x76, 0x5C, 0x00, 0x73, 0x77, 0x79, 0x71, 0x54, 0x50, 0x78, 0x7C, 0x39, 0x5E, 0x3E, 0x6D, 0x3D};
    static const double  kEnds[7][4] = {{0, 0, 1, 0}, {1, 0, 1, 1}, {1, 1, 1, 2}, {0, 2, 1, 2}, {0, 1, 0, 2}, {0, 0, 0, 1}, {0, 1, 1, 1}};
    const char *         at          = strchr(kShapes, c);
    uint8_t              lit         = ((at != NULL) && (c != '\0')) ? kLit[at - kShapes] : 0;

    for (int pass = 0; pass < 2; pass++) {   // the lit ones over the dark
        for (int k = 0; k < 7; k++) {
            const double * e  = kEnds[k];
            bool           is = (lit & (1u << k)) != 0;
            double         gapX = (e[0] != e[2]) ? (w * 0.12) : 0.0, gapY = (e[1] != e[3]) ? (h * 0.05) : 0.0;
            double         y1 = (e[1] * h / 2.0) + gapY, y2 = (e[3] * h / 2.0) - gapY;

            if (is == (pass == 1)) {
                set_rgb_colour(is ? on : off);
                render_line(mainArea, (tCoord){x + (e[0] * w) + gapX + ((h - y1) * slant), y + y1}, (tCoord){x + (e[2] * w) - gapX + ((h - y2) * slant), y + y2}, w * 0.17);
            }
        }
    }
}

static void draw_digits(void * user, const tSynthLibFrontPart * p) {
    tRectangle   r        = area_of(p);
    uint32_t     cells    = (p->a > 0) ? p->a : 1;
    double       cw       = r.size.w / cells;
    double       h        = r.size.h * 0.68;
    double       y        = r.coord.y + (r.size.h * 0.16);
    tRgb         off      = between(rgb(p->fill), rgb(p->ink), 0.12);
    char         text[24] = "";
    const char * c        = text;
    uint32_t     used     = 0;

    if (gPanel->digits != NULL) {
        gPanel->digits(user, p->id, gSource->values(), text, sizeof(text));
    }

    for (const char * k = text; *k != '\0'; k++) {
        used += (*k != '.');
    }

    render_panel_overlay(mainArea, r, rgba(p->fill));

    for (uint32_t k = 0; k < cells; k++) {   // set to the right
        double x     = r.coord.x + (cw * k) + (cw * 0.2);
        char   shape = ' ';

        if (((k + used) >= cells) && (*c != '\0')) {
            shape = *c++;
        }
        draw_figure(shape, x, y, cw * 0.5, h, DIGIT_SLANT, rgb(p->ink), off);

        if (*c == '.') {
            disc(x + (cw * 0.62), y + h, cw * 0.07, rgb(p->ink));
            c++;
        }
    }
}

static void draw_wheel(void * user, const tSynthLibFrontPart * p) {
    tRectangle r     = around(p, p->w, p->h);
    double     cy    = r.coord.y + (r.size.h / 2.0);
    double     x = 0.5, at = 0.5;
    tRgb       face  = rgb(p->fill);
    bool       held  = gMoving == p;

    if (gPanel->spot != NULL) {
        (void)gPanel->spot(user, p->id, gSource->values(), &x, &at);
    }
    slab(r.coord.x - 2.0, r.coord.y - 2.0, r.size.w + 4.0, r.size.h + 4.0, (tRgb)RGB_BLACK);

    for (int k = 0; k < WHEEL_SLICES; k++) {   // a barrel lit from above
        double from = -cos(M_PI * k / WHEEL_SLICES), to = -cos(M_PI * (k + 1) / WHEEL_SLICES);
        double turn = M_PI * ((k + 0.5) / WHEEL_SLICES);

        slab(r.coord.x, cy + (from * r.size.h / 2.0), r.size.w, ((to - from) * r.size.h / 2.0) + 0.3, between((tRgb)RGB_BLACK, face, 0.25 + (0.75 * fmax(0.0, sin(turn + 0.25)))));
    }

    double     angle = (0.5 - at) * WHEEL_TURN * M_PI / 180.0;

    if (p->b == 0) {
        for (int k = -WHEEL_RIBS; k <= WHEEL_RIBS; k++) {
            double a = angle + ((M_PI * k) / WHEEL_RIBS);

            if (fabs(a) < (M_PI * 0.47)) {
                slab(r.coord.x, cy + (sin(a) * r.size.h / 2.0) - (0.45 * cos(a)), r.size.w, 0.9 * cos(a), between(face, (tRgb)RGB_BLACK, 0.5));
            }
        }
    }
    // the mark across it, that shows how it stands
    slab(r.coord.x, cy + (sin(angle) * r.size.h / 2.0) - (1.1 * cos(angle)), r.size.w, 2.2 * cos(angle), held ? rgb(gPanel->litColour) : between(face, (tRgb)RGB_WHITE, 0.7));
}

static void draw_fader(void * user, const tSynthLibFrontPart * p) {
    tRectangle r    = around(p, p->w, p->h);
    double     cap  = r.size.h * SLIDER_CAP;
    double     x = 0.5, at = 0.5;
    tRgb       face = rgb(p->fill);

    if (gPanel->spot != NULL) {
        (void)gPanel->spot(user, p->id, gSource->values(), &x, &at);
    }
    double     y    = r.coord.y + ((1.0 - at) * (r.size.h - cap));

    slab(r.coord.x + (r.size.w * 0.4), r.coord.y, r.size.w * 0.2, r.size.h, (tRgb)RGB_BLACK);

    for (int k = 0; k <= 10; k++) {
        double ty = r.coord.y + (cap / 2.0) + ((r.size.h - cap) * k / 10.0);

        slab(r.coord.x + (r.size.w * 0.1), ty - 0.3, r.size.w * 0.2, 0.6, rgb(p->ink));
        slab(r.coord.x + (r.size.w * 0.7), ty - 0.3, r.size.w * 0.2, 0.6, rgb(p->ink));
    }

    slab(r.coord.x + 0.8, y + 1.2, r.size.w, cap, between(face, (tRgb)RGB_BLACK, 0.7));
    slab(r.coord.x, y, r.size.w, cap, between(face, (tRgb)RGB_BLACK, 0.35));
    slab(r.coord.x + 0.6, y + 0.6, r.size.w - 1.2, (cap / 2.0) - 0.6, between(face, (tRgb)RGB_WHITE, 0.25));
    slab(r.coord.x, y + (cap / 2.0) - 0.5, r.size.w, 1.0, (gMoving == p) ? rgb(gPanel->litColour) : (tRgb)RGB_BLACK);
}

static void draw_pad(void * user, const tSynthLibFrontPart * p) {
    tRectangle r    = area_of(p);
    double     x = 0.5, y = 0.5;
    double     size = fmin(6.0, (fmin(r.size.w, r.size.h) * 0.5) - 1.0);

    slab(r.coord.x - 1.0, r.coord.y - 1.0, r.size.w + 2.0, r.size.h + 2.0, (tRgb)RGB_BLACK);
    slab(r.coord.x, r.coord.y, r.size.w, r.size.h, between(rgb(p->fill), rgb(gPanel->glowColour), (gPanel->glow != NULL) ? gPanel->glow(user, p->id, gSource->values()) : 0.0));

    if ((gPanel->spot == NULL) || !gPanel->spot(user, p->id, gSource->values(), &x, &y)) {
        return;
    }
    x = r.coord.x + size + (x * (r.size.w - (2.0 * size)));
    y = r.coord.y + size + ((1.0 - y) * (r.size.h - (2.0 * size)));
    disc(x, y, size, between(rgb(p->fill), rgb(p->ink), (gMoving == p) ? 0.9 : 0.45));
    disc(x, y, size * 0.35, rgb(p->ink));
}

static bool is_black(int note) {
    int in = note % 12;

    return (in == 1) || (in == 3) || (in == 6) || (in == 8) || (in == 10);
}

// a key's rectangle, and how many white ones the keyboard has before it
static tRectangle key_area(const tSynthLibFrontPart * p, int note) {
    tRectangle r     = area_of(p);
    double     w     = r.size.w / p->b;
    int        white = 0;

    for (int n = (int)p->a; n < note; n++) {
        white += !is_black(n);
    }

    if (is_black(note)) {
        return (tRectangle){{
                                r.coord.x + (w * (white - (BLACK_WIDTH / 2.0))), r.coord.y
                            }, {
                                w * BLACK_WIDTH, r.size.h * BLACK_LENGTH
                            }
        };
    }
    return (tRectangle){{
                            r.coord.x + (w * white), r.coord.y
                        }, {
                            w, r.size.h
                        }
    };
}

static int last_key(const tSynthLibFrontPart * p) {
    int note = (int)p->a - 1;

    for (int32_t white = 0; white < p->b;) {
        note++;
        white += !is_black(note);
    }

    return note;
}

static int key_at(const tSynthLibFrontPart * p, tCoord at) {
    for (int black = 1; black >= 0; black--) {
        for (int n = (int)p->a; n <= last_key(p); n++) {
            if ((is_black(n) == (black == 1)) && within_rectangle(at, key_area(p, n))) {
                return n;
            }
        }
    }

    return -1;
}

static void draw_keys(const tSynthLibFrontPart * p) {
    tRectangle all = area_of(p);

    slab(all.coord.x - 1.0, all.coord.y - 1.0, all.size.w + 2.0, all.size.h + 2.0, (tRgb)RGB_BLACK);

    for (int black = 0; black < 2; black++) {
        for (int n = (int)p->a; n <= last_key(p); n++) {
            tRectangle r    = key_area(p, n);
            bool       down = (gMoving == p) && (n == gKey);

            if (is_black(n) != (black == 1)) {
                continue;
            }

            if (black == 0) {
                double front = down ? 0.8 : 2.4;    // less of its face is seen once it is down

                slab(r.coord.x + 0.4, r.coord.y, r.size.w - 0.8, r.size.h, down ? (tRgb){0.72, 0.71, 0.68}
                                                                                                           : (tRgb){0.93, 0.92, 0.88});
                slab(r.coord.x + 0.4, r.coord.y + r.size.h - front, r.size.w - 0.8, front, (tRgb){0.62, 0.61, 0.58});
            } else {
                double front = down ? 1.6 : 4.0;

                slab(r.coord.x, r.coord.y, r.size.w, r.size.h, (tRgb){0.05, 0.05, 0.06});
                slab(r.coord.x + 1.2, r.coord.y, r.size.w - 2.4, r.size.h - front, down ? (tRgb){0.10, 0.10, 0.11}
                                                                                                                   : (tRgb){0.20, 0.20, 0.22});
            }
        }
    }
}

static bool is_moved(const tSynthLibFrontPart * p) {
    return (p->kind == eSynthLibFrontWheel) || (p->kind == eSynthLibFrontPad) || (p->kind == eSynthLibFrontKeys);
}

static void play_key(void * user, tCoord at) {
    int note = key_at(gMoving, at);
    int from = gKey;

    if (note == from) {
        return;
    }

    if (note >= 0) {   // before the last is let go, so that a slide is played legato
        tRectangle r = key_area(gMoving, note);

        gKey = note;
        gPanel->key(user, note, KEY_SOFT + ((1.0 - KEY_SOFT) * fmin(1.0, fmax(0.0, (at.y - r.coord.y) / r.size.h))));
    } else {
        gKey = -1;
    }

    if (from >= 0) {
        gPanel->key(user, from, 0.0);
    }
}

static void moved(void * user, tCoord at, tSynthLibFrontPhase phase) {
    tRectangle r;

    if (gMoving->kind == eSynthLibFrontKeys) {
        if (gPanel->key != NULL) {
            play_key(user, at);
        }
        return;
    }

    if (gPanel->move == NULL) {
        return;
    }

    if ((gMoving->kind == eSynthLibFrontWheel) && (gMoving->b == 2)) {
        gPanel->move(user, gMoving->id, fmin(1.0, fmax(0.0, gMoveFrom + ((at.x - gMoveAt.x) / (gMoving->w * 2.0 * STICK_THROW)))), 0.5, phase);
        return;
    }

    if (gMoving->kind == eSynthLibFrontWheel) {
        gPanel->move(user, gMoving->id, 0.5, fmin(1.0, fmax(0.0, gMoveFrom + ((gMoveAt.y - at.y) / gMoving->h))), phase);
        return;
    }
    r = area_of(gMoving);
    gPanel->move(user, gMoving->id, fmin(1.0, fmax(0.0, (at.x - r.coord.x) / r.size.w)), fmin(1.0, fmax(0.0, 1.0 - ((at.y - r.coord.y) / r.size.h))), phase);
}

static bool press_moved(void * user, tCoord at) {
    for (uint32_t i = gPanel->count; i > 0; i--) {   // what is drawn over another is found first
        const tSynthLibFrontPart * p = &gPanel->parts[i - 1];
        double                     x = 0.5;

        if (!is_moved(p) || !within_rectangle(at, (p->kind == eSynthLibFrontWheel) ? around(p, p->w, p->h) : area_of(p))) {
            continue;
        }
        gMoving   = p;
        gMoveAt   = at;
        gMoveFrom = 0.5;
        gKey      = -1;

        if ((p->kind == eSynthLibFrontWheel) && (gPanel->spot != NULL)) {
            (void)gPanel->spot(user, p->id, gSource->values(), &x, &gMoveFrom);
            gMoveFrom = (p->b == 2) ? x : gMoveFrom;
        }
        moved(user, at, eSynthLibFrontDown);
        return true;
    }

    return false;
}

static void slide_from_map(tCoord at);

bool synthlib_front_panel_drags(void) {
    return (gMoving != NULL) || gSliding;
}

void synthlib_front_panel_drag_to(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, tCoord at) {
    gPanel  = panel;
    gSource = source;

    if (gSliding) {
        slide_from_map(at);
    } else if (gMoving != NULL) {
        moved(user, at, eSynthLibFrontMoved);
    }
}

static bool cursor_on(void) {
    return (gPanel->cursorGroup > 0) && (gGroup[gPanel->cursorGroup - 1] != 0);
}

// notes §11: a long cap with round ends, in a square slot
// notes §11: one that stays on is held down, its rim lit
static void draw_slot_button(const tSynthLibFrontPart * p, double depth, bool held) {
    double w = button_w(p), h = button_h(p);
    bool   tall = h > w;
    double r    = (tall ? w : h) * 0.35;
    double x = at_x(p->x), y = at_y(p->y) + (0.25 * depth);
    double run  = ((tall ? h : w) * 0.43) - r;
    double dx = tall ? 0.0 : run, dy = tall ? run : 0.0;
    tRgb   face = rgb((p->fill != 0) ? p->fill : gPanel->buttonColour);
    tRgb   slot = between(face, (tRgb)RGB_BLACK, 0.35);
    tRgb   edge[3];

    edge[0] = between(slot, (tRgb)RGB_BLACK, 0.75);
    edge[1] = held ? rgb(gPanel->litColour) : between(face, (tRgb)RGB_WHITE, 0.6 * (1.0 - depth));
    edge[2] = between(between(face, (tRgb)RGB_WHITE, 0.07), (tRgb)RGB_BLACK, 0.25 * depth);
    render_panel_overlay(mainArea, around(p, w, h), (tRgba){slot.red, slot.green, slot.blue, 1.0});

    for (int k = 0; k < 3; k++) {   // its shadow, its lit edge, its face
        double off  = (k == 0) ? (0.8 * (1.0 - depth)) : ((k == 1) ? (-0.35 * (1.0 - depth)) : 0.0);
        double size = r - ((k == 2) ? (held ? 0.9 : 0.6) : 0.0);

        disc(x + off - dx, y + off - dy, size, edge[k]);
        disc(x + off + dx, y + off + dy, size, edge[k]);
        slab(x + off - dx - (tall ? size : 0.0), y + off - dy - (tall ? 0.0 : size), (2.0 * dx) + (tall ? (2.0 * size) : 0.0), (2.0 * dy) + (tall ? 0.0 : (2.0 * size)), edge[k]);
    }
}

// notes §13: a square cap with a round dish, its figure going down with it
static void draw_dish_button(const tSynthLibFrontPart * p, double depth) {
    double w = button_w(p) * (1.0 - (0.025 * depth)), h = gPanel->buttonH * (1.0 - (0.025 * depth));
    double x = at_x(p->x), y = at_y(p->y) + (CAP_SUNK * depth);
    tRgb   face = between(rgb((p->fill != 0) ? p->fill : gPanel->buttonColour), (tRgb)RGB_BLACK, SUNK_DARKER * depth);
    double in = w * 0.86, high = h * 0.86;

    slab(x - (w / 2.0), y - (h / 2.0), w, h, between(face, (tRgb)RGB_BLACK, 0.32));           // its sides
    slab(x - (in / 2.0), y - (h / 2.0), in, high * 0.5, between(face, (tRgb)RGB_WHITE, 0.45));
    slab(x - (in / 2.0), y - (high / 2.0), in, high, face);
    disc(x, y, in * 0.43, between(face, (tRgb)RGB_BLACK, 0.17));
    disc(x + (in * 0.015), y + (in * 0.03), in * 0.405, between(face, (tRgb)RGB_WHITE, 0.12 * (1.0 - depth)));

    if (p->second != NULL) {
        draw_lines(p->second, x, y - (h * 0.22), 0.0, h * 0.44, 0.5, rgb(p->ink));
    }
}

// notes §17
static void soft(double x, double y, double w, double h, double r, tRgb c) {   // from its middle
    slab(x - (w / 2.0) + r, y - (h / 2.0), w - (2.0 * r), h, c);
    slab(x - (w / 2.0), y - (h / 2.0) + r, w, h - (2.0 * r), c);

    for (int k = 0; k < 4; k++) {
        disc(x + (((k & 1) ? 0.5 : -0.5) * w) + ((k & 1) ? -r : r), y + (((k & 2) ? 0.5 : -0.5) * h) + ((k & 2) ? -r : r), r, c);
    }
}

static void draw_cap_button(const tSynthLibFrontPart * p, double depth, bool on) {
    double w = button_w(p), h = button_h(p), r = fmin(w, h) * 0.16;
    double x = at_x(p->x), y = at_y(p->y);
    bool   works = p->does != eSynthLibFrontNothing;
    tRgb   face  = between(rgb((p->fill != 0) ? p->fill : gPanel->buttonColour), (tRgb)RGB_BLACK, 0.18 * depth);
    tRgb   glow  = rgb(gPanel->litColour);

    soft(x, y, w + 1.6, h + 1.6, r + 0.8, between(face, (tRgb)RGB_BLACK, 0.6));
    y += 0.5 * depth;
    soft(x, y, w, h, r, on ? between(face, glow, 0.75) : between(face, (tRgb)RGB_WHITE, 0.16 * (1.0 - depth)));
    soft(x, y, w - 1.6, h - 1.6, r - 0.4, on ? between(face, glow, 0.20) : face);

    if (p->second != NULL) {
        double th = fmin(fmax(gPanel->textH * 1.15, h * 0.28), h * 0.55);

        double more = (strchr(p->second, '\n') != NULL) ? (th * LINE_STEP / 2.0) : 0.0;   // two lines

        draw_lines(p->second, x, y - (th / 2.0) - more, w * 0.86, th, 0.5, on ? between(glow, (tRgb)RGB_WHITE, 0.35) : (works ? rgb(p->ink) : rgb(gPanel->dimInk)));
    }

    if (p->text != NULL) {
        draw_lines(p->text, x, at_y(p->y) + (h / 2.0) + LEGEND_GAP, w + 9.0, gPanel->textH, 0.5, rgb(works ? gPanel->shiftInk : gPanel->dimInk));
    }
}

// notes §14
static void ellipse(double x, double y, double rx, double ry, tRgb c) {
    int rows = (int)ceil(ry * 4.0);

    for (int k = 0; k < rows; k++) {
        double at   = (((k + 0.5) / rows) * 2.0) - 1.0;
        double half = rx * sqrt(1.0 - (at * at));

        slab(x - half, y + (at * ry) - (ry / rows), 2.0 * half, (2.0 * ry / rows) + 0.05, c);
    }
}

static void draw_oval_button(const tSynthLibFrontPart * p, double depth) {
    double rx = button_w(p) / 2.0, ry = gPanel->buttonH / 2.0;
    double x = at_x(p->x), y = at_y(p->y) + (CAP_SUNK * depth);
    tRgb   face = between(rgb(gPanel->buttonColour), (tRgb)RGB_BLACK, SUNK_DARKER * depth);

    ellipse(x, at_y(p->y), rx + 0.7, ry + 0.7, (tRgb)RGB_BLACK);
    ellipse(x, y, rx, ry, between(face, (tRgb)RGB_WHITE, 0.32 * (1.0 - (0.7 * depth))));     // the light along its rim
    ellipse(x, y + 0.35, rx - 0.5, ry - 0.45, face);
    ellipse(x - (rx * 0.1), y - (ry * 0.28), rx * 0.62, ry * 0.36, between(face, (tRgb)RGB_WHITE, 0.16 * (1.0 - (0.7 * depth))));
}

static void draw_push_button(void * user, const tSynthLibFrontPart * p) {
    double depth = press_depth(p);

    if (gPanel->ovalButtons) {
        draw_oval_button(p, ((p->does == eSynthLibFrontProduct) && part_lit(user, p)) ? 1.0 : depth);
        return;
    }

    if (gPanel->metalButtons) {
        draw_metal_button(p, depth);
        return;
    }

    if (gPanel->dishButtons) {
        draw_dish_button(p, depth);
        return;
    }

    if (gPanel->capButtons) {
        draw_cap_button(p, depth, part_lit(user, p));
        return;
    }

    if (gPanel->slotButtons) {
        bool held = (p->does == eSynthLibFrontProduct) && part_lit(user, p);

        draw_slot_button(p, held ? 1.0 : depth, held);
        return;
    }

    if (gPanel->roundButtons) {
        draw_round_button(p, depth, part_lit(user, p));
    } else {
        draw_square_button(p, depth);
    }
    draw_legend(p, gPanel->buttonH / 2.0, (p->h > 0.0) ? p->h : ((gPanel->buttonLegendW > 0.0) ? gPanel->buttonLegendW : (button_w(p) + 9.0)), p->does != eSynthLibFrontNothing);
}

static double display_pad(void) {
    return (gPanel->displayPad > 0.0) ? gPanel->displayPad : DISPLAY_PAD;
}

// notes §10
static bool place_used(uint32_t place) {
    const tSynthLibFrontItem * item = item_at(place);

    return (item != NULL) && (item->paramId != SYNTHLIB_FRONT_NONE) && gSource->has(item->paramId);
}

static void draw_two_lines(void * user, tRectangle r) {
    double                     x     = r.coord.x + display_pad();
    double                     w     = r.size.w - (2.0 * display_pad());
    double                     h     = r.size.h * 0.34;
    double                     top   = r.coord.y + (r.size.h * 0.11);
    double                     low   = r.coord.y + (r.size.h * 0.55);
    double                     cw    = w / values_a_page();
    tRgb                       ink   = rgb(gPanel->displayInk);
    const tSynthLibFrontItem * first = item_at(0);
    char                       label[64], value[64], cell[132];
    double                     at;

    if (!synthlib_front_panel_menu_open()) {
        value[0] = '\0';
        cell[0]  = '\0';

        if (gPanel->rest != NULL) {
            gPanel->rest(user, cell, value, sizeof(value));
        }
        draw_lines(cell, x, top, w, h, 0.0, ink);

        if (value[0] != '\0') {
            draw_lines(value, x, low, w, h, 0.0, ink);
            return;
        }

        for (uint32_t k = 0; (gPanel->bar != NULL) && (k < values_a_page()); k++) {
            double     cx  = x + (cw * k);

            label[0] = '\0';

            if (!gPanel->bar(user, k, gSource->values(), label, sizeof(label), &at)) {
                continue;
            }
            draw_lines(label, cx, low + (h * 0.1), cw * 0.5, h * 0.72, 0.0, ink);
            tRectangle box = {{cx + (cw * 0.52), low + (h * 0.15)}, {cw * 0.42, h * 0.7}};

            render_panel_overlay(mainArea, box, rgba(gPanel->displayInk));
            render_panel_overlay(mainArea, (tRectangle){{box.coord.x + 0.6, box.coord.y + 0.6}, {box.size.w - 1.2, box.size.h - 1.2}}, rgba(gPanel->displayColour));
            render_panel_overlay(mainArea, (tRectangle){{box.coord.x + 1.2, box.coord.y + 1.2}, {(box.size.w - 2.4) * at, box.size.h - 2.4}}, rgba(gPanel->displayInk));
        }

        return;
    }
    snprintf(cell, sizeof(cell), "%s", ((first != NULL) && (first->title != NULL)) ? first->title : open_menu()->title);
    draw_lines(cell, x, top, gPanel->displayTitleOnly ? w : (w * 0.62), h, 0.0, ink);

    if (!gPanel->displayTitleOnly && (synthlib_front_panel_current() != SYNTHLIB_FRONT_NONE) && gSource->has(synthlib_front_panel_current())) {
        gSource->name(synthlib_front_panel_current(), false, label, sizeof(label));
        snprintf(cell, sizeof(cell), ">%s", label);
        draw_lines(cell, x + w, top, w * 0.36, h, 1.0, ink);
    }

    for (uint32_t k = 0; k < values_a_page(); k++) {
        const tSynthLibFrontItem * item  = item_at(k);
        double                     cx    = x + (cw * k);
        uint32_t                   cells = 1;

        if ((item == NULL) || (item->paramId == SYNTHLIB_FRONT_NONE) || !gSource->has(item->paramId)) {
            continue;
        }

        if (item->label != NULL) {
            snprintf(label, sizeof(label), "%s", item->label);
        } else {
            gSource->name(item->paramId, false, label, sizeof(label));
        }
        (void)gSource->text(item->paramId, value, sizeof(value));

        if ((item->paramId == synthlib_front_panel_current()) && (gPanel->typing != NULL) && (gPanel->typing(user) != NULL)) {
            snprintf(value, sizeof(value), "%s_", gPanel->typing(user));
        }
        snprintf(cell, sizeof(cell), "%s%s%s", label, (label[0] != '\0') ? " " : "", value);

        bool                       here  = item->paramId == synthlib_front_panel_current();
        double                     full  = get_text_width(cell, h, eNoCache);

        // notes §10: a long one runs on over the empty places after it
        while (((k + cells) < values_a_page()) && (((cw * cells) - 3.0) < full) && !place_used(k + cells)) {
            cells++;
        }

        if (here) {
            render_panel_overlay(mainArea, (tRectangle){{cx - 1.0, low - (h * 0.08)}, {(cw * cells) - 1.0, h * 1.16}}, rgba(gPanel->displayInk));
        }
        draw_lines(cell, cx, low, (cw * cells) - 3.0, h, 0.0, here ? rgb(gPanel->displayColour) : ink);
    }
}

// notes §4: what was turned last, else the open menu's page, else the sound
/* *INDENT-OFF* */   // notes §13: ' ' to 'Z', seven rows of five dots
static const uint8_t kDots[][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, {0x04, 0x04, 0x04, 0x04, 0x00, 0x00, 0x04}, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A}, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03},
    {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}, {0x0C, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00}, {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02},
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}, {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}, {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00},
    {0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08}, {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C},
    {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00}, {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}, {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02},
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00},
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00},
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}, {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E},
    {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}, {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11}, {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}, {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},
    {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F},
};
/* *INDENT-ON* */

// notes §13
static void draw_dots(char c, double x, double y, double dot, double row, tRgb ink) {
    int at = ((c >= 'a') && (c <= 'z')) ? (c - 'a' + 'A') : c;

    if ((at <= ' ') || (at > 'Z')) {
        return;
    }

    for (int k = 0; k < 7; k++) {   // a run of dots at a time
        for (int from = 0; from < 5; from++) {
            int n = 0;

            while (((from + n) < 5) && ((kDots[at - ' '][k] >> (4 - from - n)) & 1)) {
                n++;
            }

            if (n > 0) {
                slab(x + (from * dot), y + (k * row), n * dot, row * 0.96, ink);
                from += n;
            }
        }
    }
}

static void draw_screen(const tSynthLibFrontScreen * s, tRectangle r) {
    double cell = (r.size.w - (2.0 * display_pad())) / SYNTHLIB_FRONT_CHARS;
    double line = r.size.h * 0.46, dot = cell / 5.9, row = line / DOT_ROWS;
    tRgb   ink  = rgb(gPanel->displayInk);

    for (int k = 0; k < 2; k++) {
        double y = r.coord.y + (r.size.h * 0.055) + (k * line);

        for (int i = 0; (i < SYNTHLIB_FRONT_CHARS) && (s->line[k][i] != '\0'); i++) {
            draw_dots(s->line[k][i], r.coord.x + display_pad() + (i * cell), y, dot, row, ink);
        }

        if ((s->cursorLine == k) && (fmod(now_s(), 1.0) < 0.6)) {
            slab(r.coord.x + display_pad() + (s->cursorAt * cell), y + (7.7 * row), 5.0 * dot, row, ink);
        }
    }
}

// notes §14
static void draw_segments(const tSynthLibFrontSegments * s, tRectangle r) {
    tRgb         ink = rgb(gPanel->displayInk), paper = rgb(gPanel->displayColour);
    double       cell = r.size.w * 0.0366, dot = cell / 5.9, row = r.size.h * 0.0143;
    double       left = r.coord.x + (r.size.w * 0.12);
    double       step = r.size.w * 0.226, w = r.size.w * 0.14, h = r.size.h * 0.47, y = r.coord.y + (r.size.h * 0.12);
    uint32_t     used = 0, k = 0;
    const char * c;

    for (c = s->figures; *c != '\0'; c++) {
        used += (*c != '.');
    }

    for (c = s->figures; (*c != '\0') && (k < SEGMENT_FIGURES); k++) {   // set to the right
        double x     = r.coord.x + (r.size.w * 0.09) + (step * k);
        char   shape = ((k + used) >= SEGMENT_FIGURES) ? *c++ : ' ';

        draw_figure(shape, x, y, w, h, 0.0, ink, between(paper, ink, 0.05));

        if (*c == '.') {
            slab(x + (w * 1.22), y + h - (w * 0.16), w * 0.18, w * 0.18, ink);
            c++;
        }
    }

    slab(r.coord.x + (r.size.w * 0.03), r.coord.y + (r.size.h * 0.815), r.size.w * 0.94, r.size.h * 0.13, ink);

    for (int i = 0; s->line[i] != '\0'; i++) {
        draw_dots(s->line[i], left + (i * cell), r.coord.y + (r.size.h * 0.675), dot, row, ink);
    }

    for (int i = 0; s->bar[i] != '\0'; i++) {
        draw_dots(s->bar[i], left + (i * cell), r.coord.y + (r.size.h * 0.83), dot, row, paper);
    }
}

// notes §18: a run at a time, and as many rows as have the same one
static void draw_graphic(tSynthLibFrontDots dots, tRectangle r) {
    double dot = fmin((r.size.w - 6.0) / SYNTHLIB_FRONT_DOTS_W, (r.size.h - 4.0) / SYNTHLIB_FRONT_DOTS_H);
    double left = r.coord.x + ((r.size.w - (dot * SYNTHLIB_FRONT_DOTS_W)) / 2.0), top = r.coord.y + ((r.size.h - (dot * SYNTHLIB_FRONT_DOTS_H)) / 2.0);
    tRgb   ink = rgb(gPanel->displayInk);

    for (int y = 0; y < SYNTHLIB_FRONT_DOTS_H; y++) {
        for (int x = 0; x < SYNTHLIB_FRONT_DOTS_W; x++) {
            int w = 0, h = 1;

            while (((x + w) < SYNTHLIB_FRONT_DOTS_W) && (dots[y][x + w] == 1)) {
                w++;
            }

            if (w == 0) {
                continue;
            }

            while (((y + h) < SYNTHLIB_FRONT_DOTS_H) && (memcmp(&dots[y + h][x], &dots[y][x], (size_t)w) == 0)) {
                memset(&dots[y + h][x], 2, (size_t)w);    // drawn
                h++;
            }
            slab(left + (x * dot), top + (y * dot), w * dot, h * dot, ink);
            x += w - 1;
        }
    }
}

// notes §21: in two lines where one is too long for the display
static void draw_halved(const char * text, double x, double y, double w, double h, tRgb ink) {
    char         line[96];
    size_t       middle = strlen(text) / 2;
    const char * cut    = NULL;

    snprintf(line, sizeof(line), "%s", text);

    for (const char * c = text; *c != '\0'; c++) {
        size_t at = (size_t)(c - text), was = (cut != NULL) ? (size_t)(cut - text) : 0;

        if ((*c == ' ') && ((cut == NULL) || (labs((long)at - (long)middle) < labs((long)was - (long)middle)))) {
            cut = c;
        }
    }

    if ((cut != NULL) && ((size_t)(cut - text) < sizeof(line) - 1) && (get_text_width(line, h, eNoCache) > w)) {
        line[cut - text] = '\0';

        double wide = fmax(get_text_width(line, h, eNoCache), get_text_width(cut + 1, h, eNoCache));

        line[cut - text] = '\n';
        h               *= fmin(1.0, w / fmax(1.0, wide));   // both the same size
    }
    draw_lines(line, x, y, w, h, 0.0, ink);
}

static void draw_sound_display(void * user, tRectangle r, bool recent, tRgb ink) {
    char   upper[96] = "", lower[96] = "";
    double x         = r.coord.x + display_pad();
    double w         = r.size.w - (2.0 * display_pad());

    if (recent && (gMissing != NULL)) {
        snprintf(upper, sizeof(upper), "Not in this %s", host_name());
        snprintf(lower, sizeof(lower), "%s", gMissing);

        for (char * c = lower; *c != '\0'; c++) {
            *c = (*c == '\n') ? ' ' : *c;
        }
    } else if (recent && ((gTouched == SYNTHLIB_FRONT_OWN) || is_own_item(gTouched))) {
        tSynthLibFrontOwn state;

        memset(&state, 0, sizeof(state));
        gPanel->own(user, is_own_item(gTouched) ? gTouched : gTouchedOwn, gSource->values(), &state);
        snprintf(upper, sizeof(upper), "%s", state.name);
        snprintf(lower, sizeof(lower), "%s", state.text);
    } else if (recent && (gTouched != SYNTHLIB_FRONT_NONE)) {
        gSource->name(gTouched, true, upper, sizeof(upper));
        (void)gSource->text(gTouched, lower, sizeof(lower));
    } else if (gPanel->rest != NULL) {
        gPanel->rest(user, upper, lower, sizeof(upper));
    }
    draw_halved(upper, x, r.coord.y + (r.size.h * 0.06), w, r.size.h * 0.18, ink);
    draw_halved(lower, x, r.coord.y + (r.size.h * 0.52), w, r.size.h * 0.2, ink);
}

static void draw_display(void * user, const tSynthLibFrontPart * p) {
    tRectangle r         = area_of(p);
    tRgb       ink       = rgb(gPanel->displayInk);
    double     x         = r.coord.x + display_pad();
    double     w         = r.size.w - (2.0 * display_pad());
    double     h         = r.size.h;
    char       upper[96] = "";
    char       lower[96] = "";
    bool       recent    = (p->b != 2) && (gHeld || ((now_s() - gTouchedAt) < TOUCHED_S));

    render_panel_overlay(mainArea, (tRectangle){{r.coord.x - 2.0, r.coord.y - 2.0}, {r.size.w + 4.0, h + 4.0}}, (tRgba){0.0, 0.0, 0.0, 1.0});
    render_panel_overlay(mainArea, r, rgba(gPanel->displayColour));

    if (p->b == 1) {
        draw_sound_display(user, r, recent, ink);
        return;
    }

    if (gPanel->dots != NULL) {
        tSynthLibFrontDots dots;

        memset(dots, 0, sizeof(dots));
        gPanel->dots(user, recent ? gTouched : SYNTHLIB_FRONT_NONE, gTouchedOwn, recent ? gMissing : NULL, gSource->values(), dots);
        draw_graphic(dots, r);
        return;
    }

    if (gPanel->segments != NULL) {
        tSynthLibFrontSegments s;

        memset(&s, 0, sizeof(s));

        if (recent && (gMissing != NULL)) {
            snprintf(s.line, sizeof(s.line), "%.22s", gMissing);
            snprintf(s.bar, sizeof(s.bar), "NOT IN THIS %.10s", host_name());

            for (char * c = s.bar; *c != '\0'; c++) {
                *c = (char)toupper((unsigned char)*c);
            }
        } else {
            gPanel->segments(user, recent ? gTouched : SYNTHLIB_FRONT_NONE, gTouchedOwn, gSource->values(), &s);
        }
        draw_segments(&s, r);
        return;
    }
    tSynthLibFrontScreen screen;
    bool                 all = false;

    memset(&screen, 0, sizeof(screen));

    if (gPanel->screen != NULL) {
        screen.cursorLine = -1;
        all               = gPanel->screen(user, gSource->values(), &screen);
    }

    if ((gPanel->screen != NULL) && !(recent && ((gMissing != NULL) || (!all && (gTouched != SYNTHLIB_FRONT_NONE))))) {
        draw_screen(&screen, r);
        return;
    }

    if (recent && (gMissing != NULL)) {
        snprintf(upper, sizeof(upper), "%s", gMissing);

        for (char * c = upper; *c != '\0'; c++) {
            *c = (*c == '\n') ? ' ' : *c;
        }

        snprintf(lower, sizeof(lower), "Not in this %s", host_name());
    } else if (recent && (gTouched == SYNTHLIB_FRONT_OWN)) {
        tSynthLibFrontOwn state;

        memset(&state, 0, sizeof(state));
        gPanel->own(user, gTouchedOwn, gSource->values(), &state);
        snprintf(upper, sizeof(upper), "%s", state.name);
        snprintf(lower, sizeof(lower), "%s", state.text);
    } else if (recent && (gTouched != SYNTHLIB_FRONT_NONE)) {
        gSource->name(gTouched, true, upper, sizeof(upper));
        (void)gSource->text(gTouched, lower, sizeof(lower));
    } else if (gPanel->displayTwoLines) {
        draw_two_lines(user, r);
        return;
    } else if (open_menu() != NULL) {
        const tSynthLibFrontItem * first = item_at(0);
        const char *               title = ((first != NULL) && (first->title != NULL)) ? first->title : open_menu()->title;
        double                     small = h * 0.17;
        uint32_t                   rows  = (gPanel->displayRows > 1) ? gPanel->displayRows : 1;
        double                     lift  = (gPanel->softKey != NULL) ? h * 0.13 : 0.0;   // room for the soft key's line

        if ((gMenu == MENU_NONE) && (gPanel->rest != NULL) && (p->b != 2)) {   // at home: the sound, and what the pads do
            gPanel->rest(user, upper, lower, sizeof(upper));
            draw_lines(upper, x, r.coord.y + (h * 0.05), w * 0.68, h * 0.21, 0.0, ink);
            draw_lines(lower, x + w, r.coord.y + (h * 0.07), w * 0.3, small, 1.0, ink);
        } else {
            small = (rows > 1) ? h * 0.13 : small;
            draw_lines(title, x, r.coord.y + (h * ((rows > 1) ? 0.02 : 0.07)), w * 0.7, small, 0.0, ink);
        }

        if ((gPanel->softKey != NULL) && gPanel->softKey(user, upper, sizeof(upper))) {
            draw_lines(upper, x, r.coord.y + (h * 0.8), w * 0.4, h * 0.16, 0.0, ink);
        }
        snprintf(upper, sizeof(upper), "%u/%u", (unsigned)(page_now() + 1), (unsigned)page_count());

        if (page_count() > 1) {
            draw_lines(upper, x + w, r.coord.y + (h * ((rows > 1) ? 0.02 : 0.07)), 0.0, small, 1.0, ink);
        }

        for (uint32_t k = 0; k < values_a_page(); k++) {
            const tSynthLibFrontItem * item = item_at(k);

            if ((item == NULL) || !shows(item->paramId)) {
                continue;
            }
            tSynthLibFrontOwn          own;

            if (is_own_item(item->paramId)) {
                memset(&own, 0, sizeof(own));
                gPanel->own(user, item->paramId, gSource->values(), &own);
            }

            if (item->label != NULL) {
                snprintf(upper, sizeof(upper), "%s", item->label);
            } else if (is_own_item(item->paramId)) {
                snprintf(upper, sizeof(upper), "%s", own.name);
            } else {
                gSource->name(item->paramId, false, upper, sizeof(upper));
            }

            if (is_own_item(item->paramId)) {
                snprintf(lower, sizeof(lower), "%s", own.text);
            } else {
                (void)gSource->text(item->paramId, lower, sizeof(lower));
            }

            if (gPanel->displayColumns && (rows > 1)) {
                uint32_t across = gPanel->displayValues / rows;
                double   cw     = w / across, rh = h * 0.84 / rows;
                double   cx     = x + (cw * ((k % across) + 0.5)), y = r.coord.y + (h * 0.16) + (rh * (k / across));

                draw_lines(upper, cx, y + (rh * 0.06), cw - 3.0, rh * 0.40, 0.5, between(ink, rgb(gPanel->displayColour), 0.35));
                draw_lines(lower, cx, y + (rh * 0.50), cw - 3.0, rh * 0.44, 0.5, ink);
            } else if (gPanel->displayColumns) {
                double cw = w / gPanel->displayValues;
                double cx = x + (cw * (k + 0.5));

                draw_lines(upper, cx, r.coord.y + (h * 0.38) - (lift * 0.7), cw - 4.0, h * 0.18, 0.5, ink);
                draw_lines(lower, cx, r.coord.y + (h * 0.64) - lift, cw - 4.0, h * 0.24, 0.5, ink);
            } else {
                double y = r.coord.y + (h * (0.36 + (0.31 * k)));

                if (cursor_on() && (item->paramId == synthlib_front_panel_current())) {   // the chosen one the other way round
                    render_panel_overlay(mainArea, (tRectangle){{r.coord.x + 2.0, y - (h * 0.03)}, {r.size.w - 4.0, h * 0.29}}, rgba(gPanel->displayInk));
                    draw_lines(upper, x, y, w * 0.62, h * 0.22, 0.0, rgb(gPanel->displayColour));
                    draw_lines(lower, x + w, y, w * 0.36, h * 0.22, 1.0, rgb(gPanel->displayColour));
                    continue;
                }
                draw_lines(upper, x, y, w * 0.62, h * 0.22, 0.0, ink);
                draw_lines(lower, x + w, y, w * 0.36, h * 0.22, 1.0, ink);
            }
        }

        return;
    } else if (gPanel->rest != NULL) {
        gPanel->rest(user, upper, lower, sizeof(upper));
    }

    if (gPanel->screen != NULL) {
        snprintf(screen.line[0], sizeof(screen.line[0]), "%.40s", upper);
        snprintf(screen.line[1], sizeof(screen.line[1]), "%.40s", lower);
        screen.cursorLine = -1;
        draw_screen(&screen, r);
        return;
    }
    draw_lines(upper, x, r.coord.y + (h * 0.16), w, h * 0.27, 0.0, ink);
    draw_lines(lower, x, r.coord.y + (h * 0.56), w, h * 0.27, 0.0, ink);
}

// notes §7
static void draw_blank_plate(double x, double w, double top, double bottom) {
    if ((bottom - top) < (4.0 * SCREW_R)) {
        return;
    }
    render_panel_overlay(mainArea, (tRectangle){{x, top}, {w, bottom - top}}, rgba(BLANK_COLOUR));
    render_panel_overlay(mainArea, (tRectangle){{x, top}, {w, 1.0}}, rgba(BLANK_EDGE));

    for (int k = 0; k < 4; k++) {
        double sx = (k & 1) ? (x + w - SCREW_IN) : (x + SCREW_IN);
        double sy = (k & 2) ? (bottom - SCREW_IN) : (top + SCREW_IN);

        disc(sx, sy, SCREW_R + 0.8, (tRgb)RGB_BLACK);
        disc(sx, sy, SCREW_R, rgb(SCREW_COLOUR));
        set_rgb_colour((tRgb)RGB_BLACK);
        render_line(mainArea, (tCoord){sx - (SCREW_R * 0.6), sy - (SCREW_R * 0.35)}, (tCoord){sx + (SCREW_R * 0.6), sy + (SCREW_R * 0.35)}, 0.8);
    }
}

// the panel's own edges on the canvas, from its plates
static bool panel_edges(double * left, double * right, double * top, double * bottom) {
    *left   = INFINITY;
    *right  = -INFINITY;
    *top    = INFINITY;
    *bottom = 0.0;

    for (uint32_t k = 0; k < gPanel->count; k++) {
        if (gPanel->parts[k].kind == eSynthLibFrontPlate) {
            tRectangle r = area_of(&gPanel->parts[k]);

            *left   = fmin(*left, r.coord.x);
            *right  = fmax(*right, r.coord.x + r.size.w);
            *top    = fmin(*top, r.coord.y);
            *bottom = fmax(*bottom, r.coord.y + r.size.h);
        }
    }

    return *right > *left;
}

static void draw_blank_plates(void) {
    double left, right, top, bottom;

    if (!panel_edges(&left, &right, &top, &bottom) || (gPanel->fillBottom <= 0.0)) {
        return;
    }

    if (gPanel->viewWidth > 0.0) {   // these stay where they are
        left  = gPanel->x;
        right = gPanel->x + gPanel->viewWidth;
    }
    draw_blank_plate(left, right - left, gPanel->fillTop, top - BLANK_GAP);
    draw_blank_plate(left, right - left, bottom + BLANK_GAP, gPanel->fillBottom);
}

// ---- A panel that slides - notes §12 --------------------------------------------------------------------------

typedef struct {
    tRectangle area;
    double     left, top;    // the panel's, unslid
    double     width, scale; // its width on the canvas, and the map's part of that
} tPanelMap;

static bool panel_map(tPanelMap * m) {
    double left, right, top, bottom;

    if ((gPanel->viewWidth <= 0.0) || !panel_edges(&left, &right, &top, &bottom) || ((right - left) <= gPanel->viewWidth)) {
        return false;
    }
    m->left  = left + gSlide;
    m->top   = top;
    m->width = right - left;
    m->scale = gPanel->mapHeight / (bottom - top);
    m->area  = (tRectangle){{
                                gPanel->x + ((gPanel->viewWidth - (m->width * m->scale)) / 2.0), (bottom + BLANK_GAP + gPanel->fillBottom - gPanel->mapHeight) / 2.0
                            },
                            {
                                m->width * m->scale, gPanel->mapHeight
                            }
    };
    return true;
}

static void slide_to(double to) {
    tPanelMap m;

    if (panel_map(&m)) {
        gSlide = fmin(m.width - gPanel->viewWidth, fmax(0.0, to));
    }
}

static void slide_from_map(tCoord at) {
    tPanelMap m;

    if (panel_map(&m)) {
        slide_to(((at.x - m.area.coord.x) / m.scale) - (gPanel->viewWidth / 2.0));
    }
}

bool synthlib_front_panel_scroll(const tSynthLibFrontPanel * panel, double dx) {
    tPanelMap m;

    gPanel = panel;

    if (!panel_map(&m)) {
        return false;
    }
    slide_to(gSlide + dx);
    return true;
}

static void draw_map(void) {
    tPanelMap m;

    if (!panel_map(&m)) {
        return;
    }
    slab(m.area.coord.x - 2.0, m.area.coord.y - 2.0, m.area.size.w + 4.0, m.area.size.h + 4.0, (tRgb)RGB_BLACK);

    for (uint32_t i = 0; i < gPanel->count; i++) {
        const tSynthLibFrontPart * p = &gPanel->parts[i];
        tRectangle                 r = area_of(p);
        double                     x = m.area.coord.x + ((r.coord.x + gSlide - m.left) * m.scale);
        double                     y = m.area.coord.y + ((r.coord.y - m.top) * m.scale);
        double                     w = r.size.w * m.scale, h = r.size.h * m.scale;

        switch (p->kind) {
            case eSynthLibFrontPlate:
            case eSynthLibFrontRound:
            case eSynthLibFrontPad:
                slab(x, y, w, h, rgb(p->fill));
                break;

            case eSynthLibFrontDisplay:
                slab(x, y, w, h, rgb(gPanel->displayColour));
                break;

            case eSynthLibFrontKeys:
                slab(x, y, w, h, (tRgb){0.93, 0.92, 0.88});
                slab(x, y, w, h * BLACK_LENGTH, (tRgb){0.45, 0.45, 0.46});
                break;

            case eSynthLibFrontKnob:
            case eSynthLibFrontSelector:
                disc(x, y, fmax(0.9, p->w * m.scale / 2.0), (tRgb){0.25, 0.26, 0.28});
                break;

            case eSynthLibFrontWheel:
                slab(x - (p->w * m.scale / 2.0), y - (p->h * m.scale / 2.0), p->w * m.scale, p->h * m.scale, (tRgb){0.25, 0.26, 0.28});
                break;

            default:
                break;
        }
    }

    double from = m.area.coord.x + (gSlide * m.scale), wide = gPanel->viewWidth * m.scale;
    tRgba  dark = {0.0, 0.0, 0.0, 0.45};
    double y = m.area.coord.y, h = m.area.size.h;

    render_panel_overlay(mainArea, (tRectangle){{m.area.coord.x, y}, {from - m.area.coord.x, h}}, dark);
    render_panel_overlay(mainArea, (tRectangle){{from + wide, y}, {m.area.coord.x + m.area.size.w - from - wide, h}}, dark);
    slab(from, y - 1.0, wide, 1.0, rgb(MAP_FRAME));
    slab(from, y + h, wide, 1.0, rgb(MAP_FRAME));
    slab(from - 1.0, y - 1.0, 1.0, h + 2.0, rgb(MAP_FRAME));
    slab(from + wide, y - 1.0, 1.0, h + 2.0, rgb(MAP_FRAME));
}

void synthlib_front_panel_draw(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user) {
    gPanel  = panel;
    gSource = source;

    draw_blank_plates();

    for (uint32_t i = 0; i < panel->count; i++) {
        const tSynthLibFrontPart * p = &panel->parts[i];
        double                     h = (p->h > 0.0) ? p->h : panel->textH;

        switch (p->kind) {
            case eSynthLibFrontPlate:
                render_panel_overlay(mainArea, area_of(p), rgba(p->fill));
                break;

            case eSynthLibFrontLine:
                set_rgb_colour(rgb(p->ink));
                render_line(mainArea, (tCoord){at_x(p->x), at_y(p->y)}, (tCoord){at_x(p->w), at_y(p->h)}, (p->b > 0) ? p->b : 1.0);
                break;

            case eSynthLibFrontText:
            case eSynthLibFrontTextLeft:
                draw_lines(p->text, at_x(p->x), at_y(p->y), p->w, h, (p->kind == eSynthLibFrontText) ? 0.5 : 0.0, rgb(p->ink));
                break;

            case eSynthLibFrontKnob:
            case eSynthLibFrontEncoder:
                draw_knob(user, p);
                break;

            case eSynthLibFrontButton:
                draw_push_button(user, p);
                break;

            case eSynthLibFrontLed:
                draw_led(p, part_lit(user, p));
                break;

            case eSynthLibFrontDisplay:
                draw_display(user, p);
                break;

            case eSynthLibFrontSelector:
                draw_selector(user, p);
                break;

            case eSynthLibFrontSlider:
                draw_travel(user, p);
                break;

            case eSynthLibFrontSwitch:
                draw_switch(user, p);
                break;

            case eSynthLibFrontWheel:

                if (p->b == 2) {
                    draw_stick(user, p);
                } else if (p->b == 3) {
                    draw_fader(user, p);
                } else {
                    draw_wheel(user, p);
                }
                break;

            case eSynthLibFrontPad:
                draw_pad(user, p);
                break;

            case eSynthLibFrontKeys:
                draw_keys(p);
                break;

            case eSynthLibFrontRound:
                draw_round(p);
                break;

            case eSynthLibFrontTextRight:
                draw_lines(p->text, at_x(p->x), at_y(p->y), p->w, h, 1.0, rgb(p->ink));
                break;

            case eSynthLibFrontStroke:
                draw_stroke(p);
                break;

            case eSynthLibFrontCorner:
                draw_corner(p);
                break;

            case eSynthLibFrontArrow:
                draw_arrow(p, part_lit(user, p));
                break;

            case eSynthLibFrontDigits:
                draw_digits(user, p);
                break;
        }
    }

    draw_map();

    if (gPanel->valueTags) {
        draw_tag(user);
    }
}

// ---- Input --------------------------------------------------------------------------------------------------

static void touched(uint32_t id, const char * missing) {
    gTouched     = id;
    gMissing     = missing;
    gTouchedAt   = now_s();
    gTouchedPart = NULL;
}

// notes §15: a switch goes to the place pressed; one of two, to the other
static double switch_to(const tSynthLibFrontPart * p, const tSynthLibFrontOwn * state, tCoord at) {
    double from = slides_across(p) ? (at.x - at_x(p->x)) : (at_y(p->y) - at.y);

    if (state->steps == 1) {
        return (state->at >= 0.5) ? 0.0 : 1.0;
    }
    from *= (p->b == 2) ? -1.0 : 1.0;
    return round(fmin(1.0, fmax(0.0, 0.5 + (from / slider_travel(p)))) * state->steps) / state->steps;
}

static bool over_button(const tSynthLibFrontPart * p, tCoord at) {
    return ((p->kind == eSynthLibFrontButton) && within_rectangle(at, around(p, button_w(p) + 2.0, button_h(p) + 2.0)))
           || ((p->kind == eSynthLibFrontSwitch) && within_rectangle(at, switch_area(p, 2.0)));
}

// notes §19
bool synthlib_front_panel_under(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, tCoord at, tSynthLibFrontUnder * out) {
    gPanel  = panel;
    gSource = source;

    for (uint32_t i = 0; i < panel->count; i++) {
        const tSynthLibFrontPart * p = &panel->parts[i];

        *out = (tSynthLibFrontUnder){
            .part = p, .paramId = SYNTHLIB_FRONT_NONE, .works = true
        };

        if (is_knob(p) || (p->kind == eSynthLibFrontEncoder)) {
            double   size = knob_size(p);
            uint32_t id   = knob_param(user, p);

            out->area = (p->kind == eSynthLibFrontSlider) ? around(p, fmax(p->w, 12.0), p->h) : around(p, size, size);

            if (within_rectangle(at, out->area)) {
                out->works   = (id == SYNTHLIB_FRONT_OWN) || ((id != SYNTHLIB_FRONT_NONE) && source->has(id)) || (p->kind == eSynthLibFrontEncoder);
                out->paramId = ((id != SYNTHLIB_FRONT_OWN) && !is_own_item(id) && (id != SYNTHLIB_FRONT_NONE) && source->has(id)) ? id : SYNTHLIB_FRONT_NONE;
                return true;
            }
        } else if (over_button(p, at)) {
            out->area  = (p->kind == eSynthLibFrontSwitch) ? switch_area(p, 2.0) : around(p, button_w(p) + 2.0, button_h(p) + 2.0);
            out->works = p->does != eSynthLibFrontNothing;

            if (((p->does == eSynthLibFrontToggle) || (p->does == eSynthLibFrontSet)) && source->has(p->a)) {
                out->paramId = p->a;
            }
            return true;
        }
    }

    for (uint32_t i = panel->count; i > 0; i--) {   // the last drawn is on top
        const tSynthLibFrontPart * p = &panel->parts[i - 1];

        if ((p->kind != eSynthLibFrontWheel) && (p->kind != eSynthLibFrontPad)) {
            continue;
        }
        *out = (tSynthLibFrontUnder){
            .part = p, .paramId = SYNTHLIB_FRONT_NONE, .works = true, .area = (p->kind == eSynthLibFrontWheel) ? around(p, p->w, p->h) : area_of(p)
        };

        if (within_rectangle(at, out->area)) {
            return true;
        }
    }

    return false;
}

const char * synthlib_front_panel_tip(const tSynthLibFrontPanel * panel, const tSynthLibFrontPart * part) {
    for (uint32_t i = 0; i < panel->tipCount; i++) {
        const tSynthLibFrontTip * t = &panel->tips[i];

        if ((t->kind == part->kind) && (part->id >= t->first) && (part->id <= t->last)) {
            return t->text;
        }
    }

    return NULL;
}

bool synthlib_front_panel_press(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, tCoord at) {
    gPanel  = panel;
    gSource = source;

    tPanelMap map;

    if (panel_map(&map) && within_rectangle(at, map.area)) {
        gSliding = true;
        slide_from_map(at);
        return true;
    }

    for (uint32_t i = 0; i < panel->count; i++) {
        const tSynthLibFrontPart * p = &panel->parts[i];

        if (is_knob(p) || (p->kind == eSynthLibFrontEncoder)) {
            double             size = knob_size(p);
            tRectangle         dial = (p->kind == eSynthLibFrontSlider) ? around(p, fmax(p->w, 12.0), p->h) : around(p, size, size);

            if (!within_rectangle(at, dial)) {
                continue;
            }
            uint32_t           id   = knob_param(user, p);
            tSynthLibFrontOwn  state;

            if (!knob_state(user, p, &state)) {
                if (is_knob(p)) {
                    touched(SYNTHLIB_FRONT_NONE, p->text);
                    gTouchedPart = p;
                }
                return false;
            }

            if (is_knob(p) && (p->b != 1)) {   // the display already shows what an encoder turns
                touched(id, NULL);
                gTouchedOwn  = p->id;
                gTouchedPart = p;
                gHeld        = true;
            } else {
                gCurrent = (id == SYNTHLIB_FRONT_OWN) ? gCurrent : id;
                gTouched = SYNTHLIB_FRONT_NONE;
                gMissing = NULL;
            }
            bool               slides = p->kind == eSynthLibFrontSlider, own = (id == SYNTHLIB_FRONT_OWN) || is_own_item(id);
            double             way  = (p->b == 2) ? -1.0 : 1.0;

            if (slides && (state.steps <= SWITCH_PLACES)) {
                state.at = switch_to(p, &state, at);

                if (own) {
                    panel->turn(user, p->id, state.at);
                } else {
                    gSource->edit(user, id, state.at);
                }
            }
            tSynthLibFrontGrab what = {
                .paramId = id,                                                                                         .dial   = dial,                                                           .sweep = (p->kind == eSynthLibFrontSelector) ? selector_sweep(p) : KNOB_TRAVEL,
                .middle  = (p->kind == eSynthLibFrontSelector) ? (selector_from(p) + (selector_sweep(p) / 2.0)) : 0.0,
                .places  = slides && (state.steps <= SWITCH_PLACES),
                .slideX  = (slides && slides_across(p)) ? (way * slider_travel(p)) : 0.0,                              .slideY = (slides && !slides_across(p)) ? (way * slider_travel(p)) : 0.0,

                .turn    = own ? panel->turn : NULL,                                                                   .id     = is_own_item(id) ? id : p->id,                                   .at    = state.at,                                                             .reset= state.reset, .steps = state.steps
            };

            return gSource->grab(user, &what);
        }

        if (over_button(p, at)) {
            if (p->b == SYNTHLIB_FRONT_REPEATS) {
                synthlib_button_press_repeating(p);
            } else {
                synthlib_button_press(p);
            }
            gDown   = p;
            gDownAt = now_s();
            gUpAt   = 0.0;

            if ((p->does == eSynthLibFrontProduct) && (panel->hold != NULL)) {
                panel->hold(user, p->id, gGroup, true);
            }
            return false;
        }
    }

    return press_moved(user, at);
}

void synthlib_front_panel_set_step(void * user, uint32_t id, int32_t step) {
    if ((id == SYNTHLIB_FRONT_NONE) || !gSource->has(id)) {
        return;
    }
    int32_t last = gSource->steps(id);

    if (last > 0) {
        gSource->edit(user, id, (double)((step < 0) ? 0 : ((step > last) ? last : step)) / last);
        touched(id, NULL);
    }
}

void synthlib_front_panel_edit(void * user, uint32_t id, double normalized) {
    gSource->edit(user, id, normalized);
}

void synthlib_front_panel_step(void * user, int32_t direction) {
    uint32_t id   = synthlib_front_panel_current();

    if (is_own_item(id)) {
        tSynthLibFrontOwn state;

        memset(&state, 0, sizeof(state));
        gPanel->own(user, id, gSource->values(), &state);

        if (state.steps > 0) {
            gPanel->turn(user, id, fmin(1.0, fmax(0.0, state.at + ((double)direction / state.steps))));
        }
        gTouched = SYNTHLIB_FRONT_NONE;
        gMissing = NULL;
        return;
    }

    if ((id == SYNTHLIB_FRONT_NONE) || !gSource->has(id)) {
        return;
    }
    int32_t  last = gSource->steps(id);
    int32_t  by   = (last > DIAL_STEPS) ? (last / DIAL_STEPS) : 1;
    int32_t  to   = (int32_t)lround(gSource->values()[id] * last) + (direction * by);

    if (last > 0) {
        gSource->edit(user, id, (double)((to < 0) ? 0 : ((to > last) ? last : to)) / last);
        gTouched = SYNTHLIB_FRONT_NONE;
        gMissing = NULL;
    }
}

void synthlib_front_panel_move(int32_t direction) {
    int32_t places = (int32_t)values_a_page();
    int32_t at     = 0;

    for (int32_t k = 0; k < places; k++) {
        if (synthlib_front_panel_shown((uint32_t)k) == synthlib_front_panel_current()) {
            at = k;
        }
    }

    for (int32_t k = 1; k <= places; k++) {
        uint32_t id = synthlib_front_panel_shown((uint32_t)((((at + (direction * k)) % places) + places) % places));

        if (shows(id)) {
            gCurrent = id;
            gTouched = SYNTHLIB_FRONT_NONE;
            return;
        }
    }
}

static void act(void * user, const tSynthLibFrontPart * p) {
    switch (p->does) {
        case eSynthLibFrontNothing:
            touched(SYNTHLIB_FRONT_NONE, (p->text != NULL) ? p->text : "");
            gTouchedPart = p;
            break;

        case eSynthLibFrontToggle:
            gSource->edit(user, p->a, (gSource->values()[p->a] >= 0.5) ? 0.0 : 1.0);
            touched(p->a, NULL);
            break;

        case eSynthLibFrontSet:
            synthlib_front_panel_set_step(user, p->a, p->b);
            break;

        case eSynthLibFrontSelect:
            gGroup[p->a] = p->b;
            break;

        case eSynthLibFrontNext:
            gGroup[p->a] = (gGroup[p->a] + 1) % p->b;
            break;

        case eSynthLibFrontMenu:
            synthlib_front_panel_toggle_menu(p->a);
            break;

        case eSynthLibFrontPage:
            synthlib_front_panel_page(p->b);
            break;

        case eSynthLibFrontExit:
            set_menu(MENU_NONE);
            break;

        case eSynthLibFrontUndo:
            gSource->undo(shifted());
            break;

        case eSynthLibFrontProduct:

            if (gPanel->press != NULL) {
                gPanel->press(user, p->id, gGroup, gSource->values());
            }
            break;
    }
}

void synthlib_front_panel_repeat(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, const void * held, tCoord at) {
    (void)synthlib_front_panel_release(panel, source, user, held, at, false);
}

bool synthlib_front_panel_release(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, const void * held, tCoord at, bool repeated) {
    gPanel  = panel;
    gSource = source;

    if (gHeld) {
        gHeld      = false;
        gTouchedAt = now_s();
    }

    if (gSliding) {
        gSliding = false;
        return true;
    }

    if (gMoving != NULL) {
        moved(user, at, eSynthLibFrontUp);

        if (gKey >= 0) {
            gPanel->key(user, gKey, 0.0);
        }
        gKey    = -1;
        gMoving = NULL;
        return true;
    }

    for (uint32_t i = 0; (held != NULL) && (i < panel->count); i++) {
        const tSynthLibFrontPart * p = &panel->parts[i];

        if (held == p) {
            if ((p->does == eSynthLibFrontProduct) && (panel->hold != NULL)) {
                panel->hold(user, p->id, gGroup, false);
            }

            if (over_button(p, at) && !repeated) {
                act(user, p);
            }
            return true;
        }
    }

    return false;
}
