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
// Notes: Docs/code-notes/alertDialog.c.md - "// notes §k" refers there.

#define GL_SILENCE_DEPRECATION    1
#include <math.h>
#include <GLFW/glfw3.h>

#include <stdio.h>
#include <string.h>

#include "synthlibDefs.h"
#include "geometry.h"
#include "utilsGraphics.h"
#include "synthlibHost.h"
#include "synthlibGlobals.h"
#include "contextMenu.h"
#include "alertDialog.h"

// Every buffer here is a fixed size chosen against what the dialog can actually hold: the panel is
// kPanelWidth wide and the message is word-wrapped into it, so both the line length and the line
// count have hard ceilings. Overlong input truncates rather than growing an allocation.
#define ALERT_TITLE_SIZE           (64)
#define ALERT_LABEL_SIZE           (32)
#define ALERT_CHOICE_LABEL_SIZE    (32)
#define ALERT_LINE_SIZE            (128)   // One wrapped line of message text
#define ALERT_MAX_LINES            (256)   // notes §3: an information message, shown a page at a time
#define ALERT_ONE_PAGE_LINES       (32)    // every other kind
#define ALERT_MAX_BANKS            (32)    // NUM_PATCH_BANKS, the larger of the two bank domains

typedef enum {
    alertKindInfo,
    alertKindConfirm,
    alertKindBankConfirm,
    alertKindChoice,
} tAlertKind;

typedef struct {
    bool                      active;
    tAlertKind                kind;
    char                      title[ALERT_TITLE_SIZE];
    char                      messageLine[ALERT_MAX_LINES][ALERT_LINE_SIZE];
    uint32_t                  lineCount;
    uint32_t                  pageStart;     // notes §3: the first line shown, and how many
    uint32_t                  pageLines;
    char                      confirmLabel[ALERT_LABEL_SIZE];
    char                      fieldLabel[ALERT_LABEL_SIZE];
    uint32_t                  selectedBank1Indexed;
    uint32_t                  maxBank1Indexed;
    tAlertConfirmCallback     confirmCallback;
    tAlertBankConfirmCallback bankCallback;

    // alertKindChoice only: labels right-to-left (choiceLabel[0] is rightmost), unused ones empty.
    char                      choiceLabel[3][ALERT_CHOICE_LABEL_SIZE];
    uint32_t                  choiceCount;
    int                       choicePressed;
    tAlertChoiceCallback      choiceCallback;

    tRectangle                panelRect;
    bool                      closePressed;
    bool                      cancelPressed;
    bool                      confirmPressed;
    bool                      pickerPressed;

    // Backing storage for the bank-picker dropdown. bankMenuItems[i].label points into
    // bankLabel[i], so both live for as long as the dialog does and neither ever moves.
    char      bankLabel[ALERT_MAX_BANKS][16];
    tMenuItem bankMenuItems[ALERT_MAX_BANKS + 1];                  // + NULL terminator
} tAlertState;

static tAlertState  sState;

static const double kPanelWidth   = 420.0;
static const double kTitleH       = 26.0;
static const double kMessageLineH = STANDARD_TEXT_HEIGHT + 4.0;

// draw_button() sizes its label text directly off the height of the rectangle passed in (see
// utilsGraphics.cpp), so every button here uses STANDARD_TEXT_HEIGHT for its height, matching the
// text size every other button in the app renders at.
static const double kButtonH      = STANDARD_TEXT_HEIGHT;

static double content_x(void) {
    return sState.panelRect.coord.x + 10.0;
}

static double message_y(void) {
    return sState.panelRect.coord.y + kTitleH + 10.0;
}

static void copy_to(char * dest, size_t destSize, const char * src, const char * fallback) {
    const char * text = ((src != NULL) && (src[0] != '\0')) ? src : fallback;

    if (text == NULL) {
        text = "";
    }
    snprintf(dest, destSize, "%s", text);
}

