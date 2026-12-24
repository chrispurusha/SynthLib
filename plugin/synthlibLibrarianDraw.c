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
// Notes: Docs/code-notes/synthlibLibrarian.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "inputState.h"
#include "presetPanel.h"
#include "synthlibLibrarianDraw.h"
#include "synthlibLibrarianModel.h"
#include "synthlibSimpleWindow.h"
#include "synthlibUpdate.h"
#include "utilsGraphics.h"

#define LIST_TOP          (84.0)
#define LIST_BOTTOM       (572.0)
#define LEFT_X            (20.0)
#define LEFT_W            (450.0)
#define RIGHT_X           (580.0)
#define RIGHT_W           (364.0)
#define ROW_H             (20.0)
#define ROW_TEXT          (12.0)
#define TOOLS_Y           (54.0)
#define DEEDS_Y           (586.0)
#define MESSAGE_Y         (624.0)
#define DOUBLE_CLICK_S    (0.4)
#define DRAG_FROM         (4.0)
#define KEY_RETURN        (257)
#define KEY_DOWN          (264)
#define KEY_UP            (265)

typedef enum {
    eSideInstrument = 0,
    eSidePresets,
    eSides
} tSide;

typedef enum {
    eDeedNone = 0,
    eDeedReadBank,
    eDeedReadAll,
    eDeedStop,
    eDeedOpen,
    eDeedSave,
    eDeedEarlier,                  // row: the side
    eDeedLater,
    eDeedLoad,
    eDeedRename,
    eDeedCompare,
    eDeedUndo,
    eDeedWrite,
    eDeedToPresets,
    eDeedToInstrument,
} tDeed;

static tSimpleWindow gWindow;
static int           gFrom[eSides], gTo[eSides];     // what is chosen, from 0 on both sides; gFrom where it began
static tSide         gSide;                          // the side last chosen on
static double        gX, gY, gPressX, gPressY;
static bool          gHeld;                          // a row is held down
static bool          gCarrying;
static double        gClickedAt;
static int           gClicked = -1;
static int           gCopyTo, gCopyFrom, gCopyCount; // what a question is about
static bool          gAsking;

static int low(tSide side) {
    return (gFrom[side] < gTo[side]) ? gFrom[side] : gTo[side];
}

static int chosen(tSide side) {
    return abs(gTo[side] - gFrom[side]) + 1;
}

// The presets' banks; one long list goes by the instrument's
static int bank_size(tSide side) {
    int own  = librarian_desc()->store->bankSize;
    int size = (int)preset_banks_desc(librarian_desc()->banks())->bankSize;

    return ((side == eSideInstrument) || (size > 128)) ? own : size;
}

static int rows(tSide side) {
    return (side == eSideInstrument) ? librarian_places() : librarian_presets_shown();
}

static bool idle(void) {
    return librarian_step() == eLibrarianIdle;
}

// ---- drawing --------------------------------------------------------------------------------------------------

void librarian_draw_init(void) {
    static const tSimpleList lists[eSides] = {
        {.x = LEFT_X,  .w = LEFT_W,  .top = LIST_TOP, .bottom = LIST_BOTTOM},
        {.x = RIGHT_X, .w = RIGHT_W, .top = LIST_TOP, .bottom = LIST_BOTTOM},
    };

    render_backend_init();                           // the editor has set the rest up - synthlibSimpleWindow notes §2
    simple_window_init(&gWindow, lists, eSides);
}

static void deed(bool can, tDeed what, int row, double x, double y, double w, tRgb colour, const char * label) {
    simple_button(&gWindow, can ? (int)what : (int)eDeedNone, row, x, y, w, can ? colour : gSimpleRow, label);
}

static void rectangle(double x, double y, double w, double h, tRgb colour) {
    set_rgb_colour(colour);
    render_rectangle(mainArea, (tRectangle){{x, y}, {w, h}});
}

static int row_at(tSide side, double y) {
    int row = (int)floor((y - LIST_TOP + gWindow.lists[side].scroll) / ROW_H);

    return (row < 0) ? 0 : ((row >= rows(side)) ? (rows(side) - 1) : row);
}

