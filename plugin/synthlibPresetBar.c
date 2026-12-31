/*
 * SynthLib - the preset bar on a panel: Prev, Next, Load, the name and its slot, and the Presets menu.
 *
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If not, see
 * <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/synthlibPresetBar.c.md - "// notes §k" refers there.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "synthlibDefs.h"
#include "synthlibTypes.h"
#include "synthlibPanelUi.h"
#include "synthlibNameField.h"
#include "utilsGraphics.h"
#include "geometry.h"
#include "contextMenu.h"
#include "buttonPress.h"
#include "bankBrowser.h"
#include "presetBanks.h"
#include "alertDialog.h"

#include "synthlibPresetBar.h"

#define BAR_X          (300.0)   // as the AllAlikes' patch bar
#define BAR_Y          (32.0)    // the panel's title row
#define ROW_STEP       (20.0)    // notes §4: the second row's, under the first
#define BUTTON_H       (14.0)
#define GAP            (6.0)
#define NAME_SIZING    "WWWWWWWWWWWW" // notes §1
#define MAX_EXTRA      (65536)        // a list with more is not shown
#define ROWS           (2)

typedef struct {            // notes §4: a row: a list's Prev, Next, Load and name
    tSynthLibNameField name;
    char               nameText[SLP_NAME + 1];
    const tSlpDesc *   shownList; // the list and slot the name was taken from
    int                shownSlot;
    tRectangle         prev, next, load;
    const tSlpDesc *   storeList;
    int                storeTo;
} tRow;

static const tSlpBarHost * gHost;
static const tSlpDesc *    (*gBank)(void * user, int index, const char ** name);
static void                (*gBefore)(void * user, const tSlpDesc * list);     // notes §7
static void                (*gAfter)(void * user, const tSlpDesc * list);
static void *              gUser;
static tRow                gRow[ROWS] = {{.shownSlot = -1}, {.shownSlot = -1}};
static tBankBrowserItem    gItems[SLP_LISTS * SLP_SLOTS];
static char                gItemNames[SLP_LISTS * SLP_SLOTS][SLP_NAME + 8];
static int                 gBrowsing;     // the row the browser was opened for
static const char *        gBankNames[SLP_LISTS];
static bool                gOwnNames;     // notes §10
static int                 gFirstSlot = 1;
static uint8_t             gExtraNow[MAX_EXTRA], gExtraThen[MAX_EXTRA];

void slpb_init(const tSlpBarHost * host) {
    gHost = host;
}

void slpb_set_banks(const tSlpDesc * (*bank)(void * user, int index, const char ** name)) {
    gBank = bank;
}

void slpb_use_bank_names(int firstSlot) {
    gOwnNames  = true;
    gFirstSlot = firstSlot;
}

void slpb_set_around(void ( *before )(void * user, const tSlpDesc * list), void (*after)(void * user, const tSlpDesc * list)) {
    gBefore = before;
    gAfter  = after;
}

static const tSlpDesc * fitting(const tSlpDesc * d) {
    return ((d != NULL) && (d->extraSize <= MAX_EXTRA)) ? d : NULL;
}

static const tSlpDesc * list(int row) {
    if ((gHost == NULL) || (gUser == NULL)) {
        return NULL;
    }
    return fitting((row == 0) ? gHost->list(gUser) : ((gHost->second != NULL) ? gHost->second(gUser) : NULL));
}

static const tSlpDesc * bank_at(int row, int index, const char ** name) {   // notes §6; one list is bank A
    if ((row == 0) && (gHost != NULL) && (gBank != NULL)) {
        return (index < SLP_LISTS) ? fitting(gBank(gUser, index, name)) : NULL;
    }
    return (index == 0) ? list(row) : NULL;
}

static bool banked(int row) {
    return bank_at(row, 1, NULL) != NULL;
}

static const char * slot_label(int row, const tSlpDesc * d, int slot) {   // "A001"
    static char  label[48];
    char         letters[8];
    const char * name = NULL;
    int          bank = 0;

    while ((bank_at(row, bank, NULL) != NULL) && (bank_at(row, bank, NULL) != d)) {
        bank++;
    }

    if (gOwnNames && (row == 0) && (bank_at(row, bank, &name) != NULL) && (name != NULL)) {
        snprintf(label, sizeof(label), "%.32s %03d", name, slot - 1 + gFirstSlot);
        return label;
    }
    preset_banks_letters((bank_at(row, bank, NULL) != NULL) ? bank + 1 : 1, letters, sizeof(letters));
    snprintf(label, sizeof(label), "%s%03d", letters, slot);
    return label;
}

static int current(const tSlpDesc * d) {
    return (d != NULL) ? gHost->current(gUser, d) : 0;
}

static void capture(const tSlpDesc * d, double * values, void * extra) {   // the sound as it is, in the list's order
    const double * now = synthlib_panel_ui_values();

    for (uint32_t i = 0; i < d->idCount; i++) {
        values[i] = now[d->ids[i]];
    }

    if ((d->extraSize > 0) && (gHost->readExtra != NULL)) {
        gHost->readExtra(gUser, d, extra);
    }
}

// notes §2: through the host, as a hand on each control would, so it is undone and recorded the same way
static void load(int row, const tSlpDesc * d, int slot) {
    static tSlpPreset p;

    if ((d == NULL) || (slp_get(d, slot - 1, true, &p, (d->extraSize > 0) ? gExtraThen : NULL) == eSlpEmpty)) {
        return;
    }

    if (gBefore != NULL) {
        gBefore(gUser, d);
    }
    const double *    now = synthlib_panel_ui_values();

    for (uint32_t i = 0; i < d->idCount; i++) {
        if (fabs(now[d->ids[i]] - p.values[i]) > 1e-9) {
            synthlib_panel_ui_edit(gUser, d->ids[i], p.values[i]);
        }
    }

    if ((d->extraSize > 0) && (gHost->writeExtra != NULL)) {
        gHost->writeExtra(gUser, d, gExtraThen);
    }

    if (gAfter != NULL) {
        gAfter(gUser, d);
    }
    gHost->setCurrent(gUser, d, slot);
    snprintf(gRow[row].nameText, sizeof(gRow[row].nameText), "%s", p.name);
    gRow[row].shownList = d;
    gRow[row].shownSlot = slot;
}

static bool edited(const tSlpDesc * d, int slot) {   // notes §3: differs from the slot it came from
    static tSlpPreset p;
    static double     values[SLP_MAX_IDS];
    void *            then = (d->extraSize > 0) ? gExtraThen : NULL;

    if (slp_get(d, slot - 1, false, &p, then) <= eSlpEmpty) {
        return false;
    }
    capture(d, values, gExtraNow);

    for (uint32_t i = 0; i < d->idCount; i++) {
        if (fabs(values[i] - p.values[i]) > 1e-6) {
            return true;
        }
    }

    return (then != NULL) && (memcmp(gExtraNow, gExtraThen, d->extraSize) != 0);
}

static uint32_t fill_items(int row, bool all);

static void step_banks(int row, int direction) {   // notes §6: as the browser lists them
    static uint32_t          order[SLP_LISTS * SLP_SLOTS];
    const tSlpDesc *         d     = list(row);
    int                      slot  = current(d);
    int                      count = (int)fill_items(row, false);
    int                      at    = -1;

    if (count == 0) {
        return;
    }
    bank_browser_sorted_order(gItems, (uint32_t)count, gBankNames, SLP_LISTS, bank_browser_sort_mode(), order);

    for (int i = 0; (slot > 0) && (i < count) && (at < 0); i++) {
        const tBankBrowserItem * item = &gItems[order[i]];

        if (((int)item->location1Indexed == slot) && (bank_at(row, (int)item->bank1Indexed - 1, NULL) == d)) {
            at = i;
        }
    }

    at = (at < 0) ? ((direction > 0) ? 0 : count - 1) : ((at + direction + count) % count);
    const tBankBrowserItem * to    = &gItems[order[at]];

    load(row, bank_at(row, (int)to->bank1Indexed - 1, NULL), (int)to->location1Indexed);
}

static void step(int row, int direction) {   // through the filled slots, wrapping; from none, Next is the first
    const tSlpDesc * d  = list(row);
    int              at = current(d);

    if (banked(row)) {
        step_banks(row, direction);
        return;
    }

    for (int n = 0; (d != NULL) && (n < SLP_SLOTS); n++) {
        at = (at < 1) ? ((direction > 0) ? 1 : SLP_SLOTS) : (((at - 1 + direction + SLP_SLOTS) % SLP_SLOTS) + 1);

        if (slp_get(d, at - 1, true, NULL, NULL) != eSlpEmpty) {
            load(row, d, at);
            return;
        }
    }
}

static void on_rename0(void * context, const char * name) {
    (void)context;
    snprintf(gRow[0].nameText, sizeof(gRow[0].nameText), "%s", name);
}

static void on_rename1(void * context, const char * name) {
    (void)context;
    snprintf(gRow[1].nameText, sizeof(gRow[1].nameText), "%s", name);
}

static const char * shown_name(int row, const tSlpDesc * d) {   // the slot's, unless renamed since
    static tSlpPreset p;
    tRow *            r    = &gRow[row];
    int               slot = current(d);

    if ((d != r->shownList) || (slot != r->shownSlot)) {
        r->shownList   = d;
        r->shownSlot   = slot;
        r->nameText[0] = 0;

        if ((slot > 0) && (slp_get(d, slot - 1, true, &p, NULL) != eSlpEmpty)) {
            snprintf(r->nameText, sizeof(r->nameText), "%s", p.name);
        }
    }
    return r->nameText;
}

void slpb_set_name(const char * name) {   // notes §9
    if (name == NULL) {
        gRow[0].shownSlot = -1;
        return;
    }

    if (gHost != NULL) {   // so that the slot's is not taken after it
        (void)shown_name(0, list(0));
    }
    snprintf(gRow[0].nameText, sizeof(gRow[0].nameText), "%s", name);
}

static tRectangle held_button(const tRectangle * r, const char * text) {
    tRgb colour = (tRgb)RGB_GREY_7;

    return draw_button(mainArea, *r, text, synthlib_button_held(r) ? synthlib_button_held_colour(colour) : colour);
}

static void draw_row(int row) {
    const tSlpDesc * d = list(row);
    tRow *           r = &gRow[row];
    double           y = BAR_Y + (row * ROW_STEP);
    char             label[48];

    if (d == NULL) {
        return;
    }
    double           x = (gHost->x > 0.0) ? gHost->x : BAR_X;   // notes §5
    r->prev           = (tRectangle){{
                                         x, y
                                     }, {
                                         52.0, BUTTON_H
                                     }
    };
    r->next           = (tRectangle){{
                                         x + 58.0, y
                                     }, {
                                         52.0, BUTTON_H
                                     }
    };
    r->load           = (tRectangle){{
                                         x + 116.0, y
                                     }, {
                                         56.0, BUTTON_H
                                     }
    };
    held_button(&r->prev, "< Prev");
    held_button(&r->next, "Next >");
    held_button(&r->load, "Load...");

    r->name.maxLength = SLP_NAME;
    r->name.capitals  = false;
    r->name.commit    = (row == 0) ? on_rename0 : on_rename1;
    synthlib_name_field_draw(&r->name, mainArea, r->load.coord.x + draw_button_bounds(r->load).size.w + (2.0 * GAP), y, BUTTON_H, NAME_SIZING, shown_name(row, d));

    int slot = current(d);

    if (slot > 0) {
        bool changed = edited(d, slot);

        snprintf(label, sizeof(label), (row == 0) ? "%s %s%s" : "%.3s %s%s", d->noun, slot_label(row, d, slot), changed ? "*" : "");   // notes §4
        set_rgb_colour(changed ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_5);
    } else {
        snprintf(label, sizeof(label), (row == 0) ? "%s" : "%.3s", d->noun);
        set_rgb_colour((tRgb)RGB_GREY_5);
    }
    render_text(mainArea, (tRectangle){{x - 8.0 - get_text_width(label, 11.0, eNoCache), y + 2.0}, {0.0, 11.0}}, label);   // notes §1: before Prev
}

void slpb_draw(void * user) {
    gUser = user;

    for (int row = 0; row < ROWS; row++) {
        draw_row(row);
    }
}

// ---- The browser ---------------------------------------------------------------------------------------------

static uint32_t fill_items(int row, bool all) {   // every bank's filled slots, or all for a store
    static tSlpPreset p;
    const tSlpDesc *  d;
    uint32_t          n = 0;

    for (int b = 0; b < SLP_LISTS; b++) {
        gBankNames[b] = "";
    }

    for (int b = 0; (d = bank_at(row, b, &gBankNames[b])) != NULL; b++) {
        for (int slot = 0; slot < SLP_SLOTS; slot++) {
            int kind = slp_get(d, slot, true, &p, NULL);

            if ((kind == eSlpEmpty) && !all) {
                continue;
            }
            snprintf(gItemNames[n], sizeof(gItemNames[n]), "%s", (kind == eSlpEmpty) ? "(empty)" : p.name);
            gItems[n] = (tBankBrowserItem){
                gItemNames[n], (uint8_t)b, (uint32_t)b + 1, (uint32_t)slot + 1
            };
            n++;
        }
    }

    return n;
}

static void open_browser(int row, const char * verb, const char * message, const char * button, bool all, tBankBrowserCallback done) {
    const tSlpDesc * d     = list(row);
    uint32_t         names = banked(row) ? SLP_LISTS : 0;
    char             title[48];

    if (d != NULL) {
        gBrowsing = row;
        snprintf(title, sizeof(title), "%s %s", verb, d->noun);
        open_bank_browser_lettered(title, message, button, gItems, fill_items(row, all), names ? gBankNames : NULL, names, (names && gOwnNames) ? (uint32_t)gFirstSlot : 1, done);

        if (names && gOwnNames) {
            bank_browser_name_banks();
        }
    }
}

static void on_load(bool confirmed, uint32_t bank, uint32_t location) {
    if (confirmed) {
        load(gBrowsing, bank_at(gBrowsing, (int)bank - 1, NULL), (int)location);
    }
}

static void store_now(void) {
    static double    values[SLP_MAX_IDS];
    tRow *           r = &gRow[gBrowsing];
    const tSlpDesc * d = r->storeList;

    if (d == NULL) {
        return;
    }
    capture(d, values, gExtraNow);
    slp_store(d, r->storeTo - 1, r->nameText, values, (d->extraSize > 0) ? gExtraNow : NULL);
    gHost->setCurrent(gUser, d, r->storeTo);
    r->shownList = d;
    r->shownSlot = r->storeTo;
}

static void on_store_confirmed(bool confirmed) {
    if (confirmed) {
        store_now();
    }
}

static void on_store(bool confirmed, uint32_t bank, uint32_t location) {
    static tSlpPreset p;
    char              message[160];
    tRow *            r = &gRow[gBrowsing];
    const tSlpDesc *  d = bank_at(gBrowsing, (int)bank - 1, NULL);

    if (!confirmed || (d == NULL)) {
        return;
    }
    r->storeList = d;
    r->storeTo   = (int)location;

    if (slp_get(d, r->storeTo - 1, true, &p, NULL) == eSlpEmpty) {
        store_now();
        return;
    }
    snprintf(message, sizeof(message), "Store over %s %s?", slot_label(gBrowsing, d, r->storeTo), p.name);
    show_confirm("Store", message, "Store", on_store_confirmed);
}

static void open_load(int row) {
    char message[96], letters[8];
    int  n = (list(row) != NULL) ? (int)fill_items(row, false) : 0;

    if (gOwnNames && banked(row)) {
        snprintf(message, sizeof(message), "The banks as the instrument has them.");
    } else if ((n > 0) && (gItems[n - 1].bank1Indexed > 1)) {   // to the last with anything in it
        preset_banks_letters((int)gItems[n - 1].bank1Indexed, letters, sizeof(letters));
        snprintf(message, sizeof(message), "A001-%s%03d, as banks A-%s of %d.", letters, SLP_SLOTS, letters, SLP_SLOTS);
    } else {
        snprintf(message, sizeof(message), "The factory's first; a stored one in their place, or after them.");
    }
    open_browser(row, "Load", message, "Load", false, on_load);

    for (int b = 0; bank_at(row, b, NULL) != NULL; b++) {   // notes §11: at the sound playing
        if ((bank_at(row, b, NULL) == list(row)) && (current(list(row)) > 0)) {
            bank_browser_show((uint32_t)b + 1, (uint32_t)current(list(row)));
            break;
        }
    }
}

// ---- Presses and keys -----------------------------------------------------------------------------------------

bool slpb_press(void * user, tCoord at) {
    gUser = user;

    for (int row = 0; row < ROWS; row++) {
        tRow *             r         = &gRow[row];
        const tRectangle * buttons[] = {&r->prev, &r->next, &r->load};

        if (list(row) == NULL) {
            continue;
        }

        if (synthlib_name_field_press(&r->name, at, r->nameText)) {
            return true;
        }

        for (int i = 0; i < 3; i++) {
            if (within_rectangle(at, draw_button_bounds(*buttons[i]))) {
                if (i < 2) {   // Prev and Next repeat while held
                    synthlib_button_press_repeating(buttons[i]);
                } else {
                    synthlib_button_press(buttons[i]);
                }
                return true;
            }
        }
    }

    return false;
}

bool slpb_release(void * user, const void * held, tCoord at) {
    gUser = user;

    for (int row = 0; row < ROWS; row++) {
        tRow * r = &gRow[row];

        if (synthlib_button_clicked(held, &r->prev, draw_button_bounds(r->prev), at)) {
            step(row, -1);
            return true;
        } else if (synthlib_button_clicked(held, &r->next, draw_button_bounds(r->next), at)) {
            step(row, 1);
            return true;
        } else if (synthlib_button_clicked(held, &r->load, draw_button_bounds(r->load), at)) {
            open_load(row);
            return true;
        } else if ((held == &r->prev) || (held == &r->next) || (held == &r->load)) {
            return true;
        }
    }

    return false;
}

bool slpb_key(void * user, int glfwKey, unsigned int codepoint) {
    gUser = user;
    return synthlib_name_field_key(&gRow[0].name, glfwKey, codepoint) || synthlib_name_field_key(&gRow[1].name, glfwKey, codepoint);
}

// ---- The Presets menu - notes §4: a row's items, the second row's under its own name ---------------------------

static void action_load(int row) {
    open_load(row);
}

static void action_store(int row) {
    open_browser(row, "Store", "The slot to store it as it is now into, under the name shown.", "Store...", true, on_store);
}

static void action_rename(int row) {
    synthlib_name_field_begin(&gRow[row].name, gRow[row].nameText);
}

static void action_revert(int row) {
    load(row, list(row), current(list(row)));
}

static void on_forget_confirmed(bool confirmed) {
    const tSlpDesc * d = gRow[gBrowsing].storeList;

    if (confirmed && (d != NULL)) {
        slp_forget(d, gRow[gBrowsing].storeTo - 1);
        gRow[gBrowsing].shownSlot = -1;   // the name again from the slot
    }
}

static void action_forget(int row) {
    const tSlpDesc * d = list(row);
    char             message[200];

    gBrowsing           = row;
    gRow[row].storeList = d;
    gRow[row].storeTo   = current(d);
    snprintf(message, sizeof(message), "Remove the stored %s%s?", slot_label(row, d, gRow[row].storeTo),
             ((uint32_t)gRow[row].storeTo <= d->factoryCount) ? ", bringing back the factory's" : "");
    show_confirm("Remove", message, "Remove", on_forget_confirmed);
}

#define ROW_ACTIONS(r)                                                \
   static void action_load ## r(int i) {(void)i; action_load(r);}     \
   static void action_store ## r(int i) {(void)i; action_store(r);}   \
   static void action_rename ## r(int i) {(void)i; action_rename(r);} \
   static void action_revert ## r(int i) {(void)i; action_revert(r);} \
   static void action_forget ## r(int i) {(void)i; action_forget(r);}
ROW_ACTIONS(0)
ROW_ACTIONS(1)

static const struct {
    void (*load)(int), (*store)(int), (*rename)(int), (*revert)(int), (*forget)(int);
} kRowActions[ROWS] = {
    {action_load0, action_store0, action_rename0, action_revert0, action_forget0},
    {action_load1, action_store1, action_rename1, action_revert1, action_forget1},
};

static int row_items(int row, tMenuItem * items, char labels[5][48]) {   // a row's items, its noun in each
    const tSlpDesc * d    = list(row);
    int              n    = 0;
    int              slot = current(d);

    if (d == NULL) {
        return 0;
    }
    snprintf(labels[0], 48, "Load %s...", d->noun);
    snprintf(labels[1], 48, "Store %s to...", d->noun);
    snprintf(labels[2], 48, "Rename %s...", d->noun);
    snprintf(labels[3], 48, "Revert %s to Stored", d->noun);
    snprintf(labels[4], 48, "Remove Stored %s...", d->noun);
    items[n++] = (tMenuItem){
        labels[0], (tRgb)RGB_GREY_3, kRowActions[row].load, 0, NULL, 0, 0.0, NULL
    };
    items[n++] = (tMenuItem){
        labels[1], (tRgb)RGB_GREY_3, kRowActions[row].store, 0, NULL, 0, 0.0, NULL
    };
    items[n++] = (tMenuItem){
        labels[2], (tRgb)RGB_GREY_3, kRowActions[row].rename, 0, NULL, 0, 0.0, NULL
    };

    if (slot > 0) {
        items[n++] = (tMenuItem){
            labels[3], (tRgb)RGB_GREY_3, kRowActions[row].revert, 0, NULL, 0, 0.0, NULL
        };

        if (slp_get(d, slot - 1, true, NULL, NULL) == eSlpUser) {
            items[n++] = (tMenuItem){
                labels[4], (tRgb)RGB_GREY_3, kRowActions[row].forget, 0, NULL, 0, 0.0, NULL
            };
        }
    }
    return n;
}

void slpb_load(void * user, int bank, int slot) {
    gUser = user;

    if ((bank >= 0) && (slot >= 1) && (slot <= SLP_SLOTS)) {
        load(0, bank_at(0, bank, NULL), slot);
    }
}

void slpb_load_second(void * user, int slot) {
    gUser = user;

    if ((slot >= 1) && (slot <= SLP_SLOTS)) {
        load(1, list(1), slot);
    }
}

void slpb_open_store(void * user) {
    gUser = user;
    action_store(0);
}

void slpb_open_menu(tCoord anchor) {
    static tMenuItem items[11];
    static char      labels[ROWS][5][48];
    int              n = 0;

    for (int row = 0; row < ROWS; row++) {
        n += row_items(row, items + n, labels[row]);
    }

    if (n == 0) {
        return;
    }
    items[n] = (tMenuItem){
        NULL, (tRgb)RGB_BLACK, NULL, 0, NULL, 0, 0.0, NULL
    };
    open_context_menu(anchor, items, 0, 0.0);
}