static void push_line(const char * line) {
    if (sState.lineCount >= ALERT_MAX_LINES) {
        return;  // Message longer than the panel can show; the rest is dropped rather than wrapped
    }
    snprintf(sState.messageLine[sState.lineCount], ALERT_LINE_SIZE, "%s", line);
    sState.lineCount++;
}

// notes §1
static void wrap_message(const char * text, double maxWidth) {
    char   current[ALERT_LINE_SIZE] = {0};
    size_t pos                      = 0;
    size_t len                      = 0;

    sState.lineCount = 0;

    if (text == NULL) {
        return;
    }
    len              = strlen(text);

    while (pos <= len) {
        size_t wordEnd = pos;

        while ((wordEnd < len) && (text[wordEnd] != ' ') && (text[wordEnd] != '\n')) {
            wordEnd++;
        }
        size_t wordLen = wordEnd - pos;

        if (wordLen > 0) {
            char word[ALERT_LINE_SIZE]      = {0};
            char candidate[ALERT_LINE_SIZE] = {0};

            if (wordLen >= ALERT_LINE_SIZE) {
                wordLen = ALERT_LINE_SIZE - 1;
            }
            memcpy(word, &text[pos], wordLen);
            word[wordLen] = '\0';

            if (current[0] == '\0') {
                snprintf(candidate, sizeof(candidate), "%s", word);
            } else {
                snprintf(candidate, sizeof(candidate), "%s %s", current, word);
            }

            if ((current[0] == '\0') || (get_text_width(candidate, STANDARD_TEXT_HEIGHT, eNoCache) <= maxWidth)) {
                snprintf(current, sizeof(current), "%s", candidate);
            } else {
                push_line(current);
                snprintf(current, sizeof(current), "%s", word);
            }
        }

        if (wordEnd >= len) {
            break;
        }

        if (text[wordEnd] == '\n') {
            push_line(current);  // Flush, even when empty — that is the blank line
            current[0] = '\0';
        }
        pos = wordEnd + 1;
    }

    if (current[0] != '\0') {
        push_line(current);
    }
}

static tRectangle close_button_rect(void) {
    return panel_close_button_rect(sState.panelRect);
}

static tRectangle picker_row_rect(void) {
    double y = message_y() + ((double)sState.pageLines * kMessageLineH) + 8.0;

    return (tRectangle){
        {
            content_x(), y
        }, {
            sState.panelRect.size.w - 20.0, kButtonH
        }
    };
}

static tRectangle picker_button_rect(void) {
    tRectangle row = picker_row_rect();
    double     w   = 100.0;

    return (tRectangle){
        {
            row.coord.x + row.size.w - w, row.coord.y
        }, {
            w, kButtonH
        }
    };
}

static double button_row_y(void) {
    return sState.panelRect.coord.y + sState.panelRect.size.h - 10.0 - kButtonH;
}

// A button as wide as its label needs, never narrower than the old fixed 64. Measured uncached: the
// text-width cache is keyed on the pointer, and these label buffers are reused for every dialog.
static double label_button_width(const char * label) {
    double w = get_text_width(label, kButtonH, eNoCache) + 12.0;

    return (w < 64.0) ? 64.0 : w;
}

// notes §3
static uint32_t page_after(uint32_t start) {
    uint32_t next = start + sState.pageLines;

    if (next >= sState.lineCount) {
        return sState.lineCount;
    }

    // between two paragraphs, unless that leaves most of the page empty
    for (uint32_t i = next; i > start + (sState.pageLines / 2); i--) {
        if (sState.messageLine[i][0] == '\0') {
            return i + 1;
        }
    }

    return next;
}

static bool more_pages(void) {
    return (sState.kind == alertKindInfo) && (page_after(sState.pageStart) < sState.lineCount);
}

static const char * fixed_button_label(int fromRight) {
    return (fromRight == 0) ? (more_pages() ? "More" : sState.confirmLabel) : "Cancel";
}