// Where what is carried would land: a stretch of rows on one side
static bool landing(tSide * side, int * from, int * count) {
    int at = gCarrying ? simple_window_list_at(&gWindow, gX, gY) : -1;

    if ((at < 0) || ((at == (int)gSide) && (gSide == eSidePresets))) {
        return false;
    }
    *side  = (tSide)at;
    *count = chosen(gSide);
    *from  = row_at(*side, gY);

    if ((*side == gSide) && (abs(*from - low(gSide)) < *count)) {
        return false;                                // onto itself
    }
    return true;
}

static tRgb row_colour(tSide side, int row) {
    tSide onto;
    int   from, count;

    if (landing(&onto, &from, &count) && (side == onto) && (row >= from) && (row < (from + count))) {
        return gSimpleButtonGreen;
    }

    if ((row >= low(side)) && (row < (low(side) + chosen(side)))) {
        return (side == gSide) ? (tRgb){
            0.26, 0.38, 0.56
        }
                                                          : (tRgb){
                   0.30, 0.34, 0.42
               };
    }
    return ((row / bank_size(side)) % 2) ? (tRgb){
        0.19, 0.19, 0.21
    }
                                                                    : (tRgb){
               0.22, 0.22, 0.24
           };
}

static void draw_place(int row, double y) {
    tLibrarianPlace p;
    char            twin[96] = "", label[24], name[64];
    tRgb            colour = gSimpleSoft;

    librarian_place(row, &p);

    if (p.changed) {
        snprintf(twin, sizeof(twin), "changed, not written");
        colour = gSimpleAmber;
    } else if (!p.known) {
        snprintf(twin, sizeof(twin), p.silent ? "no answer: empty?" : "not read");
    } else if (p.twin > 0) {
        librarian_preset(p.twin, label, sizeof(label), name, sizeof(name));
        snprintf(twin, sizeof(twin), "same as preset %s", label);
        colour = gSimpleGreen;
    } else if (!librarian_writable(row)) {
        snprintf(twin, sizeof(twin), "read only");
    }
    simple_text(LEFT_X + 8.0, y + 4.0, ROW_TEXT, 54.0, gSimpleSoft, p.label);
    simple_text(LEFT_X + 66.0, y + 4.0, ROW_TEXT, 210.0, p.known ? gSimpleWhite : gSimpleSoft, p.known ? p.name : "-");
    simple_text(LEFT_X + 284.0, y + 4.0, ROW_TEXT, LEFT_W - 290.0, colour, twin);
}

static void draw_preset(int row, double y) {
    char label[24], name[64];

    librarian_preset(row + 1, label, sizeof(label), name, sizeof(name));
    simple_text(RIGHT_X + 8.0, y + 4.0, ROW_TEXT, 54.0, gSimpleSoft, label);
    simple_text(RIGHT_X + 66.0, y + 4.0, ROW_TEXT, RIGHT_W - 72.0, gSimpleWhite, name);
}

static void draw_side(tSide side) {
    double x     = (side == eSideInstrument) ? LEFT_X : RIGHT_X;
    double w     = (side == eSideInstrument) ? LEFT_W : RIGHT_W;
    double first = simple_list_begin(&gWindow, side);
    int    from  = (int)fmax(0.0, (LIST_TOP - first) / ROW_H);

    for (int i = from; (i < rows(side)) && simple_list_shows(&gWindow, first + (i * ROW_H), ROW_H); i++) {
        double y = first + (i * ROW_H);

        rectangle(x, y, w, ROW_H - 1.0, row_colour(side, i));

        if (side == eSideInstrument) {
            draw_place(i, y);
        } else {
            draw_preset(i, y);
        }
    }

    simple_list_end(&gWindow, rows(side) * ROW_H);
}

