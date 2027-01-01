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
// Notes: Docs/code-notes/menuBar.c.md - "// notes §k" refers there.

#ifdef __cplusplus
extern "C" {
#endif

#include <math.h>
#include <stdatomic.h>
#include <stddef.h>

#include "synthlibDefs.h"
#include "geometry.h"
#include "utilsGraphics.h"
#include "synthlibHost.h"
#include "synthlibGlobals.h"
#include "contextMenu.h"
#include "buttonPress.h"
#include "menuBar.h"

#define MENU_BAR_ITEM_PADDING_X    (15.0)
#define UNDO_BUTTON_W              (24.0)
#define UNDO_ARC_GAP_DEG           (110.0)  // the open part of the circle, centred on the top: the head stands clear of the tail

// Index into the caller's items[] of the top-level label whose dropdown is
// currently open, -1 = none. This is the only state this file owns — the
// dropdown itself is entirely tracked by gContextMenu.
static tRgb                 sBar = RGB_GREY_3, sLit = RGB_GREY_5, sInk = RGB_WHITE;
static int32_t              sOpenIndex = -1;

static const tMenuBarUndo * sUndo;
static int32_t              sUndoHeld  = -1;  // notes §2: the button pressed, 0 Undo, 1 Redo; it acts on the release

void menu_bar_set_colours(tRgb bar, tRgb lit, tRgb ink) {
    sBar = bar;
    sLit = lit;
    sInk = ink;
}

void menu_bar_set_undo(const tMenuBarUndo * undo) {
    sUndo = undo;
}

tRectangle menu_bar_undo_rect(tRectangle bar, bool redo) {
    double x = bar.coord.x + bar.size.w - (UNDO_BUTTON_W * (redo ? 1.0 : 2.0)) - 4.0;

    return (tRectangle){
        {
            x, bar.coord.y
        }, {
            UNDO_BUTTON_W, bar.size.h
        }
    };
}

// notes §2: an open circle with an arrowhead at one end - anticlockwise for Undo, clockwise for Redo
static void render_undo_arrow(tRectangle cell, bool redo) {
    double radius = cell.size.h * 0.24;
    double thick  = fmax(1.4, cell.size.h * 0.08);
    tCoord centre = {
        cell.coord.x + (cell.size.w / 2.0), cell.coord.y + (cell.size.h / 2.0) + (radius * 0.08)
    };
    double from   = UNDO_ARC_GAP_DEG / 2.0;             // angles clockwise from the top
    double to     = 360.0 - (UNDO_ARC_GAP_DEG / 2.0);

    render_ring_part_angle(mainArea, centre, radius - (thick / 2.0), radius + (thick / 2.0), from, to, 24);

    // the head sits where the turn ends: clockwise ends at the top left, anticlockwise at the top right
    double theta  = (redo ? to : from) * (M_PI / 180.0);
    tCoord at     = {
        centre.x + (radius * sin(theta)), centre.y - (radius * cos(theta))
    };
    double dx     = cos(theta) * (redo ? 1.0 : -1.0);  // along the turn
    double dy     = sin(theta) * (redo ? 1.0 : -1.0);
    double nx     = sin(theta);                        // outwards
    double ny     = -cos(theta);
    double len    = radius * 0.75;
    double half   = radius * 0.6;
    tCoord tip    = {
        at.x + (dx * len), at.y + (dy * len)
    };
    tCoord base1  = {
        at.x + (nx * half), at.y + (ny * half)
    };
    tCoord base2  = {
        at.x - (nx * half), at.y - (ny * half)
    };

    render_triangle(mainArea, (tTriangle){
        base1, {
            base2.x - base1.x, base2.y - base1.y
        }, {
            tip.x - base1.x, tip.y - base1.y
        }
    });
}

static void render_undo_buttons(tRectangle bar, tCoord mouseCoord) {
    for (int r = 0; (sUndo != NULL) && (r < 2); r++) {
        bool       redo = (r == 1);
        tRectangle cell = menu_bar_undo_rect(bar, redo);
        bool       can  = (sUndo->can != NULL) && sUndo->can(redo);
        bool       over = within_rectangle(mouseCoord, cell);
        bool       held = can && (sUndoHeld == r) && over;
        tRectangle face = {
            {
                cell.coord.x + 2.0, cell.coord.y + 2.0
            },{
                cell.size.w - 4.0, cell.size.h - 4.0
            }
        };
        tRgb       base = (can && over && !synthlib_host_pointer_captured()) ? (tRgb)RGB_GREY_5 : (tRgb){
            0.38, 0.38, 0.38
        };

        draw_button_face(mainArea, face, held ? synthlib_button_held_colour(base) : base);
        set_rgb_colour(can ? (held ? (tRgb)RGB_BLACK : (tRgb)RGB_WHITE) : (tRgb){0.62, 0.62, 0.62});   // greyed, still legible
        render_undo_arrow(held ? (tRectangle){{cell.coord.x + 1.0, cell.coord.y + 1.0}, cell.size}
                                                                                                   : cell, redo);
        button_tooltip(cell, redo ? "Redo" : "Undo");
    }
}

static double menu_bar_item_width(const char * label) {
    return get_text_width(label, STANDARD_TEXT_HEIGHT, eNoCache) + (MENU_BAR_ITEM_PADDING_X * 2.0);
}

static tRectangle menu_bar_item_rect(const tMenuBarItem * items, tRectangle bar, int index) {
    double x = bar.coord.x;

    for (int i = 0; i < index; i++) {
        x += menu_bar_item_width(items[i].label);
    }

    return (tRectangle){
        {
            x, bar.coord.y
        }, {
            menu_bar_item_width(items[index].label), bar.size.h
        }
    };
}

static int32_t menu_bar_hit_test(const tMenuBarItem * items, tRectangle bar, tCoord coord) {
    for (int i = 0; items[i].label != NULL; i++) {
        if (within_rectangle(coord, menu_bar_item_rect(items, bar, i))) {
            return i;
        }
    }

    return -1;
}

static void open_menu_bar_item(const tMenuBarItem * items, tRectangle bar, int32_t index) {
    close_context_menu();
    sOpenIndex = index;
    items[index].open(below_rect(menu_bar_item_rect(items, bar, index)));
    synthlib_request_redraw();
}

void render_menu_bar(const tMenuBarItem * items, tRectangle bar) {
    tCoord mouseCoord = {0};

    synthlib_host_mouse_coord(&mouseCoord);

    if ((sOpenIndex >= 0) && !gContextMenu.active) {
        sOpenIndex = -1;
    }
    set_rgb_colour(sBar);
    render_rectangle(mainArea, bar);

    for (int i = 0; items[i].label != NULL; i++) {
        tRectangle itemRect = menu_bar_item_rect(items, bar, i);

        // notes §1
        if ((sOpenIndex == i) || (!synthlib_host_pointer_captured() && within_rectangle(mouseCoord, itemRect))) {
            set_rgb_colour(sLit);
            render_rectangle(mainArea, itemRect);
        }
        set_rgb_colour(sInk);
        render_text(mainArea, (tRectangle){
            {
                itemRect.coord.x + MENU_BAR_ITEM_PADDING_X, itemRect.coord.y + ((itemRect.size.h - STANDARD_TEXT_HEIGHT) / 2.0)
            }, {
                BLANK_SIZE, STANDARD_TEXT_HEIGHT
            }
        }, items[i].label);
    }

    render_undo_buttons(bar, mouseCoord);
}

bool handle_menu_bar_click(const tMenuBarItem * items, tRectangle bar, tCoord coord) {
    if (!within_rectangle(coord, bar)) {
        return false;
    }
    int32_t index = menu_bar_hit_test(items, bar, coord);

    for (int r = 0; (index < 0) && (sUndo != NULL) && (r < 2); r++) {   // notes §2
        if (within_rectangle(coord, menu_bar_undo_rect(bar, r == 1))) {
            close_context_menu();
            sOpenIndex = -1;
            sUndoHeld  = ((sUndo->can != NULL) && sUndo->can(r == 1)) ? r : -1;   // notes §2: armed, acts on the release
            synthlib_request_redraw();
            return true;
        }
    }

    if (index < 0) {
        if (gContextMenu.active) {
            close_context_menu();
            sOpenIndex = -1;
            synthlib_request_redraw();
        }
        return true; // The bar's background consumes the click.
    }

    if ((index == sOpenIndex) && gContextMenu.active) {
        close_context_menu();
        sOpenIndex = -1;
        synthlib_request_redraw();
        return true;
    }
    open_menu_bar_item(items, bar, index);

    return true;
}

bool handle_menu_bar_release(tRectangle bar, tCoord coord) {
    int32_t held = sUndoHeld;

    sUndoHeld = -1;

    if ((held < 0) || (sUndo == NULL)) {
        return false;
    }

    if (within_rectangle(coord, menu_bar_undo_rect(bar, held == 1)) && (sUndo->can != NULL) && sUndo->can(held == 1) && (sUndo->step != NULL)) {
        sUndo->step(held == 1);
    }
    synthlib_request_redraw();
    return true;
}

bool menu_bar_step(const tMenuBarItem * items, tRectangle bar, int32_t by) {
    int32_t count = 0;

    while (items[count].label != NULL) {
        count++;
    }

    if ((sOpenIndex < 0) || !gContextMenu.active || (count == 0)) {
        return false;
    }
    open_menu_bar_item(items, bar, (sOpenIndex + by + count) % count);
    context_menu_select_first();
    return true;
}

static void light_label(const tMenuBarItem * items, tRectangle bar) {   // notes §3: drawn again as the pointer comes and goes
    static int32_t lit = -1;
    tCoord         at  = {0};

    synthlib_host_mouse_coord(&at);
    int32_t        now = synthlib_host_pointer_captured() ? -1 : menu_bar_hit_test(items, bar, at);

    if (now != lit) {
        lit = now;
        synthlib_request_redraw();
    }
}

void update_menu_bar_hover(const tMenuBarItem * items, tRectangle bar) {
    light_label(items, bar);

    if (sOpenIndex < 0) {
        return;
    }

    if (!gContextMenu.active) {
        sOpenIndex = -1;
        return;
    }
    static tCoord last;
    tCoord        mouseCoord = {0};

    synthlib_host_mouse_coord(&mouseCoord);

    bool          moved      = (mouseCoord.x != last.x) || (mouseCoord.y != last.y); // else the arrow keys could not leave the title under it
    int32_t       index      = menu_bar_hit_test(items, bar, mouseCoord);

    last = mouseCoord;

    if (moved && (index >= 0) && (index != sOpenIndex)) {
        open_menu_bar_item(items, bar, index);
    }
}

#ifdef __cplusplus
}
#endif