// fromRight: 0 is the rightmost (OK / Confirm), 1 the Cancel to its left. Each sized to its label and
// laid out from the panel's right edge inward, so neither can extend past the panel.
static tRectangle button_rect(int fromRight, double y) {
    double gap       = 8.0;
    double rightEdge = sState.panelRect.coord.x + sState.panelRect.size.w - 10.0;

    for (int i = 0; i < fromRight; i++) {
        rightEdge -= (label_button_width(fixed_button_label(i)) + gap);
    }

    double w         = label_button_width(fixed_button_label(fromRight));

    return (tRectangle){
        {
            rightEdge - w, y
        }, {
            w, kButtonH
        }
    };
}

static void on_bank_picker_item_chosen(int index) {
    sState.selectedBank1Indexed = gContextMenu.items[index].param;
    synthlib_request_redraw();
}

// Rebuilds the bank-picker dropdown's items for the current sState.maxBank1Indexed. Must run
// before the picker button can be clicked (called from show_bank_confirm()).
static void build_bank_picker_items(void) {
    uint32_t i = 0;

    for (i = 0; i < sState.maxBank1Indexed; i++) {
        snprintf(sState.bankLabel[i], sizeof(sState.bankLabel[i]), "Bank %u", i + 1);

        memset(&sState.bankMenuItems[i], 0, sizeof(sState.bankMenuItems[i]));
        sState.bankMenuItems[i].label  = sState.bankLabel[i];
        sState.bankMenuItems[i].colour = (tRgb)RGB_GREY_3;
        sState.bankMenuItems[i].action = on_bank_picker_item_chosen;
        sState.bankMenuItems[i].param  = i + 1;
    }

    memset(&sState.bankMenuItems[i], 0, sizeof(sState.bankMenuItems[i]));  // Terminator
}

// Choice buttons carry real labels ("Pull from Synth"): each is sized to its own text and the row is
// packed from the right edge inward.
static double choice_button_width(uint32_t index) {
    return label_button_width(sState.choiceLabel[index]);
}

static tRectangle choice_button_rect(uint32_t index, double y) {
    const double gap       = 8.0;
    double       rightEdge = sState.panelRect.coord.x + sState.panelRect.size.w - 10.0;

    for (uint32_t i = 0; i < index; i++) {
        rightEdge -= (choice_button_width(i) + gap);
    }

    double       w         = choice_button_width(index);

    return (tRectangle){
        {
            rightEdge - w, y
        }, {
            w, kButtonH
        }
    };
}

// What the whole row needs, so begin_dialog() can widen the panel instead of letting it overflow.
static double choice_row_width(void) {
    double total = 0.0;

    for (uint32_t i = 0; i < sState.choiceCount; i++) {
        total += choice_button_width(i) + ((i > 0) ? 8.0 : 0.0);
    }

    return total;
}

static int choice_button_at(tCoord coord) {
    for (uint32_t i = 0; i < sState.choiceCount; i++) {
        if (within_rectangle(coord, draw_button_bounds(choice_button_rect(i, button_row_y())))) {
            return (int)i;
        }
    }

    return -1;
}

// choice is meaningful only for alertKindChoice; every other kind passes -1 and is driven by
// `confirmed`. Dismissal (Close/Escape) reaches a choice dialog as confirmed == false.
static void finish_choice_dialog(bool confirmed, int choice) {
    tAlertKind                kind      = sState.kind;
    tAlertConfirmCallback     confirmCb = sState.confirmCallback;
    tAlertBankConfirmCallback bankCb    = sState.bankCallback;
    tAlertChoiceCallback      choiceCb  = sState.choiceCallback;
    uint32_t                  bank      = sState.selectedBank1Indexed;

    sState.active          = false;
    sState.confirmCallback = NULL;
    sState.bankCallback    = NULL;
    sState.choiceCallback  = NULL;
    synthlib_request_redraw();

    if ((kind == alertKindChoice) && (choiceCb != NULL)) {
        choiceCb(confirmed ? choice : -1);
        return;
    }

    if ((kind == alertKindConfirm) && (confirmCb != NULL)) {
        confirmCb(confirmed);
    } else if ((kind == alertKindBankConfirm) && (bankCb != NULL)) {
        bankCb(confirmed, bank);
    }
}