static void draw_tools(void) {
    const tHardwareStoreDesc * store = librarian_desc()->store;
    bool                       free  = idle();
    char                       title[96];
    int                        n     = librarian_changes();

    snprintf(title, sizeof(title), "In the %s", store->instrument);
    simple_text(LEFT_X, 20.0, 18.0, LEFT_W, gSimpleWhite, title);
    simple_text(RIGHT_X, 20.0, 18.0, RIGHT_W, gSimpleWhite, "Presets on this computer");

    deed(free, eDeedReadBank, 0, LEFT_X, TOOLS_Y, 76.0, gSimpleButtonGrey, "Read Bank");
    deed(free, eDeedReadAll, 0, LEFT_X + 86.0, TOOLS_Y, 66.0, gSimpleButtonGrey, "Read All");
    deed(free, eDeedOpen, 0, LEFT_X + 172.0, TOOLS_Y, 76.0, gSimpleButtonGrey, "Open File");
    deed(free, eDeedSave, 0, LEFT_X + 258.0, TOOLS_Y, 76.0, gSimpleButtonGrey, "Save File");
    deed(true, eDeedEarlier, eSideInstrument, LEFT_X + LEFT_W - 100.0, TOOLS_Y, 45.0, gSimpleButtonGrey, "< Bank");
    deed(true, eDeedLater, eSideInstrument, LEFT_X + LEFT_W - 47.0, TOOLS_Y, 45.0, gSimpleButtonGrey, "Bank >");
    deed(true, eDeedEarlier, eSidePresets, RIGHT_X + RIGHT_W - 100.0, TOOLS_Y, 45.0, gSimpleButtonGrey, "< Bank");
    deed(true, eDeedLater, eSidePresets, RIGHT_X + RIGHT_W - 47.0, TOOLS_Y, 45.0, gSimpleButtonGrey, "Bank >");

    deed(free, eDeedToPresets, 0, 490.0, 270.0, 70.0, gSimpleButtonGrey, "Copy >");
    deed(free, eDeedToInstrument, 0, 490.0, 300.0, 70.0, gSimpleButtonGrey, "< Copy");

    deed(true, eDeedLoad, 0, LEFT_X, DEEDS_Y, 96.0, gSimpleButtonGrey, "Load in Editor");
    deed(free && (chosen(gSide) == 1), eDeedRename, 0, LEFT_X + 106.0, DEEDS_Y, 66.0, gSimpleButtonGrey, "Rename");
    deed((chosen(eSideInstrument) == 1) && (chosen(eSidePresets) == 1), eDeedCompare, 0, LEFT_X + 182.0, DEEDS_Y, 70.0, gSimpleButtonGrey, "Compare");
    deed(free && (n > 0), eDeedUndo, 0, LEFT_X + 262.0, DEEDS_Y, 100.0, gSimpleButtonGrey, "Undo Changes");

    if (!free) {
        deed(librarian_step() != eLibrarianAsking, eDeedStop, 0, RIGHT_X + RIGHT_W - 150.0, DEEDS_Y, 148.0, gSimpleButtonRed, "Stop");
    } else {
        snprintf(title, sizeof(title), (n > 0) ? "Write %d %s" : "Write", n, (n == 1) ? "Change" : "Changes");
        deed(n > 0, eDeedWrite, 0, RIGHT_X + RIGHT_W - 150.0, DEEDS_Y, 148.0, gSimpleButtonAmber, title);
    }
}

// Two lines at most
static void draw_message(void) {
    bool         bad      = false;
    const char * message  = librarian_message(&bad);
    double       progress = librarian_progress();
    double       room     = (progress >= 0.0) ? 640.0 : 920.0;
    size_t       n        = strlen(message);
    char         line[700];

    snprintf(line, sizeof(line), "%s", message);

    while ((n > 0) && (get_text_width(line, 13.0, eNoCache) > room)) {
        while ((n > 0) && (line[n - 1] != ' ')) {
            n--;
        }

        if (n > 0) {
            line[--n] = '\0';
        }
    }
    simple_text(LEFT_X, MESSAGE_Y, 13.0, room, bad ? gSimpleAmber : gSimpleWhite, line);

    if ((n > 0) && (message[n] == ' ')) {
        simple_text(LEFT_X, MESSAGE_Y + 18.0, 13.0, room, bad ? gSimpleAmber : gSimpleWhite, &message[n + 1]);
    }

    if (progress >= 0.0) {
        rectangle(RIGHT_X + RIGHT_W - 250.0, MESSAGE_Y + 1.0, 250.0, 12.0, (tRgb){0.16, 0.16, 0.18});
        rectangle(RIGHT_X + RIGHT_W - 250.0, MESSAGE_Y + 1.0, 250.0 * fmin(progress, 1.0), 12.0, gSimpleGreen);
        librarian_remaining(line, sizeof(line));
        simple_text(RIGHT_X + RIGHT_W - 250.0, MESSAGE_Y + 18.0, 12.0, 250.0, gSimpleSoft, line);
    }
}

