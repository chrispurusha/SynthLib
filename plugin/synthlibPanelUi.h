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

#ifndef SYNTHLIB_PANEL_UI_H
#define SYNTHLIB_PANEL_UI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "synthlibTypes.h"
#include "utilsGraphics.h"
#include "menuBar.h"
#include "contextMenu.h"
#include "envelopeView.h"
#include "controlHelp.h"
#include "synthlibFrontPanel.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_PANEL_UI_MAX_PARAMS    (8192)   // host ids, every layer of a product with layers (Z1Alike has 1574)
#define SYNTHLIB_PANEL_UI_MENU_BAR_H    (20.0)

typedef enum {
    eSynthLibControlDial = 0,
    eSynthLibControlChoice,    // a button opening a list of its values; a choice of two flips instead (notes §4)
    eSynthLibControlToggle,    // Off / On, flipped by a click, whatever its names
    eSynthLibControlGap,       // notes §14: an empty place in the row
    eSynthLibControlCustom     // notes §14: drawn and pressed by the product's drawControl and pressControl hooks
} tSynthLibControlKind;

// notes §3: lit only while a list parameter stands at one entry; steps 0 is always lit
typedef struct {
    uint32_t param;
    int32_t  steps;
    int32_t  step;
} tSynthLibLitWhen;

typedef struct {
    uint32_t             paramId;
    const char *         label;
    tSynthLibControlKind kind;
    int32_t              steps;     // a dial's positions less one; a choice's entries less one
    double               plainMin;
    double               plainStep; // a dial's plain value is plainMin + step x plainStep
    const char *         format;    // a dial's text, printf of its plain value; NULL "%.0f"
    const char *const *  names;     // a choice's entries
    tSynthLibLitWhen     lit;
} tSynthLibControl;

typedef struct {
    const char *             title;
    double                   colour[3];
    const tSynthLibControl * controls;
    uint32_t                 count;
    bool                     newRow;   // starts a row of its own
    tSynthLibLitWhen         lit;      // the whole section; it still takes edits while dimmed
    const tEnvelope *        envelope; // notes §10: drawn in columns at the section's start; NULL for none
} tSynthLibSection;

// notes §9: a page of sections behind a tab the panel draws
typedef struct {
    const char *             title;
    const tSynthLibSection * sections;
    uint32_t                 count;
} tSynthLibPage;

// notes §23: the name a control on these pages shows for a value, for a host's own text; false where it shows a number
static inline bool synthlib_panel_value_name(const tSynthLibPage * pages, uint32_t pageCount, uint32_t paramId, double normalized, char * out, size_t len) {
    for (uint32_t p = 0; p < pageCount; p++) {
        for (uint32_t s = 0; s < pages[p].count; s++) {
            for (uint32_t c = 0; c < pages[p].sections[s].count; c++) {
                const tSynthLibControl * control = &pages[p].sections[s].controls[c];

                if (  (control->paramId != paramId) || (control->steps < 1) || (control->kind == eSynthLibControlGap)
                   || ((control->names == NULL) && (control->kind != eSynthLibControlToggle))) {
                    continue;
                }
                double                   at      = (normalized < 0.0) ? 0.0 : ((normalized > 1.0) ? 1.0 : normalized);
                int32_t                  step    = (int32_t)((at * control->steps) + 0.5);

                snprintf(out, len, "%s", (control->names != NULL) ? control->names[step] : ((step > 0) ? "ON" : "OFF"));
                return true;
            }
        }
    }

    return false;
}