// The two-button entry point. On a choice dialog, Enter/affirmative means the rightmost button,
// which is the one show_choice()'s caller passed first.
static void finish_dialog(bool confirmed) {
    if (confirmed && more_pages()) {   // notes §3
        sState.pageStart = page_after(sState.pageStart);
        synthlib_request_redraw();
        return;
    }
    finish_choice_dialog(confirmed, 0);
}

static void begin_dialog(tAlertKind kind, const char * title, const char * message, const char * confirmLabel) {
    sState.active = true;
    sState.kind   = kind;
    copy_to(sState.title, sizeof(sState.title), title, "");
    copy_to(sState.confirmLabel, sizeof(sState.confirmLabel), confirmLabel, "OK");

    // A choice dialog's buttons spell out whole actions, so the row can be wider than the standard
    // panel. Widen to fit rather than let it overflow — callers set the labels before calling in.
    double panelWidth  = kPanelWidth;
    double needed      = 0.0;

    if (kind == alertKindChoice) {
        needed = choice_row_width() + 20.0;
    } else if (kind == alertKindInfo) {
        needed = label_button_width(sState.confirmLabel) + 20.0;
    } else {
        needed = label_button_width(sState.confirmLabel) + 8.0 + label_button_width("Cancel") + 20.0;
    }

    if (needed > panelWidth) {
        panelWidth = needed;
    }
    wrap_message(message, panelWidth - 20.0);

    bool   hasPicker   = (kind == alertKindBankConfirm);
    double around      = kTitleH + 10.0 + 8.0 + (hasPicker ? (kButtonH + 8.0) : 0.0) + 10.0 + kButtonH + 10.0;
    double renderW     = get_render_width() / gGlobalGuiScale;
    double renderH     = get_render_height() / gGlobalGuiScale;

    sState.pageStart      = 0;

    if (kind == alertKindInfo) {   // notes §3: as many lines as the window has room for
        double room = floor((renderH - 20.0 - around) / kMessageLineH);

        sState.pageLines = (room > 8.0) ? (uint32_t)room : 8u;
        sState.pageLines = (sState.lineCount < sState.pageLines) ? sState.lineCount : sState.pageLines;
    } else {
        sState.lineCount = (sState.lineCount < ALERT_ONE_PAGE_LINES) ? sState.lineCount : ALERT_ONE_PAGE_LINES;
        sState.pageLines = sState.lineCount;
    }
    double panelHeight = around + ((double)sState.pageLines * kMessageLineH);

    sState.panelRect      = (tRectangle){
        {
            (renderW - panelWidth) / 2.0, (renderH - panelHeight) / 2.0
        }, {
            panelWidth, panelHeight
        }
    };

    sState.closePressed   = false;
    sState.cancelPressed  = false;
    sState.confirmPressed = false;
    sState.pickerPressed  = false;
    sState.choicePressed  = -1;
    synthlib_request_redraw();
}

void show_alert(const char * title, const char * message) {
    begin_dialog(alertKindInfo, title, message, "OK");
    sState.confirmCallback = NULL;
    sState.bankCallback    = NULL;
}

void show_confirm(const char * title, const char * message, const char * confirmLabel, tAlertConfirmCallback callback) {
    begin_dialog(alertKindConfirm, title, message, confirmLabel);
    sState.confirmCallback = callback;
    sState.bankCallback    = NULL;
}

void show_choice(const char * title, const char * message,
                 const char * label0, const char * label1, const char * label2,
                 tAlertChoiceCallback callback) {
    const char * labels[3] = {label0, label1, label2};

    // Labels first: begin_dialog() measures them to decide how wide the panel has to be.
    sState.choiceCount     = 0;

    for (uint32_t i = 0; i < 3; i++) {
        sState.choiceLabel[i][0] = '\0';

        if ((labels[i] != NULL) && (labels[i][0] != '\0')) {
            snprintf(sState.choiceLabel[i], ALERT_CHOICE_LABEL_SIZE, "%s", labels[i]);
            sState.choiceCount = i + 1;
        }
    }

    begin_dialog(alertKindChoice, title, message, label0);

    sState.confirmCallback = NULL;
    sState.bankCallback    = NULL;
    sState.choiceCallback  = callback;
}

