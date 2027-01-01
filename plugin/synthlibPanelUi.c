/*
 * SynthLib - a drawn plug-in panel: sections of dials and list buttons, laid out from tables.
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
// Notes: Docs/code-notes/synthlibPanelUi.md - "// notes §k" refers there.

#include <math.h>
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "synthlibPanelUi.h"
#include "synthlibPlugin.h"
#include "synthlibUndo.h"

#include "synthlibDefs.h"
#include "synthlibGlobals.h"
#include "geometry.h"
#include "synthlibHost.h"
#include "renderBackend.h"
#include "contextMenu.h"
#include "buttonPress.h"
#include "inputState.h"
#include "synthlibPopups.h"
#include "bankBrowser.h"
#include "fileBrowser.h"
#include "prefs.h"

#include <GLFW/glfw3.h>           // the key constants SynthLib's popups speak

#define PREF_DIAL_MODE          "dialMode"
#define PREF_TOOLTIPS            "tooltips"
#define PREF_KNOB_STYLE         "knobStyle"
#define FONT_PRELOAD_SIZE       (16.0)
#define DOUBLE_CLICK_S          (0.4)    // notes §1
#define DRAG_FINE               (0.25)   // notes §2
#define DRAG_PIXELS             (200.0)  // a dial from end to end
#define DRAG_SWITCH             (40.0)   // one that only turns something on and off
#define MAX_PLACED              (128)
#define MARGIN_X                (16.0)
#define TITLE_Y                 (30.0)   // below the menu bar
#define SECTIONS_TOP            (70.0)
#define ROW_H                   (112.0)
#define SECTION_GAP             (16.0)
#define CONTROL_W               (58.0)   // unless the product sets its own
#define DIAL_SIZE               (40.0)
#define LABEL_H                 (11.0)
#define LABEL_CLEAR             (4.0)    // between one control's text and the next's
#define LABEL_MIN_H             (7.0)
#define HEADING_TO_DIAL         (34.0)
#define BUTTON_H                (12.0)
#define CARD_MARGIN_X           (13.0)   // notes §21: the grid's edges; a card stands CARD_INSET inside its columns
#define CARD_INSET              (3.0)
#define CARD_ROW_H              (101.0)
#define CARD_TOP                (5.0)    // above the heading
#define CARD_H                  (95.0)
#define CARD_UNTITLED           (16.0)   // a row that carries a card on has no heading, and is this much shorter
#define CARD_HEADING_TO_DIAL    (31.0)
#define CARD_VALUE_GAP          (4.0)
#define CARD_COLOUR             {0.235, 0.235, 0.25, 1.0}
#define CARD_BUTTON_INSET       (4.5)    // clear of its column, so of the card's edge
#define CARD_TAB_MAX_W          (130.0)
#define CARD_TAB_MAX_PAD        (14.0)
#define MENU_BG                 {0.22, 0.22, 0.25}
#define MENU_ITEM               (tRgb)RGB_GREY_3
#define MENU_MAX                (512)
#define MENU_HUGE               (128)    // notes §13: more than this and the columns fill the canvas
#define MENU_LONG               (32)     // notes §13: a list longer than this is numbers, in narrow cells
#define MENU_NARROW_W           (40.0)
#define MENU_LONG_COLUMNS       (16)
#define MENU_ROWS_LONG          (22)    // notes §13: a long list of long names
#define MENU_CELL_W_LONG        (118.0)
#define MENU_TEXT_PAD           (5.0)   // either side of an entry, as contextMenu.c pads its own
#define MAX_PAGES               (32)    // notes §9
#define TAB_H                   (14.0)
#define DIAL_SWEEP              (270.0) // degrees
#define SELECTOR_RANGE          (1000)
#define TAB_GAP                 (6.0)
#define TAB_PAD                 (4.0)    // either side of a tab's title
#define TAB_MIN_PAD             (2.0)    // notes §9: below this the tabs take another row
#define ENV_COLUMNS             (3)      // notes §10: an envelope's drawing, in control columns
#define UNITY_COLOUR            {1.0, 0.78, 0.25} // notes §12
#define WARNING_COLOUR          {0.85, 0.6, 0.15} // notes §11
#define MENU_CELL_W             (96.0)
#define MENU_ROWS_PER_COLUMN    (8)
#define OPENING_RELEASE_SLOP    (4.0)    // how far the pointer may move and still be the opening click

typedef struct {
    const tSynthLibControl * control;
    const tSynthLibSection * section;
    tRectangle               dial;   // the dial's square; a choice's button sits across its middle
    double                   x;      // the control's column
    double                   w;      // notes §14: its width
} tPlaced;

typedef struct {
    const tSynthLibSection * section;
    double                   x, y, w;
    tRectangle               envelope; // notes §10: its drawing, when the section has one
    int32_t                  card;     // notes §21: the card it stands on
} tPlacedSection;

// notes §5: one panel per process, filled from the host before every frame and click
static const tSynthLibPanelUi * gUi;
static const tSynthLibSection * gSections;   // notes §9: the page shown; the descriptor's until a product switches
static uint32_t                 gSectionCount;
static tDialMode                gDialMode = eDialModeVertical;
static double                   gValue[SYNTHLIB_PANEL_UI_MAX_PARAMS]; // normalized, as the host holds them
static uint32_t                 gBase;                                // notes §8
static void *                   gUser;                                // the instance last synced, for the hooks
static double                   gDefault[SYNTHLIB_PANEL_UI_MAX_PARAMS];
static bool                     gHasDefault[SYNTHLIB_PANEL_UI_MAX_PARAMS];
static int32_t                  gSteps[SYNTHLIB_PANEL_UI_MAX_PARAMS];     // 0: the control's own
static int32_t                  gUnityStep[SYNTHLIB_PANEL_UI_MAX_PARAMS]; // notes §12: 0 for none
static uint32_t                 gPage;                                    // notes §9
static tRectangle               gTabs[MAX_PAGES];
static uint32_t                 gTabRows  = 1;
static tEnvValues               gEnvValues;                               // notes §10
static const tPlacedSection *   gEnvGrabbed;                              // the envelope whose point is held, and which
static int                      gEnvPoint = -1;
static tCoord                   gEnvGrabAt;
static const void *             gLastPressed;                         // notes §1: the dial pressed last, and when
static double                   gLastPressAt;
static bool                     gFontReady;
static tCoord                   gMouse;
static const void *             gTipControl;
static double                   gTipSince;
static bool                     gTooltips = true;

static tPlaced                  gPlaced[MAX_PLACED];
static uint32_t                 gPlacedCount;
static tPlacedSection           gPlacedSections[MAX_PLACED];
static uint32_t                 gPlacedSectionCount;
static tRectangle               gCard[MAX_PLACED];   // notes §21
static uint32_t                 gCardCount;

// the dial being dragged; its value runs unrounded while it moves
static const tSynthLibControl * gGrabbed;
static double                   gGrabValue;
static tRectangle               gGrabDial;
static double                   gGrabMiddle;              // of a selector's travel, degrees from the top
static double                   gGrabSlideX, gGrabSlideY; // synthlibFrontPanel notes §15
static double                   gGrabFrom;
static tCoord                   gGrabAt;
static double                   gGrabSweep  = DIAL_SWEEP;
static tSynthLibFrontGrab       gGrabOwn;            // notes §24: turn set while a front panel's own control is held
static tSynthLibControl         gOwnControl = {.paramId = SYNTHLIB_PANEL_UI_MAX_PARAMS, .kind = eSynthLibControlDial};

// the open value menu - which control it sets, and what was chosen
static const tSynthLibControl * gMenuFor;
static int                      gMenuChoice = -1;
static tMenuItem                gMenuItems[MENU_MAX + 1];
static void                     (*gMenuChosen)(void * user, int index); // notes §14: a product's own list

static bool                     gOpeningClick;                          // the press that opened a menu, until its release
static tCoord                   gOpeningAt;

// ---- Preferences and the Controls menu - notes §6 ------------------------------------------------------------

void synthlib_panel_ui_prefs_init(const char * product) {
    static bool done = false;

    if (done) {
        return;
    }
    done = true;
    prefs_init(product);
    gTooltips = prefs_get_int(PREF_TOOLTIPS, 1) != 0;
    long        mode = prefs_get_int(PREF_DIAL_MODE, (long)eDialModeVertical);

    if ((mode == (long)eDialModeRotary) || (mode == (long)eDialModeVertical) || (mode == (long)eDialModeHorizontal)) {
        gDialMode = (tDialMode)mode;
    }
    set_dial_style((prefs_get_int(PREF_KNOB_STYLE, (long)eDialStyleShaded) == (long)eDialStyleClassic) ? eDialStyleClassic : eDialStyleShaded);
}

tDialMode synthlib_panel_ui_dial_mode(void) {
    return gDialMode;
}

void synthlib_panel_ui_set_dial_mode(tDialMode mode) {
    gDialMode = mode;
    prefs_set_int(PREF_DIAL_MODE, (long)mode);
}

void synthlib_panel_ui_set_knob_style(tDialStyle style) {
    set_dial_style(style);
    prefs_set_int(PREF_KNOB_STYLE, (long)style);
}

static void action_controls(int index) {
    switch ((int)gContextMenu.items[index].param) {
        case 0: synthlib_panel_ui_set_dial_mode(eDialModeRotary);
            break;
        case 1: synthlib_panel_ui_set_dial_mode(eDialModeVertical);
            break;
        case 2: synthlib_panel_ui_set_dial_mode(eDialModeHorizontal);
            break;
        case 3: synthlib_panel_ui_set_knob_style(eDialStyleClassic);
            break;
        case 4: synthlib_panel_ui_set_knob_style(eDialStyleShaded);
            break;
        case 5:
            gTooltips = !gTooltips;
            gTipControl = NULL;
            prefs_set_int(PREF_TOOLTIPS, gTooltips ? 1 : 0);
            break;
        default: break;
    }
}

#define CONTROLS_EXTRA_MAX    (8)

// "* " marks the one in force
void synthlib_panel_ui_open_controls_menu_with(tCoord anchor, const tMenuItem * extra, uint32_t extraCount) {
    static tMenuItem         items[6 + CONTROLS_EXTRA_MAX + 1];
    const bool               on[5]       = {
        gDialMode == eDialModeRotary,      gDialMode == eDialModeVertical, gDialMode == eDialModeHorizontal,
        dial_style() == eDialStyleClassic, dial_style() == eDialStyleShaded
    };
    static const char *const names[5][2] = {
        {"Rotary",       "* Rotary"      },
        {"Vertical",     "* Vertical"    },
        {"Horizontal",   "* Horizontal"  },
        {"Classic Look", "* Classic Look"},
        {"Shaded Look",  "* Shaded Look" },
    };
    uint32_t                 n           = 0;

    for (int i = 0; i < 5; i++) {
        items[n++] = (tMenuItem){
            .label = names[i][on[i] ? 1 : 0], .colour = MENU_ITEM, .action = action_controls, .param = (uint32_t)i
        };
    }

    if (gUi != NULL) {
        items[n++] = (tMenuItem){
            .label = gTooltips ? "* Tooltips" : "Tooltips", .colour = MENU_ITEM, .action = action_controls, .param = 5
        };
    }

    for (uint32_t i = 0; (extra != NULL) && (i < extraCount) && (i < CONTROLS_EXTRA_MAX); i++) {
        items[n++] = extra[i];
    }

    items[n] = (tMenuItem){
        .label = NULL, .colour = (tRgb)RGB_BLACK, .action = NULL
    };
    open_context_menu(anchor, items, 0, 0.0);
}

void synthlib_panel_ui_open_controls_menu(tCoord anchor) {
    synthlib_panel_ui_open_controls_menu_with(anchor, NULL, 0);
}

tRectangle synthlib_panel_ui_menu_bar_rect(void) {
    return (tRectangle){{
                            0.0, 0.0
                        }, {
                            (gUi != NULL) ? gUi->canvasWidth : 0.0, SYNTHLIB_PANEL_UI_MENU_BAR_H
                        }
    };
}

// synthlibUndo notes §5: a step's name, the label of the control shown for that host id
static const char * control_title(uint32_t hostId) {
    for (uint32_t i = 0; i < gPlacedCount; i++) {
        if ((gBase + gPlaced[i].control->paramId) == hostId) {
            return gPlaced[i].control->label;
        }
    }

    return NULL;
}

// notes §16: the product's menu bar with Edit after File, or first where there is no File
#define MENU_BAR_MAX    (16)

static tMenuBarItem       gMenuBarWithEdit[MENU_BAR_MAX + 2];

static void open_edit_menu(tCoord anchor);
static const tMenuBarUndo gMenuBarUndo;

static void build_menu_bar(void) {
    uint32_t n    = 0;
    bool     done = false;

    for (uint32_t i = 0; (gUi->menuBar != NULL) && (gUi->menuBar[i].label != NULL) && (i < MENU_BAR_MAX); i++) {
        if (!done && (strcmp(gUi->menuBar[i].label, "File") != 0)) {
            gMenuBarWithEdit[n++] = (tMenuBarItem){
                "Edit", open_edit_menu
            };
            done                  = true;
        }
        gMenuBarWithEdit[n++] = gUi->menuBar[i];

        if (!done && (strcmp(gUi->menuBar[i].label, "File") == 0)) {
            gMenuBarWithEdit[n++] = (tMenuBarItem){
                "Edit", open_edit_menu
            };
            done                  = true;
        }
    }

    if (!done) {
        gMenuBarWithEdit[n++] = (tMenuBarItem){
            "Edit", open_edit_menu
        };
    }
    gMenuBarWithEdit[n] = (tMenuBarItem){
        NULL, NULL
    };
}

static const tMenuBarItem * menu_bar(void) {
    return gMenuBarWithEdit;
}

// ---- State --------------------------------------------------------------------------------------------------

static void menu_action(int index) {
    gMenuChoice = index;
}

static void mouse_coord(tCoord * coord) {
    if (coord != NULL) {
        *coord = gMouse;
    }
}

static bool pointer_captured(void) {
    return gGrabbed != NULL;
}

void synthlib_panel_ui_set_sections(const tSynthLibSection * sections, uint32_t count) {
    gSections     = sections;
    gSectionCount = count;
}

static double env_value(uint32_t paramId, void * user);
static int32_t env_steps(uint32_t paramId, void * user);

static void show_page(uint32_t page) {
    if ((gUi->pages != NULL) && (page < gUi->pageCount) && (page < MAX_PAGES)) {
        gPage = page;
        synthlib_panel_ui_set_sections(gUi->pages[page].sections, gUi->pages[page].count);
    }
}

void synthlib_panel_ui_show_page(uint32_t page) {
    show_page(page);
}

void synthlib_panel_ui_init(const tSynthLibPanelUi * ui, const char * fontPath) {
    gUi        = ui;
    gEnvValues = (tEnvValues){
        env_value, ui->envSeconds, ui->envLevel, env_steps, NULL
    };
    synthlib_panel_ui_set_sections(ui->sections, ui->sectionCount);
    show_page(gPage);
    build_menu_bar();
    menu_bar_set_undo(&gMenuBarUndo);
    synthlib_undo_set_titler(control_title);
    synthlib_host_init((tSynthLibHost){.mouseCoord = mouse_coord, .pointerCaptured = pointer_captured});
    synthlib_popups_set_menu_bar(menu_bar(), synthlib_panel_ui_menu_bar_rect);
    gFontReady = preload_glyph_textures(fontPath, FONT_PRELOAD_SIZE);
}

// a control's paramId is relative to the base (notes §8); the array holds host ids
static double value_of(uint32_t paramId) {
    uint32_t id = gBase + paramId;

    return (id < SYNTHLIB_PANEL_UI_MAX_PARAMS) ? gValue[id] : 0.0;
}

void synthlib_panel_ui_set_value(uint32_t hostId, double normalized) {
    if (hostId < SYNTHLIB_PANEL_UI_MAX_PARAMS) {
        gValue[hostId] = normalized;
    }
}

const double * synthlib_panel_ui_values(void) {
    return gValue;
}

void synthlib_panel_ui_set_param_base(uint32_t base) {
    gBase = (base < SYNTHLIB_PANEL_UI_MAX_PARAMS) ? base : 0;
}

static bool     gEffect;         // notes §26
static uint32_t gEngineParam;

void synthlib_panel_ui_set_effect(bool effect, uint32_t engineParam) {
    gEffect      = effect;
    gEngineParam = engineParam;
}

bool synthlib_panel_ui_is_effect(void) {
    return gEffect;
}

void synthlib_panel_ui_set_steps(uint32_t paramId, int32_t steps) {
    if (paramId < SYNTHLIB_PANEL_UI_MAX_PARAMS) {
        gSteps[paramId] = steps;
    }
}

// notes §12: a keyboard-tracking dial's one-to-one step: marked, and what a double-click goes back to
void synthlib_panel_ui_set_unity(uint32_t paramId, int32_t step, int32_t steps) {
    if (paramId < SYNTHLIB_PANEL_UI_MAX_PARAMS) {
        gUnityStep[paramId] = step;
        synthlib_panel_ui_set_default(paramId, (double)step / (double)steps);
    }
}

static int32_t steps_of(const tSynthLibControl * c) {
    return ((c->paramId < SYNTHLIB_PANEL_UI_MAX_PARAMS) && (gSteps[c->paramId] > 0)) ? gSteps[c->paramId] : c->steps;
}

static double control_w(void) {
    double w = (gUi->controlWidth > 0.0) ? gUi->controlWidth : CONTROL_W;

    if (gUi->cards) {   // notes §21: as many whole columns as fit, filling the width
        double room = gUi->canvasWidth - (2.0 * CARD_MARGIN_X);

        w = room / floor((room / w) + 0.001);
    }
    return w;
}

uint32_t synthlib_panel_ui_page(void) {
    return gPage;
}

tRectangle synthlib_panel_ui_tab_rect(uint32_t page) {
    return (page < MAX_PAGES) ? gTabs[page] : (tRectangle){{
                                                               0.0, 0.0
                                                           }, {
                                                               0.0, 0.0
                                                           }
    };
}

// notes §1: a parameter's default, from the plug-in's table
void synthlib_panel_ui_set_default(uint32_t paramId, double normalized) {
    if (paramId < SYNTHLIB_PANEL_UI_MAX_PARAMS) {
        gDefault[paramId]    = normalized;
        gHasDefault[paramId] = true;
    }
}

void synthlib_panel_ui_sync(void * user) {
    gUser = user;

    uint32_t count = (gUi->paramCount < SYNTHLIB_PANEL_UI_MAX_PARAMS) ? gUi->paramCount : SYNTHLIB_PANEL_UI_MAX_PARAMS;

    for (uint32_t id = 0; id < count; id++) {
        gValue[id] = synthlib_plugin_param_value(user, id);
    }
}

void synthlib_panel_ui_edit(void * user, uint32_t hostId, double normalized) {
    synthlib_panel_ui_set_value(hostId, normalized);

    if ((gUi->hooks.edit != NULL) && gUi->hooks.edit(user, hostId, normalized)) {   // notes §28
        return;
    }
    synthlib_plugin_param_edited(user, hostId, normalized);
}

// ---- Compare - notes §25 --------------------------------------------------------------------------------------

#define SETTLED_S    (0.5)   // a load may reach the parameters from another thread

static double gKept[SYNTHLIB_PANEL_UI_MAX_PARAMS], gStored[SYNTHLIB_PANEL_UI_MAX_PARAMS];
static void * gComparing;    // the instance whose edits are kept
static bool   gSettled;
static double gKeptAt;

void synthlib_panel_ui_compare_keep(void * user) {
    synthlib_panel_ui_sync(user);
    memcpy(gKept, gValue, sizeof(gKept));
    gComparing = user;
    gSettled   = false;
    gKeptAt    = synthlib_front_panel_time();
}

// An edit to the stored sound ends it: that is the sound now
bool synthlib_panel_ui_comparing(void * user) {
    uint32_t count = (gUi->paramCount < SYNTHLIB_PANEL_UI_MAX_PARAMS) ? gUi->paramCount : SYNTHLIB_PANEL_UI_MAX_PARAMS;

    if ((user == NULL) || (gComparing != user)) {
        return false;
    }

    if (!gSettled) {
        if ((synthlib_front_panel_time() - gKeptAt) > SETTLED_S) {
            memcpy(gStored, gValue, sizeof(gStored));
            gSettled = true;
        }
        return true;
    }

    for (uint32_t id = 0; id < count; id++) {
        if (fabs(gStored[id] - gValue[id]) > 1e-6) {
            gComparing = NULL;
            return false;
        }
    }

    return true;
}

bool synthlib_panel_ui_compare_back(void * user) {
    uint32_t count = (gUi->paramCount < SYNTHLIB_PANEL_UI_MAX_PARAMS) ? gUi->paramCount : SYNTHLIB_PANEL_UI_MAX_PARAMS;

    if (!synthlib_panel_ui_comparing(user)) {
        return false;
    }

    for (uint32_t id = 0; id < count; id++) {
        if (fabs(gKept[id] - gValue[id]) > 1e-9) {
            synthlib_panel_ui_edit(user, id, gKept[id]);
        }
    }

    gComparing = NULL;
    return true;
}

// a control's edit, to the host id it stands for
static void edited(void * user, uint32_t paramId, double normalized) {
    synthlib_panel_ui_edit(user, gBase + paramId, normalized);
}

// ---- Undo (notes §16) ---------------------------------------------------------------------------------------------

static void undo_or_redo(bool redo) {
    if (gUser != NULL) {
        (void)synthlib_undo_step(gUser, redo, synthlib_panel_ui_edit);
    }
}

static void front_undo(bool redo) {
    undo_or_redo(redo);
}

static bool undo_can(bool redo) {
    return (gUser != NULL) && (synthlib_undo_next_label(gUser, redo) != NULL);
}

static const tMenuBarUndo gMenuBarUndo = {
    undo_can, undo_or_redo
};

static void action_edit(int index) {
    undo_or_redo(index == 1);
}

static void action_none(int index) {
    (void)index;
}

static void open_edit_menu(tCoord anchor) {
    static char      labels[2][SYNTHLIB_UNDO_LABEL_MAX + 8];
    static tMenuItem items[3];

    for (int i = 0; i < 2; i++) {
        const char * next = (gUser != NULL) ? synthlib_undo_next_label(gUser, i == 1) : NULL;

        if (next != NULL) {
            snprintf(labels[i], sizeof(labels[i]), "%s %s", (i == 1) ? "Redo" : "Undo", next);
        } else {
            snprintf(labels[i], sizeof(labels[i]), "%s", (i == 1) ? "Can't Redo" : "Can't Undo");
        }
        items[i] = (tMenuItem){
            .label = labels[i], .colour = MENU_ITEM, .action = (next != NULL) ? action_edit : action_none, .param = (uint32_t)i
        };
    }

    items[2] = (tMenuItem){
        .label = NULL, .colour = (tRgb)RGB_BLACK, .action = NULL
    };
    open_context_menu(anchor, items, 0, 0.0);
}

// notes §1: a second press on the same dial within DOUBLE_CLICK_S
static bool double_clicked(const void * control) {
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    double          seconds = (double)now.tv_sec + ((double)now.tv_nsec * 1e-9);
    bool            again   = (control == gLastPressed) && ((seconds - gLastPressAt) < DOUBLE_CLICK_S);

    gLastPressed = again ? NULL : control;
    gLastPressAt = seconds;
    return again;
}

void synthlib_panel_ui_pointer(double x, double y) {
    gMouse.x = x;
    gMouse.y = y;

    if (!handle_bank_browser_mouse_move(gMouse)) {   // notes §20: a browser's scroll bar follows the drag
        handle_file_browser_mouse_move(gMouse);
    }
}

bool synthlib_panel_ui_menu_active(void) {
    return gContextMenu.active || synthlib_popups_modal_active();
}

// ---- Controls - notes §4 ---------------------------------------------------------------------------------------

static bool is_toggle(const tSynthLibControl * c) {
    return (c->kind == eSynthLibControlToggle) || ((c->kind == eSynthLibControlChoice) && (steps_of(c) == 1) && (c->names != NULL));
}

// a name that says the thing is not happening
static bool off_name(const char * name) {
    return (strcasecmp(name, "OFF") == 0) || (strcasecmp(name, "REST") == 0) || (strcasecmp(name, "BYPASS") == 0);
}

static bool is_off_on(const tSynthLibControl * c) {
    return (c->kind == eSynthLibControlToggle) || (is_toggle(c) && (off_name(c->names[0]) || off_name(c->names[1])));
}

static void fitted_button(tRectangle r, const char * text, tRgb colour, tRgb textColour, bool centred) {
    double h  = r.size.h;

    while ((h > LABEL_MIN_H) && (get_text_width(text, h, eNoCache) > r.size.w)) {
        h -= 0.5;
    }
    // where draw_button puts its own label: the box grows by its margin all round, the text starts a margin in
    draw_button(mainArea, r, "", colour);
    set_rgb_colour(textColour);
    double in = centred ? fmax(0.0, (r.size.w - get_text_width(text, h, eNoCache)) / 2.0) : 0.0;

    render_text(mainArea, (tRectangle){{r.coord.x + DRAW_BUTTON_MARGIN + in, r.coord.y + DRAW_BUTTON_MARGIN + ((r.size.h - h) / 2.0)}, {0.0, h}}, text);
}

void synthlib_panel_ui_fitted_button(tRectangle r, const char * text, tRgb colour, tRgb textColour) {
    fitted_button(r, text, colour, textColour, false);
}

static int32_t step_of(const tSynthLibControl * c) {
    int32_t steps = steps_of(c);
    long    step  = lround(value_of(c->paramId) * steps);

    return (int32_t)((step < 0) ? 0 : ((step > steps) ? steps : step));
}

static bool no_engine(const tSynthLibControl * c) {
    return gEffect && (c->paramId == gEngineParam);
}

// notes §3
static bool lit_when(tSynthLibLitWhen lit) {
    return (lit.steps == 0) || (lround(value_of(lit.param) * lit.steps) == lit.step);
}

static bool control_lit(const tPlaced * pc) {
    return !no_engine(pc->control) && lit_when(pc->section->lit) && lit_when(pc->control->lit)
           && ((gUi->hooks.lit == NULL) || gUi->hooks.lit(gUser, pc->control->paramId, gValue + gBase));
}

// notes §10: what SynthLib's envelope view reads the dials through
static double env_value(uint32_t paramId, void * user) {
    (void)user;
    return value_of(paramId);
}

static int32_t env_steps(uint32_t paramId, void * user) {
    (void)user;
    return ((paramId < SYNTHLIB_PANEL_UI_MAX_PARAMS) && (gSteps[paramId] > 0)) ? gSteps[paramId] : 127;
}

static const tPlacedSection * envelope_at(tCoord at, int * point) {
    for (uint32_t s = 0; s < gPlacedSectionCount; s++) {
        const tPlacedSection * ps = &gPlacedSections[s];

        if (ps->section->envelope != NULL) {
            int p = synthlib_envelope_hit(ps->envelope, ps->section->envelope, &gEnvValues, at);

            if (p >= 0) {
                *point = p;
                return ps;
            }
        }
    }

    return NULL;
}

// notes §14: a list's entries as they stand now
static const char * const * names_of(const tSynthLibControl * c) {
    const char *const * names = (gUi->hooks.names != NULL) ? gUi->hooks.names(gUser, c->paramId, gValue + gBase) : NULL;

    return (names != NULL) ? names : c->names;
}

// notes §14: a list button as wide as its longest entry needs, from one column to two; worked out once per control
static double width_of(const tSynthLibSection * section, const tSynthLibControl * c) {
    static double width[SYNTHLIB_PANEL_UI_MAX_PARAMS];

    bool          fit = gUi->fitChoices || (gUi->cards && (section->count <= 2));   // notes §21

    if (!fit || (c->kind != eSynthLibControlChoice) || (is_toggle(c) && !gUi->cards) || (c->names == NULL) || (c->paramId >= SYNTHLIB_PANEL_UI_MAX_PARAMS)) {
        return control_w();
    }

    if (width[c->paramId] <= 0.0) {
        double need = 0.0;

        for (int32_t i = 0; i <= steps_of(c); i++) {
            if (c->names[i] != NULL) {
                need = fmax(need, get_text_width(c->names[i], BUTTON_H, eNoCache));
            }
        }

        width[c->paramId] = fmin(fmax(ceil(need + 6.0 + (2.0 * DRAW_BUTTON_MARGIN)), control_w()), 2.0 * control_w());

        if (gUi->cards) {   // notes §21: whole halves of a column
            double half = control_w() / 2.0;

            width[c->paramId] = half * ceil((width[c->paramId] / half) - 0.001);
        }
    }
    return width[c->paramId];
}

// Sections flow left to right; one marked newRow, or one that would not fit, starts the next row
static double row_height(void) {
    return gUi->cards ? CARD_ROW_H : ROW_H;
}

static double heading_to_dial(void) {
    return gUi->cards ? CARD_HEADING_TO_DIAL : HEADING_TO_DIAL;
}

// notes §21: the untitled section s carries on the card before it, from `under` when it starts a row
static bool carries_on(uint32_t s) {
    return gUi->cards && (gCardCount > 0) && ((gSections[s].title == NULL) || (gSections[s].title[0] == '\0'));
}

static void place_card(bool carried, double x, double y, double w) {
    tRectangle   r     = {{x + CARD_INSET, y - CARD_TOP}, {w - (2.0 * CARD_INSET), CARD_H}};

    if (!carried) {
        gCard[gCardCount++] = r;
        return;
    }
    tRectangle * card  = &gCard[gCardCount - 1];
    double       right = fmax(card->coord.x + card->size.w, r.coord.x + r.size.w);

    card->coord.x = fmin(card->coord.x, r.coord.x);
    card->size.w  = right - card->coord.x;
    card->size.h  = (r.coord.y + r.size.h) - card->coord.y;
}

// the last card of a row reaches the grid's right edge
static void close_row(void) {
    if (gUi->cards && (gCardCount > 0)) {
        tRectangle * card = &gCard[gCardCount - 1];

        card->size.w = gUi->canvasWidth - CARD_MARGIN_X - CARD_INSET - card->coord.x;
    }
}

static void layout(void) {
    const double margin = gUi->cards ? CARD_MARGIN_X : MARGIN_X;
    double       from   = margin;                                                                                                                             // where the section before began
    double       x      = margin;
    double       y      = ((gUi->sectionsTop > 0.0) ? gUi->sectionsTop : SECTIONS_TOP) + ((gUi->pages != NULL) ? ((gTabRows - 1) * (TAB_H + TAB_GAP)) : 0.0); // notes §9

    gPlacedCount        = 0;
    gPlacedSectionCount = 0;
    gCardCount          = 0;

    for (uint32_t s = 0; (s < gSectionCount) && (gPlacedSectionCount < MAX_PLACED) && !gUi->frontAlone; s++) {
        const tSynthLibSection * section = &gSections[s];

        if ((gUi->hooks.shown != NULL) && !gUi->hooks.shown(gUser, section, gValue + gBase)) {
            continue;   // notes §15
        }
        uint32_t                 columns = (section->envelope != NULL) ? ENV_COLUMNS : 0;
        double                   w       = columns * control_w();

        for (uint32_t i = 0; i < section->count; i++) {
            w += width_of(section, &section->controls[i]);
        }

        bool                     carried = carries_on(s);

        if ((x > margin) && (section->newRow || ((x + w) > (gUi->canvasWidth - margin + 0.01)))) {
            close_row();
            y += row_height();

            if (carried) {   // under the section it carries on, or a card of its own where that has no room
                carried = (from <= margin) || ((from + w) <= (gUi->canvasWidth - margin + 0.01));
                x       = carried ? from : margin;
                y      -= carried ? CARD_UNTITLED : 0.0;
            } else {
                x = margin;
            }
        }

        if (gUi->cards) {
            place_card(carried, x, y, w);
            from = carried ? from : x;
        }
        gPlacedSections[gPlacedSectionCount++] = (tPlacedSection){
            section, x + (gUi->cards ? (3.0 * CARD_INSET) : 0.0), y, w, {{
                                                                             x + (gUi->cards ? (3.0 * CARD_INSET) : 0.0), y + (gUi->cards ? 18.0 : 22.0)
                                                                         }, {
                                                                             (columns * control_w()) - (gUi->cards ? 14.0 : 10.0), 64.0
                                                                         }
            }, (int32_t)gCardCount - 1
        };

        double cx = x + (columns * control_w());

        for (uint32_t i = 0; (i < section->count) && (gPlacedCount < MAX_PLACED); i++) {
            double cw = width_of(section, &section->controls[i]);

            if (section->controls[i].kind == eSynthLibControlGap) {
                cx += cw;
                continue;
            }
            gPlaced[gPlacedCount++] = (tPlaced){
                &section->controls[i], section,
                {{
                     cx + ((cw - DIAL_SIZE) / 2.0), y + heading_to_dial()
                 }, {
                     DIAL_SIZE, DIAL_SIZE
                 }
                },
                cx, cw
            };

            if (gUi->cards && (section->controls[i].kind == eSynthLibControlCustom)) {   // notes §21: what a product draws, clear of the card's edge
                gPlaced[gPlacedCount - 1].x += CARD_INSET;
                gPlaced[gPlacedCount - 1].w -= CARD_INSET + 1.0;
            }
            cx                     += cw;
        }

        x += w + (gUi->cards ? 0.0 : SECTION_GAP);
    }

    close_row();
}

static void value_text(const tSynthLibControl * c, char * out, size_t len) {
    int32_t             step  = step_of(c);

    if ((gUi->hooks.text != NULL) && gUi->hooks.text(gUser, c->paramId, gValue + gBase, out, len)) {
        return;
    }
    const char *const * names = names_of(c);

    if ((names != NULL) && (names[step] != NULL)) {
        snprintf(out, len, "%s", names[step]);
    } else {
        snprintf(out, len, (c->format != NULL) ? c->format : "%.0f", c->plainMin + (step * c->plainStep));
    }
}

// notes §24
static const tSynthLibFrontSource kFrontSource;

static const tSynthLibFrontPanel * front_shown(void) {
    return ((gUi->front != NULL) && (gUi->pages != NULL) && (gUi->frontAlone || (gPage == gUi->frontPage))) ? gUi->front : NULL;
}

// notes §24: on two tabs, the later one's
static const tSynthLibControl * control_of(uint32_t paramId, const tSynthLibSection ** section) {
    const tSynthLibControl * found = NULL;

    for (uint32_t p = 0; p < gUi->pageCount; p++) {
        for (uint32_t s = 0; s < gUi->pages[p].count; s++) {
            const tSynthLibSection * in = &gUi->pages[p].sections[s];

            for (uint32_t c = 0; c < in->count; c++) {
                if ((in->controls[c].paramId == paramId) && (in->controls[c].kind != eSynthLibControlGap) && (in->controls[c].kind != eSynthLibControlCustom)) {
                    found = &in->controls[c];

                    if (section != NULL) {
                        *section = in;
                    }
                }
            }
        }
    }

    return found;
}

static int32_t control_text(const tSynthLibControl * c, char * out, size_t len) {
    int32_t shown = step_of(c);

    value_text(c, out, len);

    if ((c->kind == eSynthLibControlDial) && (gUi->hooks.units != NULL)) {
        (void)gUi->hooks.units(c->paramId, gValue + gBase, out, len);
    }

    if ((gUi->hooks.display != NULL) && gUi->hooks.display(c->paramId, gValue + gBase, &shown, out, len)) {   // notes §11
        shown = (shown < 0) ? 0 : ((shown > steps_of(c)) ? steps_of(c) : shown);
    }
    return shown;
}

// notes §9: each title at the height draw_button draws it, centred with TAB_PAD each side; the padding shrinks
// so the tabs fit the panel, and below TAB_MIN_PAD they share out over more rows
static void draw_tabs(void) {
    double   textW[MAX_PAGES];
    double   width = gUi->canvasWidth - (2.0 * MARGIN_X);
    uint32_t count = (gUi->pageCount < MAX_PAGES) ? gUi->pageCount : MAX_PAGES;
    uint32_t rows  = 1;
    uint32_t perRow;

    for (uint32_t p = 0; p < count; p++) {
        textW[p] = get_text_width(gUi->pages[p].title, TAB_H, eNoCache);
    }

    for ( ; ;) {
        bool fits = true;

        perRow = (count + rows - 1) / rows;

        for (uint32_t first = 0; first < count; first += perRow) {
            uint32_t last  = (first + perRow < count) ? (first + perRow) : count;
            double   total = 0.0;

            for (uint32_t p = first; p < last; p++) {
                total += textW[p] + (2.0 * DRAW_BUTTON_MARGIN) + (2.0 * TAB_MIN_PAD) + ((p > first) ? TAB_GAP : 0.0);
            }

            fits = fits && (total <= width);
        }

        if (fits || (perRow <= 1)) {
            break;
        }
        rows++;
    }

    gTabRows = (count > 0) ? ((count + perRow - 1) / perRow) : 1;

    for (uint32_t first = 0; first < count; first += perRow) {
        uint32_t last  = (first + perRow < count) ? (first + perRow) : count;
        double   y     = gUi->tabsTop + ((first / perRow) * (TAB_H + TAB_GAP));
        double   x     = MARGIN_X;
        double   total = 0.0;
        double   pad   = TAB_PAD;

        for (uint32_t p = first; p < last; p++) {
            total += textW[p] + (2.0 * DRAW_BUTTON_MARGIN) + ((p > first) ? TAB_GAP : 0.0);
        }

        if ((total + (2.0 * pad * (last - first))) > width) {
            pad = fmax(0.0, (width - total) / (2.0 * (last - first)));
        } else if (gUi->cards && !gUi->tabsAsTitled) {
            pad = fmin((width - total) / (2.0 * (last - first)), CARD_TAB_MAX_PAD);
        }
        double   even  = 0.0;   // notes §21: every tab as wide as the next, where the longest title allows it

        if (gUi->cards && !gUi->tabsAsTitled) {
            even = fmin(((width + TAB_GAP - (2.0 * DRAW_BUTTON_MARGIN)) / perRow) - TAB_GAP, CARD_TAB_MAX_W);

            for (uint32_t p = 0; p < count; p++) {
                even = ((textW[p] + (2.0 * TAB_MIN_PAD)) > even) ? 0.0 : even;
            }
        }

        for (uint32_t p = first; p < last; p++) {
            double inset  = (even > 0.0) ? ((even - textW[p]) / 2.0) : pad;
            double w      = textW[p] + (2.0 * inset);
            tRgb   colour = (p == gPage) ? (tRgb)RGB_GREEN_ON : (tRgb)RGB_GREY_7;

            gTabs[p] = (tRectangle){{
                                        x, y
                                    }, {
                                        w, TAB_H
                                    }
            };
            draw_button(mainArea, gTabs[p], "", synthlib_button_held(&gTabs[p]) ? synthlib_button_held_colour(colour) : colour);
            set_rgb_colour(contrasting_text_colour(colour));
            render_text(mainArea, (tRectangle){{x + DRAW_BUTTON_MARGIN + inset, y + DRAW_BUTTON_MARGIN}, {0.0, TAB_H}}, gUi->pages[p].title);
            x       += w + TAB_GAP;
        }
    }
}

// A label or a value, drawn smaller where it would run into the next control's
static void fitted_text(double x, double w, double y, const char * text) {
    double h = LABEL_H;

    while ((h > LABEL_MIN_H) && (get_text_width(text, h, eNoCache) > (control_w() - LABEL_CLEAR))) {
        h -= 0.5;
    }

    if (gUi->cards) {   // notes §21: over and under the middle of its dial
        x += (w - get_text_width(text, h, eNoCache)) / 2.0;
    }
    render_text(mainArea, (tRectangle){{x, y + (LABEL_H - h)}, {0.0, h}}, text);
}

// notes §21: a card's title, smaller where its card is narrow, over a line in the section's colour
static void card_heading(tRectangle card, double x, double y, const char * title, tRgb text, tRgb edge) {
    double right = card.coord.x + card.size.w - (2.0 * CARD_INSET);
    double h     = 12.0;

    while ((h > LABEL_MIN_H) && (get_text_width(title, h, eNoCache) > (right - x))) {
        h -= 0.5;
    }
    set_rgb_colour(text);
    render_text(mainArea, (tRectangle){{x, y + (12.0 - h)}, {0.0, h}}, title);
    set_rgb_colour(edge);
    render_line(mainArea, (tCoord){x, y + 13.5}, (tCoord){right, y + 13.5}, 1.0);
}

void synthlib_panel_ui_draw_card(tRectangle r, const char * title, tRgb colour) {
    render_panel_overlay(mainArea, r, (tRgba)CARD_COLOUR);

    if (title != NULL) {
        card_heading(r, r.coord.x + (2.0 * CARD_INSET), r.coord.y + CARD_TOP, title, (tRgb)RGB_WHITE, colour);
    }
}

// Common labels have the same meaning across most panels. Products can override them.
static const char * common_control_help(const char * label) {
    static const struct { const char * label; const char * help; } help[] = {
        {"Cutoff", "Sets the filter cutoff frequency."},
        {"Resonance", "Emphasises frequencies around the filter cutoff."},
        {"Attack", "Sets how quickly the envelope rises."},
        {"Decay", "Sets how quickly the envelope falls after the attack."},
        {"Sustain", "Sets the level held while the note is down."},
        {"Release", "Sets how long the envelope takes to fade after note-off."},
        {"Pan", "Positions the sound between left and right."},
        {"Volume", "Adjusts the level."},
        {"Input", "Adjusts the input level."},
        {"Output", "Adjusts the output level."},
        {"Fine", "Makes a fine adjustment to pitch."},
        {"Portamento", "Sets the glide between notes."},
    };
    if (label == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < sizeof(help) / sizeof(help[0]); i++) {
        if (strcasecmp(label, help[i].label) == 0) {
            return help[i].help;
        }
    }
    return NULL;
}

// Optional control help, drawn before popups so menus remain in front.
static void draw_tooltip(void) {
    if (!gTooltips || (gGrabbed != NULL) || synthlib_panel_ui_menu_active()) {
        gTipControl = NULL;
        return;
    }

    const tPlaced * pc = NULL;
    for (uint32_t i = 0; i < gPlacedCount; i++) {
        tPlaced * p = &gPlaced[i];
        if ((gMouse.x >= p->x) && (gMouse.x < p->x + p->w)
            && (gMouse.y >= p->dial.coord.y - 16.0)
            && (gMouse.y < p->dial.coord.y + DIAL_SIZE + 20.0)) {
            pc = p;
            break;
        }
    }
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    double seconds = (double)now.tv_sec + (double)now.tv_nsec * 1e-9;
    const void * control = (pc != NULL) ? pc->control : NULL;
    if (control != gTipControl) {
        gTipControl = control;
        gTipSince = seconds;
    }
    if ((pc == NULL) || (seconds - gTipSince < 0.65)) {
        return;
    }
    const tSynthLibControl * c = pc->control;
    const char * tip = (gUi->hooks.tooltip != NULL) ? gUi->hooks.tooltip(c->paramId) : NULL;
    char fallback[192];
    if ((tip == NULL) || (tip[0] == '\0')) {
        if ((c->label == NULL) || (c->label[0] == '\0')) {
            return;
        }
        const char * section = pc->section->title;
        const char * action = is_toggle(c) ? "Click to switch." :
                              (c->kind == eSynthLibControlChoice) ? "Click to choose." :
                              (c->kind == eSynthLibControlDial) ? "Drag to adjust." : "Click to use.";
        char value[64] = "";
        if (c->kind != eSynthLibControlCustom) {
            control_text(c, value, sizeof(value));
        }
        const char * help = (c->kind == eSynthLibControlDial) ? common_control_help(c->label) : NULL;
        snprintf(fallback, sizeof(fallback), "%s%s%s%s%s%s%s%s%s",
                 (section != NULL) ? section : "", (section != NULL && section[0] != '\0') ? " / " : "",
                 c->label, (value[0] != '\0') ? "  |  " : "", value,
                 (help != NULL) ? "  |  " : "", (help != NULL) ? help : "", "  ", action);
        tip = fallback;
    }

    const double height = 12.0, pad = 7.0;
    const double maxWidth = fmax(30.0, fmin(360.0, gUi->canvasWidth - 20.0));
    char lines[4][192] = {{0}};
    size_t used = 0, lineCount = 0;
    double widest = 0.0;
    while ((tip[used] != '\0') && (lineCount < 4)) {
        size_t n = 0, lastSpace = 0;
        char * line = lines[lineCount];
        while ((tip[used + n] != '\0') && (n < sizeof(lines[0]) - 1)) {
            line[n] = tip[used + n];
            line[n + 1] = '\0';
            if (get_text_width(line, height, eNoCache) > maxWidth - 2.0 * pad) {
                line[n] = '\0';
                if (lastSpace > 0) {
                    n = lastSpace;
                    line[n] = '\0';
                }
                break;
            }
            if (line[n] == ' ') {
                lastSpace = n;
            }
            n++;
        }
        if (n == 0) {
            break;
        }
        used += n;
        while (tip[used] == ' ') {
            used++;
        }
        widest = fmax(widest, get_text_width(line, height, eNoCache));
        lineCount++;
    }
    if (lineCount == 0) {
        return;
    }
    double width = widest + 2.0 * pad, boxHeight = height * lineCount + 2.0 * pad;
    double x = fmax(2.0, fmin(gMouse.x + 12.0, gUi->canvasWidth - width - 2.0));
    double y = pc->dial.coord.y - 16.0 - boxHeight;
    if (y < SYNTHLIB_PANEL_UI_MENU_BAR_H) {
        y = pc->dial.coord.y + DIAL_SIZE + 22.0;
    }
    set_rgb_colour((tRgb){0.12, 0.12, 0.14});
    render_rectangle(mainArea, (tRectangle){{x, y}, {width, boxHeight}});
    set_rgb_colour((tRgb){0.95, 0.95, 0.97});
    for (size_t i = 0; i < lineCount; i++) {
        render_text(mainArea, (tRectangle){{x + pad, y + pad + height * i}, {0.0, height}}, lines[i]);
    }
}

void synthlib_panel_ui_frame(void * user, int pixelWidth, int pixelHeight) {
    char         text[64];

    gUser           = user;

    if ((pixelWidth <= 0) || (pixelHeight <= 0)) {
        return;
    }
    const void * due = synthlib_button_repeat_due();   // buttonPress.h §4: a held Prev or Next steps again, while over it

    if ((due != NULL) && (gUi->hooks.release != NULL)) {
        gUi->hooks.release(user, due, gMouse);
    }

    if ((due != NULL) && (front_shown() != NULL)) {
        synthlib_front_panel_repeat(front_shown(), &kFrontSource, user, due, gMouse);
    }
    render_backend_set_surface(pixelWidth, pixelHeight);
    set_render_width(pixelWidth);
    set_render_height(pixelHeight);
    gGlobalGuiScale = (double)pixelWidth / gUi->canvasWidth;
    render_backend_clear((tRgb)RGB_BACKGROUND_GREY);

    if (!gFontReady) {
        render_backend_flush();
        return;
    }
    set_rgb_colour((tRgb){0.95, 0.95, 0.97});
    snprintf(text, sizeof(text), "%s%s", gUi->product, gEffect ? " FX" : "");
    render_text(mainArea, (tRectangle){{MARGIN_X, TITLE_Y}, {0.0, 18.0}}, text);

    if ((gUi->pages != NULL) && !gUi->frontAlone) {
        draw_tabs();
    }

    if (gUi->hooks.drawBefore != NULL) {
        gUi->hooks.drawBefore(user);   // after the tabs, which a patch bar may line up with
    }
    layout();

    if (front_shown() != NULL) {   // notes §24: its page has no sections
        synthlib_front_panel_draw(front_shown(), &kFrontSource, user);
    }

    for (uint32_t k = 0; k < gCardCount; k++) {
        render_panel_overlay(mainArea, gCard[k], (tRgba)CARD_COLOUR);
    }

    for (uint32_t s = 0; s < gPlacedSectionCount; s++) {
        tPlacedSection * ps  = &gPlacedSections[s];
        bool             lit = lit_when(ps->section->lit);

        if (!gUi->cards) {
            set_rgb_colour(lit ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_5);
            render_text(mainArea, (tRectangle){{ps->x, ps->y}, {0.0, 12.0}}, ps->section->title);
        } else if ((ps->section->title != NULL) && (ps->section->title[0] != '\0')) {
            card_heading(gCard[ps->card], ps->x, ps->y, ps->section->title, lit ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_5,
                         lit ? (tRgb){ps->section->colour[0], ps->section->colour[1], ps->section->colour[2]}
                                                                                                              : (tRgb)RGB_PANEL_UNAVAILABLE);
        }

        if (gUi->hooks.drawHeading != NULL) {
            gUi->hooks.drawHeading(user, ps->section, ps->x, ps->y);
        }

        if (!gUi->cards) {
            set_rgb_colour((tRgb)RGB_GREY_5);
            render_line(mainArea, (tCoord){ps->x, ps->y + 15.0}, (tCoord){ps->x + ps->w - 6.0, ps->y + 15.0}, 1.0);
        }

        if (ps->section->envelope != NULL) {   // notes §10
            int  hover = -1;
            bool held  = (gEnvGrabbed != NULL) && (gEnvGrabbed->section == ps->section);

            if (!held && (gEnvGrabbed == NULL) && (envelope_at(gMouse, &hover) != ps)) {
                hover = -1;
            }
            synthlib_envelope_draw(ps->envelope, ps->section->envelope, &gEnvValues,
                                   (tRgb){ps->section->colour[0], ps->section->colour[1], ps->section->colour[2]}, hover, held ? gEnvPoint : -1);
        }
    }

    for (uint32_t i = 0; i < gPlacedCount; i++) {
        tPlaced *                pc     = &gPlaced[i];
        const tSynthLibControl * c      = pc->control;
        bool                     lit    = control_lit(pc);
        tRgb                     colour = {pc->section->colour[0], pc->section->colour[1], pc->section->colour[2]};

        if (gUi->hooks.colour != NULL) {   // notes §18
            colour = gUi->hooks.colour(c->paramId, colour);
        }
        tRectangle               button = {{pc->x, pc->dial.coord.y + ((DIAL_SIZE - BUTTON_H) / 2.0)}, {pc->w - 6.0, BUTTON_H}};

        if (gUi->cards) {   // notes §21: the same clearance either side
            button.coord.x += CARD_BUTTON_INSET;
            button.size.w   = pc->w - (2.0 * (CARD_BUTTON_INSET + DRAW_BUTTON_MARGIN));
        }
        colour = lit ? colour : (tRgb)RGB_PANEL_UNAVAILABLE;   // notes §4: grey means only this
        set_rgb_colour(lit ? (tRgb)RGB_GREY_7 : (tRgb)RGB_GREY_5);
        fitted_text(pc->x, pc->w, pc->dial.coord.y - 14.0, c->label);
        int32_t                  shown  = control_text(c, text, sizeof(text));

        if (c->kind == eSynthLibControlCustom) {   // notes §14
            if (gUi->hooks.drawControl != NULL) {
                gUi->hooks.drawControl(user, c, pc->x, pc->w, pc->dial, colour);
            }
        } else if (is_off_on(c)) {   // lit when on, its colour dimmed when off
            bool         on   = (c->kind == eSynthLibControlToggle) ? (step_of(c) > 0) : !off_name(c->names[(step_of(c) > 0) ? 1 : 0]);
            tRgb         face = on ? colour : synthlib_button_off_colour(colour);
            const char * warn = (on && (gUi->hooks.warning != NULL)) ? gUi->hooks.warning(gUser, c->paramId) : NULL;

            if (warn != NULL) {   // notes §11
                face = (tRgb)WARNING_COLOUR;
                snprintf(text, sizeof(text), "%s", warn);
            }
            face = synthlib_button_held(pc) ? synthlib_button_held_colour(face) : face;
            fitted_button(button, text, face, (on && lit) ? (tRgb)RGB_BLACK : (tRgb)RGB_PANEL_OFF_TEXT, gUi->cards);
        } else if (c->kind == eSynthLibControlChoice) {
            fitted_button(button, text, synthlib_button_held(pc) ? synthlib_button_held_colour(colour) : colour, (tRgb)RGB_BLACK, gUi->cards);
        } else {
            if ((c->paramId < SYNTHLIB_PANEL_UI_MAX_PARAMS) && (gUnityStep[c->paramId] > 0) && (shown == gUnityStep[c->paramId])) {
                colour = (tRgb)UNITY_COLOUR;   // notes §12
            }
            render_dial(mainArea, pc->dial, (uint32_t)shown, (uint32_t)steps_of(c) + 1u, 0, colour);

            if (gUi->hooks.drawDial != NULL) {
                gUi->hooks.drawDial(user, c->paramId, pc->dial, shown, (uint32_t)steps_of(c) + 1u, colour);
            }
            set_rgb_colour(lit ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_5);
            fitted_text(pc->x, pc->w, pc->dial.coord.y + DIAL_SIZE + (gUi->cards ? CARD_VALUE_GAP : 6.0), text);
        }

        if (gUi->hooks.drawBeside != NULL) {   // notes §17
            gUi->hooks.drawBeside(user, c->paramId, (tRectangle){{pc->x, pc->dial.coord.y - 16.0}, {pc->w, DIAL_SIZE + 36.0}});
        }
    }

    if (gUi->hooks.drawAfter != NULL) {
        gUi->hooks.drawAfter(user);
    }
    draw_tooltip();
    render_menu_bar(menu_bar(), synthlib_panel_ui_menu_bar_rect());

    if (gUi->tick != NULL) {
        gUi->tick();
    }
    synthlib_popups_tick();
    synthlib_popups_render();  // menus and dialogues, front-most last
    render_backend_flush();
}

// ---- Input --------------------------------------------------------------------------------------------------

static const tPlaced * hit(double x, double y) {
    for (uint32_t i = 0; i < gPlacedCount; i++) {
        tPlaced * pc = &gPlaced[i];

        if ((x >= pc->x) && (x < pc->x + pc->w) && (y >= pc->dial.coord.y - 16.0) && (y < pc->dial.coord.y + DIAL_SIZE + 20.0)) {
            return pc;
        }
    }

    return NULL;
}

// notes §13: a list of up to 32 in columns of 8; a longer one of short entries in 16 narrow columns, of long
// ones in columns of 22
static void open_list(tRectangle under, const char *const * names, int steps, uint32_t fixedColumns, double fixedCellW, tCoord pressAt) {
    int      count   = 0;
    double   widest  = 0.0;

    while ((count <= steps) && (count < MENU_MAX) && (names[count] != NULL)) {
        widest = fmax(widest, get_text_width(names[count], STANDARD_TEXT_HEIGHT, eNoCache) + (2.0 * MENU_TEXT_PAD));
        count++;
    }

    for (int i = 0; i < count; i++) {
        gMenuItems[i] = (tMenuItem){
            .label = names[i], .colour = (tRgb)MENU_BG, .action = menu_action, .param = (uint32_t)i
        };
    }

    gMenuItems[count] = (tMenuItem){
        .label = NULL, .action = NULL
    };
    gMenuChoice       = -1;
    uint32_t columns = (uint32_t)((count + MENU_ROWS_PER_COLUMN - 1) / MENU_ROWS_PER_COLUMN);
    double   cellW   = MENU_CELL_W;

    if ((count > MENU_LONG) && (widest <= MENU_NARROW_W)) {
        columns = MENU_LONG_COLUMNS;
        cellW   = MENU_NARROW_W;
    } else if (count > MENU_LONG) {
        columns = (uint32_t)((count + MENU_ROWS_LONG - 1) / MENU_ROWS_LONG);
        cellW   = fmax(MENU_CELL_W_LONG, widest);

        if ((count > MENU_HUGE) && (gUi != NULL) && (columns * cellW > gUi->canvasWidth)) {
            cellW   = fmax(widest, MENU_NARROW_W);
            columns = (uint32_t)fmax(1.0, fmin((double)columns, floor(gUi->canvasWidth / cellW)));
        }
    }

    if (fixedColumns > 0) {
        columns = fixedColumns;
        cellW   = fixedCellW;
    }
    open_context_menu(below_rect(under), gMenuItems, columns, cellW);
    gOpeningClick = true;
    gOpeningAt    = pressAt;
}

static void open_value_menu(const tPlaced * pc, tCoord pressAt) {
    gMenuChosen = NULL;
    gMenuFor    = pc->control;
    open_list(pc->dial, names_of(pc->control), steps_of(pc->control), 0, 0.0, pressAt);
}

void synthlib_panel_ui_open_menu(tRectangle under, const char *const * names, int count, uint32_t columns, double cellWidth,
                                 void (*chosen)(void * user, int index), tCoord pressAt) {
    gMenuFor    = NULL;
    gMenuChosen = chosen;
    open_list(under, names, count - 1, columns, cellWidth, pressAt);
}

// a press on a dial: a double-click resets it (notes §1), otherwise it is held; true when held
static bool grab(void * user, const tSynthLibControl * c, tRectangle dial, bool resets) {
    uint32_t id = c->paramId;

    if (resets && double_clicked(c) && (id < SYNTHLIB_PANEL_UI_MAX_PARAMS) && gHasDefault[id]) {
        edited(user, id, gDefault[id]);
        return false;
    }
    gGrabbed      = c;
    gGrabValue    = value_of(id);
    gGrabDial     = dial;
    gGrabSweep    = DIAL_SWEEP;
    gGrabMiddle   = 0.0;
    gGrabSlideX   = 0.0;
    gGrabSlideY   = 0.0;
    gGrabOwn.turn = NULL;
    return true;
}

static bool grab_front(void * user, const tSynthLibFrontGrab * what) {
    static uint32_t          pressed[SYNTHLIB_PANEL_UI_MAX_PARAMS / 32];   // an address for each id's double click
    const tSynthLibControl * c = control_of(what->paramId, NULL);

    if (what->turn != NULL) {
        if (!what->places && double_clicked(&pressed[what->id % (SYNTHLIB_PANEL_UI_MAX_PARAMS / 32)])) {
            what->turn(user, what->id, what->reset);
            return false;
        }
        gOwnControl.steps = what->steps;
        gGrabbed          = &gOwnControl;
        gGrabValue        = what->at;
        gGrabDial         = what->dial;
        gGrabOwn          = *what;
    } else if ((c == NULL) || !grab(user, c, what->dial, !what->places)) {
        return false;
    }
    gGrabSweep  = what->sweep;
    gGrabMiddle = what->middle;
    gGrabSlideX = what->slideX;
    gGrabSlideY = what->slideY;
    gGrabFrom   = what->at;
    gGrabAt     = gMouse;
    return true;
}

static void grabbed_to(void * user, double value) {
    gGrabValue = fmin(1.0, fmax(0.0, value));

    if (gGrabOwn.turn != NULL) {
        gGrabOwn.turn(user, gGrabOwn.id, gGrabValue);
    } else {
        edited(user, gGrabbed->paramId, gGrabValue);
    }
}

// ---- The front panel's parameters - notes §24 ----------------------------------------------------------------

static bool front_has(uint32_t paramId) {
    return control_of(paramId, NULL) != NULL;
}

static int32_t front_steps(uint32_t paramId) {
    return steps_of(control_of(paramId, NULL));
}

static int32_t front_text(uint32_t paramId, char * out, size_t len) {
    return control_text(control_of(paramId, NULL), out, len);
}

static void front_name(uint32_t paramId, bool full, char * out, size_t len) {
    const tSynthLibSection * section = NULL;
    const tSynthLibControl * control = control_of(paramId, &section);
    bool                     titled  = full && (section->title != NULL) && (section->title[0] != '\0');

    snprintf(out, len, "%s%s%s", titled ? section->title : "", titled ? " " : "", control->label);
}

static const tSynthLibFrontSource kFrontSource = {
    .has    = front_has,
    .values = synthlib_panel_ui_values,
    .steps  = front_steps,
    .text   = front_text,
    .name   = front_name,
    .edit   = synthlib_panel_ui_edit,
    .grab   = grab_front,
    .undo   = front_undo,
};

// A press opens a list's menu, flips nothing yet (an Off/On flips on its release), resets a double-clicked dial,
// or grabs a dial; true when it grabbed one, so the view holds the pointer
static bool press_gesture(void * user, double x, double y) {
    // the popups first: a dialogue takes every press, a menu the presses on it, the menu bar its own; a press
    // anywhere else while a menu is open only closes it
    if (synthlib_popups_dispatch_click((tCoord){x, y}, mouseButtonLeftDown)) {
        return false;
    }

    if (gContextMenu.active) {
        close_context_menu();
        gMenuFor = NULL;
        return false;
    }
    gUser  = user;
    gMouse = (tCoord){
        x, y
    };

    if ((gUi->hooks.press != NULL) && gUi->hooks.press(user, (tCoord){x, y})) {
        return false;
    }

    for (uint32_t p = 0; (gUi->pages != NULL) && !gUi->frontAlone && (p < gUi->pageCount) && (p < MAX_PAGES); p++) {
        if (within_rectangle((tCoord){x, y}, draw_button_bounds(gTabs[p]))) {
            synthlib_button_press(&gTabs[p]);
            return false;
        }
    }

    if (front_shown() != NULL) {   // notes §24
        return synthlib_front_panel_press(front_shown(), &kFrontSource, user, (tCoord){x, y});
    }
    layout();
    int                    point = -1;
    const tPlacedSection * env   = envelope_at((tCoord){x, y}, &point);

    if (env != NULL) {   // notes §10: the point follows the pointer, which stays in view
        gEnvGrabbed = env;
        gEnvPoint   = point;
        gEnvGrabAt  = (tCoord){
            x, y
        };
        return true;
    }
    const tPlaced *        pc    = hit(x, y);

    if (pc == NULL) {
        return false;
    }

    if (no_engine(pc->control) || (gUi->dimmedRefusesEdits && !control_lit(pc))) {
        return false;   // notes §3: greyed, it does nothing in this mode
    }

    if (pc->control->kind == eSynthLibControlCustom) {   // notes §14
        bool taken = (gUi->hooks.pressControl != NULL) && gUi->hooks.pressControl(user, pc->control, pc->x, pc->w, pc->dial, (tCoord){x, y});

        if (!taken && (gUi->hooks.releaseControl != NULL)) {   // notes §19
            synthlib_button_press(pc);
        }
        return false;
    }

    if (is_toggle(pc->control)) {   // flips on the release
        synthlib_button_press(pc);
        return false;
    }

    if (pc->control->kind == eSynthLibControlChoice) {
        open_value_menu(pc, (tCoord){x, y});
        return false;
    }
    return grab(user, pc->control, pc->dial, true);
}

void synthlib_panel_ui_drag_by(void * user, double dx, double dy) {
    double move  = (gDialMode == eDialModeHorizontal) ? dx : -dy;  // up or right raises it

    if (shift_modifier_held()) {
        move *= DRAG_FINE;   // notes §2
    }

    if (gGrabbed == NULL) {
        return;
    }
    bool   onOff = (gGrabOwn.turn == NULL) && (steps_of(gGrabbed) == 1);

    grabbed_to(user, gGrabValue + (move / (onOff ? DRAG_SWITCH : DRAG_PIXELS)));
}

bool synthlib_panel_ui_keeps_pointer(void * user) {
    (void)user;
    return (gDialMode == eDialModeRotary) || (gGrabSlideX != 0.0) || (gGrabSlideY != 0.0) || (gEnvGrabbed != NULL) || synthlib_front_panel_drags();
}

// Rotary: the pointer stays, and the dial takes its angle
void synthlib_panel_ui_drag_to(void * user, double x, double y) {
    gMouse = (tCoord){
        x, y
    };                         // where a held Prev or Next is, for its repeats

    if ((front_shown() != NULL) && synthlib_front_panel_drags()) {
        synthlib_front_panel_drag_to(front_shown(), &kFrontSource, user, gMouse);
        return;
    }

    if (gEnvGrabbed != NULL) {   // notes §10
        tEnvEdit edits[2];
        int      n = synthlib_envelope_drag(gEnvGrabbed->envelope, gEnvGrabbed->section->envelope, &gEnvValues, gEnvPoint, gEnvGrabAt,
                                            (tCoord){x, y}, shift_modifier_held(), edits);

        for (int i = 0; i < n; i++) {
            edited(user, edits[i].paramId, edits[i].normalized);
        }

        return;
    }

    if ((gGrabbed == NULL) || (steps_of(gGrabbed) <= 0)) {
        return;
    }

    if ((gGrabSlideX != 0.0) || (gGrabSlideY != 0.0)) {   // a slider goes with the pointer in every mode
        double moved = (gGrabSlideX != 0.0) ? ((x - gGrabAt.x) / gGrabSlideX) : ((gGrabAt.y - y) / gGrabSlideY);

        grabbed_to(user, round(fmin(1.0, fmax(0.0, gGrabFrom + (moved * (shift_modifier_held() ? DRAG_FINE : 1.0)))) * steps_of(gGrabbed)) / steps_of(gGrabbed));
        return;
    }
    uint32_t range = (uint32_t)steps_of(gGrabbed) + 1;

    if (gGrabSweep != DIAL_SWEEP) {   // turned about its middle, then
        double a = -gGrabMiddle * M_PI / 180.0, cx = gGrabDial.coord.x + (gGrabDial.size.w / 2.0), cy = gGrabDial.coord.y + (gGrabDial.size.h / 2.0);
        double dx = x - cx, dy = y - cy;

        x = cx + (dx * cos(a)) - (dy * sin(a));
        y = cy + (dx * sin(a)) + (dy * cos(a));   // a selector's narrower travel
        double at = (double)angle_to_value(calculate_mouse_angle((tCoord){x, y}, gGrabDial), SELECTOR_RANGE) / (SELECTOR_RANGE - 1.0);

        grabbed_to(user, round((0.5 + ((at - 0.5) * DIAL_SWEEP / gGrabSweep)) * (range - 1u)) / (range - 1u));
        return;
    }
    grabbed_to(user, (double)angle_to_value(calculate_mouse_angle((tCoord){x, y}, gGrabDial), range) / (double)steps_of(gGrabbed));
}

// A release ends a drag, and is where a menu's choice is taken (the press opened it, the release on an item picks)
static void release_gesture(void * user, double x, double y) {
    gGrabbed    = NULL;
    gMenuChoice = -1;
    gEnvGrabbed = NULL;
    gEnvPoint   = -1;

    // an Off/On button flips if the release lands on it (buttonPress.h §1); one that repeated has stepped already (§4)
    bool         repeated = synthlib_button_repeated();
    const void * held     = synthlib_button_release();

    if ((front_shown() != NULL) && synthlib_front_panel_release(front_shown(), &kFrontSource, user, held, (tCoord){x, y}, repeated)) {
        return;
    }

    if (repeated) {
        return;
    }

    if (held != NULL) {
        for (uint32_t p = 0; (gUi->pages != NULL) && (p < gUi->pageCount) && (p < MAX_PAGES); p++) {
            if (synthlib_button_clicked(held, &gTabs[p], draw_button_bounds(gTabs[p]), (tCoord){x, y})) {
                show_page(p);
                return;
            }
        }

        if ((gUi->hooks.release != NULL) && gUi->hooks.release(user, held, (tCoord){x, y})) {
            return;
        }

        for (uint32_t i = 0; i < gPlacedCount; i++) {
            const tPlaced * pc = &gPlaced[i];

            if ((held == pc) && (hit(x, y) == pc) && (pc->control->kind == eSynthLibControlCustom)) {   // notes §19
                (void)gUi->hooks.releaseControl(user, pc->control, pc->x, pc->w, pc->dial, (tCoord){x, y});
            } else if ((held == pc) && (hit(x, y) == pc)) {
                edited(user, pc->control->paramId, (value_of(pc->control->paramId) >= 0.5) ? 0.0 : 1.0);
            }
        }

        return;
    }

    // the release of the click that opened a menu is not a choice, even where the menu opened under the pointer
    if (gOpeningClick) {
        gOpeningClick = false;

        if (gContextMenu.active && (fabs(x - gOpeningAt.x) <= OPENING_RELEASE_SLOP) && (fabs(y - gOpeningAt.y) <= OPENING_RELEASE_SLOP)) {
            return;
        }
    }

    if (synthlib_popups_dispatch_click((tCoord){x, y}, mouseButtonLeftUp) && (gMenuChoice >= 0) && (gMenuFor != NULL)) {
        edited(user, gMenuFor->paramId, (double)gMenuChoice / steps_of(gMenuFor));

        if (gUi->hooks.chose != NULL) {   // notes §22
            gUi->hooks.chose(user, gMenuFor->paramId, gMenuChoice);
        }
    } else if ((gMenuChoice >= 0) && (gMenuChosen != NULL)) {   // notes §14: chosen in a product's own list
        gMenuChosen(user, gMenuChoice);
        gMenuChosen = NULL;
    }

    if (!gContextMenu.active) {
        gMenuFor    = NULL;
        gMenuChosen = NULL;
    }
}

void synthlib_panel_ui_scroll(void * user, double x, double y, double dy) {
    (void)user;
    (void)x;
    (void)y;

    if (synthlib_popups_dispatch_scroll(-dy / 20.0)) {
        return;
    }

    if (gContextMenu.active) {
        context_menu_scroll(dy / 20.0);
    } else if (front_shown() != NULL) {
        (void)synthlib_front_panel_scroll(front_shown(), -dy);
    }
}

static bool command_held(void) {
#if defined (__APPLE__)
    return cmd_modifier_held();
#else
    return ctrl_modifier_held();
#endif
}

static bool key_gesture(void * user, int glfwKey, unsigned int codepoint, bool isRepeat) {
    int action = isRepeat ? GLFW_REPEAT : GLFW_PRESS;

    if ((glfwKey == GLFW_KEY_ESCAPE) && gContextMenu.active && !synthlib_popups_modal_active()) {
        close_context_menu();
        gMenuFor = NULL;
        return true;
    }

    if (!synthlib_popups_modal_active() && !gContextMenu.active && (gUi->hooks.key != NULL) && gUi->hooks.key(user, glfwKey, codepoint)) {
        return true;
    }

    if (glfwKey != GLFW_KEY_UNKNOWN) {
        return synthlib_popups_dispatch_key(glfwKey, 0, action);
    }
    return (codepoint >= 0x20u) && (codepoint != 0x7Fu) && !command_held() && synthlib_popups_dispatch_char(codepoint);   // a command is not text
}

// notes §16: a press opens a step, its release closes it, so a drag, a menu's choice or a preset loaded is one
bool synthlib_panel_ui_press(void * user, double x, double y) {
    synthlib_undo_open(user);
    return press_gesture(user, x, y);
}

void synthlib_panel_ui_release(void * user, double x, double y) {
    release_gesture(user, x, y);
    synthlib_undo_commit(user);
}

bool synthlib_panel_ui_key(void * user, int glfwKey, unsigned int codepoint, bool isRepeat) {
    gUser = user;

    // Cmd-Z, Shift-Cmd-Z (Ctrl elsewhere, and Ctrl-Y), where the host lets the keys through: notes §16
    unsigned int letter = codepoint | 0x20u;

    if (command_held() && !synthlib_popups_modal_active() && ((letter == 'z') || (letter == 'y'))) {
        undo_or_redo((letter == 'y') || shift_modifier_held());
        return true;
    }
    synthlib_undo_open(user);

    bool         taken  = key_gesture(user, glfwKey, codepoint, isRepeat);

    synthlib_undo_commit(user);
    return taken;
}