// notes §7: what a product adds around the sections. Every hook is OPTIONAL. values[] are the parameters of what
// is shown (from the parameter base, notes §8), normalized, indexed by a control's paramId.
typedef struct {
    void (*drawBefore)(void * user);                                                            // after the title, before the sections
    void (*drawHeading)(void * user, const tSynthLibSection * section, double x, double y);     // beside its title
    bool (*press)(void * user, tCoord at);                                                      // before the controls; true if taken
    bool (*release)(void * user, const void * held, tCoord at);                                 // a button it armed with synthlib_button_press
    bool (*key)(void * user, int glfwKey, unsigned int codepoint);                              // with no popup open; true if taken
    bool (*lit)(void * user, uint32_t paramId, const double * values);                          // false dims it, as tSynthLibLitWhen does
    bool (*text)(void * user, uint32_t paramId, const double * values, char * out, size_t len); // false: the panel's
    bool (*units)(uint32_t paramId, const double * values, char * out, size_t len);             // a dial's text in its unit, after text
    // notes §11: last word on a control - what it shows and where its dial points; false leaves both
    bool (*display)(uint32_t paramId, const double * values, int32_t * step, char * out, size_t len);
    const char * (*warning)(void * user, uint32_t paramId);                             // notes §11: an Off/On that is on but cannot work: amber, saying why
    void (*drawAfter)(void * user);                                                     // after the sections, before the menu bar
    const char *const * (*names)(void * user, uint32_t paramId, const double * values); // notes §14: a list's entries now; NULL its own
    // notes §14: a Custom control, in its column (x, w) with its dial's square; press true if taken
    void (*drawControl)(void * user, const tSynthLibControl * control, double x, double w, tRectangle dial, tRgb colour);
    bool (*pressControl)(void * user, const tSynthLibControl * control, double x, double w, tRectangle dial, tCoord at);
    void (*drawDial)(void * user, uint32_t paramId, tRectangle dial, int32_t shown, uint32_t range, tRgb colour); // over a dial
    bool (*shown)(void * user, const tSynthLibSection * section, const double * values);                          // notes §15: false leaves it out of the page
    void (*drawBeside)(void * user, uint32_t paramId, tRectangle column);                                         // notes §17: after each control, its column
    tRgb (*colour)(uint32_t paramId, tRgb sectionColour);                                                         // notes §18: a control's own colour
    // notes §19: a Custom control's buttons, on the release over the control pressed; pressControl, if set, is asked first
    bool (*releaseControl)(void * user, const tSynthLibControl * control, double x, double w, tRectangle dial, tCoord at);
    void (*chose)(void * user, uint32_t paramId, int32_t step);                                                   // notes §22: after a list's pick has been sent
    bool (*edit)(void * user, uint32_t hostId, double normalized);                                                // notes §28: true for a control the product keeps itself, which no host hears of
    const char * (*tooltip)(uint32_t paramId);                                                                    // notes §29: a control's help; NULL the shared text
    const char * (*tooltipAt)(void * user, tCoord at, tRectangle * area);                                         // notes §29: help on what the product draws itself, and where that is
} tSynthLibPanelUiHooks;

typedef struct {
    const char *             product;            // drawn at the top left
    double                   canvasWidth;
    double                   controlWidth;       // 0: 58, ten to a 600-unit row
    double                   sectionsTop;        // 0: under the title
    bool                     dimmedRefusesEdits; // notes §3: a dimmed control does nothing, instead of being prepared
    bool                     fitChoices;         // notes §14: a list button as wide as its longest entry, up to two columns
    bool                     cards;              // notes §21: each section on a card of its own, on one grid of columns
    bool                     tabsAsTitled;       // notes §21: tabs only as wide as their titles, where a product draws beside them
    const tSynthLibSection * sections;
    uint32_t                 sectionCount;
    uint32_t                 paramCount;         // the parameters sync() reads from the host; 0 when the product syncs
    const tSynthLibPage *    pages;              // notes §9: tabs drawn at tabsTop; NULL for the sections above
    uint32_t                 pageCount;
    double                   tabsTop;
    // notes §10: an envelope's times and levels from its dials; NULL as tEnvValues says
    double (*envSeconds)(uint32_t paramId, double normalized, void * user);
    double (*envLevel)(uint32_t paramId, double normalized, void * user);
    const tMenuBarItem *        menuBar;
    void (*tick)(void);                          // OPTIONAL, once a frame before the popups: the product's update check
    const tSynthLibFrontPanel * front;           // notes §24: the instrument's own front panel, drawn on frontPage
    uint32_t                    frontPage;
    bool                        frontAlone;      // notes §27: the front panel only, whatever the page, with no tabs
    const tSynthLibHelp *       help;            // notes §29: what its controls do, where the shared words do not say it; PANEL for a front panel's own
    uint32_t                    helpCount;
    tSynthLibPanelUiHooks       hooks;
} tSynthLibPanelUi;