void show_bank_confirm(const char * title, const char * message, const char * confirmLabel, const char * fieldLabel,
                       uint32_t defaultBank1Indexed, uint32_t maxBank1Indexed, tAlertBankConfirmCallback callback) {
    begin_dialog(alertKindBankConfirm, title, message, confirmLabel);
    copy_to(sState.fieldLabel, sizeof(sState.fieldLabel), fieldLabel, "Bank:");

    sState.maxBank1Indexed      = (maxBank1Indexed >= 1) ? maxBank1Indexed : 1;

    if (sState.maxBank1Indexed > ALERT_MAX_BANKS) {
        sState.maxBank1Indexed = ALERT_MAX_BANKS;
    }
    sState.selectedBank1Indexed = ((defaultBank1Indexed >= 1) && (defaultBank1Indexed <= sState.maxBank1Indexed)) ? defaultBank1Indexed : 1;
    sState.confirmCallback      = NULL;
    sState.bankCallback         = callback;
    build_bank_picker_items();
}

bool alert_dialog_active(void) {
    return sState.active;
}

void handle_alert_dialog_mouse_down(tCoord coord) {
    if (!sState.active) {
        return;
    }
    sState.closePressed  = within_rectangle(coord, close_button_rect());
    sState.pickerPressed = (sState.kind == alertKindBankConfirm) && within_rectangle(coord, draw_button_bounds(picker_button_rect()));

    if (sState.kind == alertKindChoice) {
        sState.choicePressed = choice_button_at(coord);
    } else if (sState.kind == alertKindInfo) {
        sState.confirmPressed = within_rectangle(coord, draw_button_bounds(button_rect(0, button_row_y())));
    } else {
        sState.cancelPressed  = within_rectangle(coord, draw_button_bounds(button_rect(1, button_row_y())));
        sState.confirmPressed = within_rectangle(coord, draw_button_bounds(button_rect(0, button_row_y())));
    }
    synthlib_request_redraw();
}

bool handle_alert_dialog_click(tCoord coord) {
    if (!sState.active) {
        return false;
    }
    sState.closePressed   = false;
    sState.cancelPressed  = false;
    sState.confirmPressed = false;
    sState.pickerPressed  = false;
    sState.choicePressed  = -1;

    if (!within_rectangle(coord, sState.panelRect)) {
        return true; // Modal — swallow clicks outside without closing (matches other G2Alike popups)
    }

    if (within_rectangle(coord, close_button_rect())) {
        finish_dialog(false);
        return true;
    }

    if ((sState.kind == alertKindBankConfirm) && within_rectangle(coord, draw_button_bounds(picker_button_rect()))) {
        uint32_t visibleRows = (sState.maxBank1Indexed < 8) ? sState.maxBank1Indexed : 8;

        open_context_menu(below_rect(picker_button_rect()), sState.bankMenuItems, visibleRows, 0.0);
        return true;
    }

    if (sState.kind == alertKindChoice) {
        int choice = choice_button_at(coord);

        if (choice >= 0) {
            finish_choice_dialog(true, choice);
        }
        return true;
    }

    if (sState.kind == alertKindInfo) {
        if (within_rectangle(coord, draw_button_bounds(button_rect(0, button_row_y())))) {
            finish_dialog(true);
        }
        return true;
    }
    bool wantsConfirm = within_rectangle(coord, draw_button_bounds(button_rect(0, button_row_y())));
    bool wantsCancel  = within_rectangle(coord, draw_button_bounds(button_rect(1, button_row_y())));

    if (wantsCancel) {
        finish_dialog(false);
        return true;
    }

    if (wantsConfirm) {
        finish_dialog(true);
        return true;
    }
    return true;
}