// Near a list's edge, what is carried scrolls it
static void scroll_carried(void) {
    tSide side = (gX < RIGHT_X) ? eSideInstrument : eSidePresets;

    if (gCarrying && (gY > (LIST_TOP - 30.0)) && (gY < (LIST_TOP + 14.0))) {
        simple_window_scroll(&gWindow, gWindow.lists[side].x + 1.0, LIST_TOP + 1.0, -8.0);
    } else if (gCarrying && (gY > (LIST_BOTTOM - 14.0)) && (gY < (LIST_BOTTOM + 30.0))) {
        simple_window_scroll(&gWindow, gWindow.lists[side].x + 1.0, LIST_TOP + 1.0, 8.0);
    }
}

void librarian_draw_frame(void * user, int pixelWidth, int pixelHeight) {
    (void)user;

    if (!simple_window_begin(&gWindow, pixelWidth, pixelHeight, SYNTHLIB_LIBRARIAN_W)) {
        return;
    }
    scroll_carried();
    draw_tools();
    draw_side(eSideInstrument);
    draw_side(eSidePresets);
    draw_message();

    if (gCarrying) {
        char text[32];

        snprintf(text, sizeof(text), "%d %s", chosen(gSide), (chosen(gSide) == 1) ? "sound" : "sounds");
        rectangle(gX + 10.0, gY + 6.0, 72.0, 18.0, gSimpleButtonGreen);
        simple_text(gX + 16.0, gY + 9.0, ROW_TEXT, 64.0, gSimpleWhite, text);
    }
    simple_window_end();
}

// ---- what the buttons do --------------------------------------------------------------------------------------

static void copy_answered(int choice) {
    gAsking = false;

    if (choice == 0) {
        (void)librarian_to_presets(gCopyFrom, gCopyTo + 1, gCopyCount);
    }
}

// Presets are written at once, so it asks; past the last bank there is nothing to replace
static void copy_to_presets(int from, int to, int count) {
    char title[96], message[2200] = "", label[24], name[64];
    int  at = 0;

    if (gAsking || !idle()) {
        return;
    }
    gAsking    = true;
    gCopyFrom  = from;
    gCopyTo    = to;
    gCopyCount = count;

    for (int i = 0; (i < count) && (i < 10); i++) {
        tLibrarianPlace p;

        librarian_place(from + i, &p);
        librarian_preset(to + i + 1, label, sizeof(label), name, sizeof(name));
        at += snprintf(message + at, sizeof(message) - (size_t)at, "%s: \"%s\" replaces \"%s\"\n", label, p.name, name);
    }

    if (count > 10) {
        (void)snprintf(message + at, sizeof(message) - (size_t)at, "and %d more.", count - 10);
    }
    snprintf(title, sizeof(title), "Copy %d %s to the presets on this computer?", count, (count == 1) ? "sound" : "sounds");
    synthlib_update_native_dialog(title, message, "Copy", "Cancel", NULL, copy_answered);
}

static void named(const char * name) {
    if (gSide == eSideInstrument) {
        librarian_rename(gFrom[eSideInstrument], name);
    } else if (!librarian_rename_preset(gFrom[eSidePresets] + 1, name)) {
        synthlib_update_native_dialog("Rename", "That preset cannot be renamed here.", "OK", NULL, NULL, NULL);
    }
}

static void rename_chosen(void) {
    const tHardwareStoreDesc * store = librarian_desc()->store;
    char                       label[24], name[64];
    tLibrarianPlace            p;

    if (gSide == eSidePresets) {
        librarian_preset(gFrom[eSidePresets] + 1, label, sizeof(label), name, sizeof(name));
        synthlib_librarian_ask_name("Rename the preset", name, preset_banks_desc(librarian_desc()->banks())->nameLength, named);
        return;
    }
    librarian_place(gFrom[eSideInstrument], &p);

    if (p.known && librarian_writable(gFrom[eSideInstrument])) {
        synthlib_librarian_ask_name("Rename the sound", p.name, store->nameLength, named);
    }
}