// Once per process, before the first view: the product's prefs file, and the dial mode and look saved in it
void synthlib_panel_ui_prefs_init(const char * product);
tCoord synthlib_panel_ui_pointed(void);   // on the canvas
tDialMode synthlib_panel_ui_dial_mode(void);
void synthlib_panel_ui_set_dial_mode(tDialMode mode);     // and saves it
void synthlib_panel_ui_set_look(tDialLook look);          // applied and saved
void synthlib_panel_ui_open_controls_menu(tCoord anchor); // notes §6: the Controls menu every panel shares
// the same with a product's own items after the shared ones (at most 8; each item's own action and label)
void synthlib_panel_ui_open_controls_menu_with(tCoord anchor, const tMenuItem * extra, uint32_t extraCount);
tRectangle synthlib_panel_ui_menu_bar_rect(void);

// From the panel's init(): the tables (static storage), and the font
void synthlib_panel_ui_init(const tSynthLibPanelUi * ui, const char * fontPath);
void synthlib_panel_ui_set_default(uint32_t paramId, double normalized);                // notes §1: a double-click goes back to it
void synthlib_panel_ui_set_steps(uint32_t paramId, int32_t steps);                      // over the control's own, from a parameter table
void synthlib_panel_ui_set_sections(const tSynthLibSection * sections, uint32_t count); // notes §9: a page of a product's own tabs
void synthlib_panel_ui_set_unity(uint32_t paramId, int32_t step, int32_t steps);        // notes §12: marked gold there, and its default
void synthlib_panel_ui_set_effect(bool effect, uint32_t engineParam);                   // notes §26: every frame; "FX" in the title, that control greyed
bool synthlib_panel_ui_is_effect(void);
uint32_t synthlib_panel_ui_page(void);                                                  // notes §9: the page shown
// notes §25: an instrument's COMPARE. Keep the edited sound, load the stored one, then the edits back; false when none is kept
void synthlib_panel_ui_compare_keep(void * user);
bool synthlib_panel_ui_compare_back(void * user);
bool synthlib_panel_ui_comparing(void * user);
void synthlib_panel_ui_show_page(uint32_t page);                                        // as its tab does
tRectangle synthlib_panel_ui_tab_rect(uint32_t page);                                   // where its tab was last drawn
// notes §14: a product's own list under a rectangle, in columns of cellWidth (0 columns: as a list control's;
// 0 width: fitted); chosen(user, index) on the release that picks
void synthlib_panel_ui_open_menu(tRectangle under, const char *const * names, int count, uint32_t columns, double cellWidth, void (*chosen)(void * user, int index), tCoord pressAt);
void synthlib_panel_ui_draw_card(tRectangle r, const char * title, tRgb colour);                     // notes §21: under what a product draws itself; title NULL for none
void synthlib_panel_ui_fitted_button(tRectangle r, const char * text, tRgb colour, tRgb textColour); // its text shrunk to fit

// notes §8: the parameters shown are the host's from this id on (a layer's), every paramId in the tables offset by it
void synthlib_panel_ui_set_param_base(uint32_t base);
void synthlib_panel_ui_set_value(uint32_t hostId, double normalized);         // for a product doing its own sync
const double * synthlib_panel_ui_values(void);                                // every host id's, as the panel holds them
void synthlib_panel_ui_edit(void * user, uint32_t hostId, double normalized); // a product's own control, through the host

// notes §24: for a product's front panel (synthlibFrontPanel.c)

// tSynthLibPanel's callbacks (synthlibPanelView.h): a product names these in its own tSynthLibPanel
void synthlib_panel_ui_sync(void * user);
void synthlib_panel_ui_frame(void * user, int pixelWidth, int pixelHeight);
bool synthlib_panel_ui_press(void * user, double x, double y);
void synthlib_panel_ui_drag_by(void * user, double dx, double dy);
bool synthlib_panel_ui_keeps_pointer(void * user);
void synthlib_panel_ui_drag_to(void * user, double x, double y);
void synthlib_panel_ui_release(void * user, double x, double y);
void synthlib_panel_ui_scroll(void * user, double x, double y, double dy);
bool synthlib_panel_ui_key(void * user, int glfwKey, unsigned int codepoint, bool isRepeat);
void synthlib_panel_ui_pointer(double x, double y);
bool synthlib_panel_ui_menu_active(void);

#ifdef __cplusplus
}
#endif

#endif // SYNTHLIB_PANEL_UI_H