void handle_alert_dialog_key(int key, int action) {
    if (!sState.active) {
        return;
    }

    if ((action != GLFW_PRESS) && (action != GLFW_REPEAT)) {
        return;
    }

    if (key == GLFW_KEY_ESCAPE) {
        finish_dialog(false);
        return;
    }

    if ((key == GLFW_KEY_ENTER) || (key == GLFW_KEY_KP_ENTER)) {
        finish_dialog(true);
        return;
    }
}

void render_alert_dialog(void) {
    if (!sState.active) {
        return;
    }
    // Dim background overlay — solid, not translucent, matching every other modal panel in the
    // app (see fileBrowser.cpp's identical comment).
    set_rgb_colour((tRgb)RGB_GREY_2);
    render_rectangle(mainArea, (tRectangle){
        {0.0, 0.0}, {get_render_width() / gGlobalGuiScale, get_render_height() / gGlobalGuiScale}
    });

    draw_panel_chrome(mainArea, sState.panelRect, kTitleH, sState.title);
    draw_panel_close_button(mainArea, sState.panelRect, sState.closePressed);

    // Message
    set_rgb_colour((tRgb)RGB_BLACK);

    uint32_t pageEnd = page_after(sState.pageStart);

    for (uint32_t i = sState.pageStart; i < pageEnd; i++) {
        render_text(mainArea, (tRectangle){
            {content_x(), message_y() + ((double)(i - sState.pageStart) * kMessageLineH)}, {BLANK_SIZE, STANDARD_TEXT_HEIGHT}
        }, sState.messageLine[i]);
    }

    // Bank picker
    if (sState.kind == alertKindBankConfirm) {
        tRectangle row             = picker_row_rect();
        char       pickerLabel[16] = {0};

        set_rgb_colour((tRgb)RGB_BLACK);
        render_text(mainArea, (tRectangle){
            {row.coord.x, row.coord.y + 2.0}, {BLANK_SIZE, STANDARD_TEXT_HEIGHT}
        }, sState.fieldLabel);

        snprintf(pickerLabel, sizeof(pickerLabel), "Bank %u", sState.selectedBank1Indexed);
        draw_button(mainArea, picker_button_rect(), pickerLabel,
                    sState.pickerPressed ? (tRgb)RGB_GREY_7 : (tRgb)RGB_BACKGROUND_GREY);
    }
    // OK / Confirm / Cancel buttons — Confirm (or OK) rightmost (primary action), Cancel to its left.
    double buttonY = button_row_y();

    if (sState.kind == alertKindInfo) {
        tRgb okColour = sState.confirmPressed ? (tRgb)RGB_GREY_7 : (tRgb)RGB_GREEN_ON;

        draw_button(mainArea, button_rect(0, buttonY), fixed_button_label(0), okColour);
    } else if (sState.kind == alertKindChoice) {
        // Rightmost is the affirmative (green), the rest neutral — same visual grammar as the
        // confirm dialog's Confirm/Cancel pair, extended along the row.
        for (uint32_t i = 0; i < sState.choiceCount; i++) {
            tRgb colour = (sState.choicePressed == (int)i)
                          ? (tRgb)RGB_GREY_7
                          : ((i == 0) ? (tRgb)RGB_GREEN_ON : (tRgb)RGB_BACKGROUND_GREY);

            draw_button(mainArea, choice_button_rect(i, buttonY), sState.choiceLabel[i], colour);
        }
    } else {
        tRgb confirmColour = sState.confirmPressed ? (tRgb)RGB_GREY_7 : (tRgb)RGB_GREEN_ON;
        tRgb cancelColour  = sState.cancelPressed ? (tRgb)RGB_GREY_7 : (tRgb)RGB_BACKGROUND_GREY;

        draw_button(mainArea, button_rect(0, buttonY), sState.confirmLabel, confirmColour);
        draw_button(mainArea, button_rect(1, buttonY), "Cancel", cancelColour);
    }

    // notes §2
    if (gContextMenu.active) {
        render_context_menu();
    }
}