static void load_chosen(void) {
    uint8_t preset[LIBRARIAN_PRESET_MAX];

    if (gSide == eSidePresets) {
        preset_panel_load(low(eSidePresets) + 1);
    } else if (librarian_get(low(eSideInstrument), preset)) {
        preset_panel_play(preset);
    }
}

static void compare_chosen(void) {
    uint8_t         a[LIBRARIAN_PRESET_MAX], b[LIBRARIAN_PRESET_MAX];
    char            title[300], list[2400], label[24], name[64];
    tLibrarianPlace p;

    librarian_place(gFrom[eSideInstrument], &p);
    librarian_preset(gFrom[eSidePresets] + 1, label, sizeof(label), name, sizeof(name));

    if (!librarian_get(gFrom[eSideInstrument], a)) {
        synthlib_update_native_dialog("Compare", "Read that place first.", "OK", NULL, NULL, NULL);
        return;
    }
    librarian_get_preset(gFrom[eSidePresets] + 1, b);

    int             n = librarian_differences(a, b, list, sizeof(list));

    snprintf(title, sizeof(title), (n == 0) ? "%s \"%s\" and preset %s \"%s\" have the same settings" : "%s \"%s\" / preset %s \"%s\": %d settings differ",
             p.label, p.name, label, name, n);
    synthlib_update_native_dialog(title, list, "OK", NULL, NULL, NULL);
}

static void opened(const char * path) {
    (void)librarian_open_file(path);
}

static void save_answered(const char * path) {
    bool some = chosen(eSideInstrument) > 1;

    (void)librarian_save_file(path, some ? low(eSideInstrument) : 0, some ? chosen(eSideInstrument) : librarian_places());
}

static void undo_answered(int choice) {
    if (choice == 0) {
        librarian_undo(low(eSideInstrument), chosen(eSideInstrument));
    } else if (choice == 1) {
        librarian_undo(0, librarian_places());
    }
}

static void turn_bank(tSide side, int by) {
    int size = bank_size(side);
    int here = (int)((gWindow.lists[side].scroll + (ROW_H * 0.5)) / ROW_H);
    int bank = (here / size) + (((by < 0) && ((here % size) != 0)) ? 0 : by);
    int last = (rows(side) - 1) / size;

    bank = (bank < 0) ? 0 : ((bank > last) ? last : bank);
    simple_list_reveal(&gWindow, side, bank * size * ROW_H, ROW_H, true);
}

// The bank with what is chosen when that shows, else the one at the top of the list
static int bank_shown(void) {
    double top  = gWindow.lists[eSideInstrument].scroll;
    double y    = low(eSideInstrument) * ROW_H;
    int    from = ((y >= (top - ROW_H)) && (y < (top + LIST_BOTTOM - LIST_TOP))) ? low(eSideInstrument) : (int)(top / ROW_H);

    return from / bank_size(eSideInstrument);
}

static void act(const tSimpleHit * hit) {
    int size = bank_size(eSideInstrument);

    switch ((tDeed)hit->kind) {
        case eDeedNone:
            break;

        case eDeedReadBank:
            librarian_read(bank_shown() * size, size);
            break;

        case eDeedReadAll:
            librarian_read(0, librarian_places());
            break;

        case eDeedStop:
            librarian_stop();
            break;

        case eDeedOpen:
            synthlib_librarian_ask_open(opened);
            break;

        case eDeedSave:
            synthlib_librarian_ask_save(librarian_desc()->store->instrument, save_answered);
            break;

        case eDeedEarlier:
            turn_bank((tSide)hit->row, -1);
            break;

        case eDeedLater:
            turn_bank((tSide)hit->row, 1);
            break;

        case eDeedLoad:
            load_chosen();
            break;

        case eDeedRename:
            rename_chosen();
            break;

        case eDeedCompare:
            compare_chosen();
            break;

        case eDeedUndo:
            synthlib_update_native_dialog("Undo changes?", "Go back to what the instrument had when it was last read.", "Those Chosen", "All", "Cancel", undo_answered);
            break;

        case eDeedWrite:
            librarian_write();
            break;

        case eDeedToPresets:
            copy_to_presets(low(eSideInstrument), low(eSidePresets), chosen(eSideInstrument));
            break;

        case eDeedToInstrument:
            librarian_to_instrument(low(eSidePresets) + 1, low(eSideInstrument), chosen(eSidePresets));
            break;
    }
}

// ---- the pointer and the keys ---------------------------------------------------------------------------------

bool librarian_draw_press(void * user, double x, double y) {
    (void)user;
    gX = x;
    gY = y;

    if (simple_window_press_bar(&gWindow, x, y)) {
        return true;
    }
    const tSimpleHit * hit    = simple_window_hit(&gWindow, x, y);
    int                side   = simple_window_list_at(&gWindow, x, y);

    if (hit != NULL) {
        tSimpleHit pressed = *hit;

        act(&pressed);
        return false;
    }

    if ((side < 0) || (rows((tSide)side) == 0)) {
        return false;
    }
    int                row    = row_at((tSide)side, y);
    bool               inside = (row >= low((tSide)side)) && (row < (low((tSide)side) + chosen((tSide)side)));
    bool               twice  = (gClicked == ((row * eSides) + side)) && ((hardware_link_seconds() - gClickedAt) < DOUBLE_CLICK_S);

    gSide      = (tSide)side;
    gClicked   = (row * eSides) + side;
    gClickedAt = hardware_link_seconds();

    if (shift_modifier_held()) {
        gTo[side] = row;
        return false;
    }

    if (!inside || (chosen(gSide) == 1)) {
        gFrom[side] = gTo[side] = row;              // pressed within several, they may be about to be carried
    }

    if (twice) {
        gFrom[side] = gTo[side] = row;
        load_chosen();
        return false;
    }
    gHeld      = true;
    gPressX    = x;
    gPressY    = y;
    return true;
}

bool librarian_draw_keeps_pointer(void * user) {
    (void)user;
    return true;
}

void librarian_draw_drag_to(void * user, double x, double y) {
    (void)user;
    gX = x;
    gY = y;

    if (gWindow.dragging >= 0) {
        simple_window_drag_bar(&gWindow, y);
    } else if (gHeld && (hypot(x - gPressX, y - gPressY) > DRAG_FROM)) {
        gCarrying = idle();
    }
}

void librarian_draw_release(void * user, double x, double y) {
    tSide side;
    int   from, count;

    (void)user;
    gX               = x;
    gY               = y;

    if (landing(&side, &from, &count)) {
        if (side == gSide) {
            librarian_swap(low(gSide), from, count);
        } else if (side == eSideInstrument) {
            librarian_to_instrument(low(gSide) + 1, from, count);
        } else {
            copy_to_presets(low(gSide), from, count);
        }
    } else if (gHeld && !gCarrying) {
        gFrom[gSide] = gTo[gSide] = row_at(gSide, gPressY);
    }
    gHeld            = false;
    gCarrying        = false;
    gWindow.dragging = -1;
}

void librarian_draw_pointer(double x, double y) {
    gX = x;
    gY = y;
}

void librarian_draw_scroll(void * user, double x, double y, double dy) {
    (void)user;
    simple_window_scroll(&gWindow, x, y, dy);
}

bool librarian_draw_key(void * user, int glfwKey, unsigned int codepoint, bool isRepeat) {
    int to = gTo[gSide] + ((glfwKey == KEY_DOWN) ? 1 : -1);

    (void)user;
    (void)codepoint;
    (void)isRepeat;

    if (glfwKey == KEY_RETURN) {
        load_chosen();
        return true;
    }

    if (((glfwKey != KEY_DOWN) && (glfwKey != KEY_UP)) || (to < 0) || (to >= rows(gSide))) {
        return false;
    }
    gTo[gSide]   = to;
    gFrom[gSide] = shift_modifier_held() ? gFrom[gSide] : to;
    simple_list_reveal(&gWindow, gSide, to * ROW_H, ROW_H, false);
    return true;
}
