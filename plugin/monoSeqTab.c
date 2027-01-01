/*
 * SynthLib - a mono step sequencer's SEQ tab: the steps, the variations, START, the randomizer's buttons and DRAG MIDI.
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
// Notes: Docs/code-notes/monoSeqTab.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "synthlibDefs.h"
#include "synthlibPanelUi.h"
#include "synthlibPlugin.h"
#include "synthlibScaleKeys.h"
#include "synthlibHold.h"
#include "tooltip.h"
#include "utilsGraphics.h"
#include "prefs.h"
#include "midiFileWrite.h"
#include "inputState.h"
#include "monoSeqTab.h"

#define GRID_X       (30.0)
#define LABEL_W      (66.0)
#define HEAD_Y       (344.0)   // notes §1: below the tab's two rows of controls
#define BUTTON_H     (22.0)
#define NUMBER_Y     (376.0)
#define ROWS_Y       (394.0)
#define ROW_H        (24.0)
#define GAP          (3.0)
#define BLOCK_GAP    (6.0)     // notes §4: between the variations side by side
#define BAND_GAP     (18.0)    // notes §4: VIEW 8's second row of four, its numbers in this gap
#define ROW_H_8      (11.0)

enum {
    eRowNote,
    eRowOctave,
    eRowGate,
    eRowAccent,
    eRowSlide,
    eRows
};

enum {
    eGen,
    eModify,
    eUndo
};

static const char *const kRowNames[eRows] = {"NOTE", "OCTAVE", "GATE", "ACCENT", "SLIDE"};
static const char *const kNoteNames[12]   = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const kRandomNames[3]  = {"GEN", "MOD", "UNDO"};
static const char *const kRotateNames[3]  = {"ROT <", "ROT >", "SELECT"};
static const int         kViews[4]        = {1, 2, 4, 8};

static const tMseqTab *  gTab;
static tMseqVar          gClip;                 // notes §5: one variation, cut or copied
static bool              gClipFull;
static void *            gMenuUser;             // the variation menu's, till an entry is chosen
static int               gMenuVar;
static char              gMenuText[4][24];
static const char *      gMenuNames[4]    = {gMenuText[0], gMenuText[1], gMenuText[2], gMenuText[3]};
static const char *      gScaleNames[MRAND_SCALES];
static int               gEditVariation;                       // the editor's, shared by every instance in the process
static int               gView;                                // notes §4: 1, 2, 4 or 8 side by side; 0 not yet read from the prefs
static bool              gCc102;                               // notes §3: the clip marks slides with controller 102
static int               gSelLo = -1, gSelHi = -1, gSelAnchor; // notes §4: the steps selected, v * 16 + step
static double            gKeysX = -1.0, gKeysY;                // the scale keyboard's place, found while drawing
static int               gKeyHeld         = -1;
static tSlHold           gHold;                                // notes §6: the button pressed

void mseqt_init(const tMseqTab * t) {
    gTab = t;

    for (int i = 0; i < MRAND_SCALES; i++) {
        gScaleNames[i] = mrand_scale_name(i);
    }
}

static void read_prefs(void) {
    if (gView == 0) {
        long v = prefs_get_int("seqView", 1);

        gView  = ((v == 2) || (v == 4) || (v == 8)) ? (int)v : 1;
        gCc102 = prefs_get_int("clipCc102", 0) != 0;
    }
}

static bool on_page(void) {
    return (gTab != NULL) && (synthlib_panel_ui_page() == gTab->page);
}

// ---- Where things are - notes §1, §4 ----------------------------------------------------------------------------

static int first_variation(void) {
    return gEditVariation / gView * gView;
}

static int per_row(void) {
    return (gView > 4) ? 4 : gView;
}

static int bands(void) {
    return gView / per_row();
}

static double row_h(void) {
    return (bands() > 1) ? ROW_H_8 : ROW_H;
}

static double cell_w(void) {
    return (gTab->width - 2.0 * GRID_X - LABEL_W - (per_row() - 1) * BLOCK_GAP) / (MSEQ_STEPS * per_row());
}

static double band_y(int band) {
    return ROWS_Y + band * (eRows * row_h() + BAND_GAP);
}

static tRectangle cell(int row, int col) {   // col: the steps of every variation shown, left to right
    int band = col / (MSEQ_STEPS * per_row()), c = col % (MSEQ_STEPS * per_row());

    return (tRectangle){{
                            GRID_X + LABEL_W + c * cell_w() + (c / MSEQ_STEPS) * BLOCK_GAP, band_y(band) + row * row_h()
                        }, {
                            cell_w() - GAP, row_h() - GAP
                        }
    };
}

static tRectangle number_rect(int col) {
    tRectangle c = cell(0, col);

    return (tRectangle){{
                            c.coord.x, c.coord.y - (ROWS_Y - NUMBER_Y)
                        }, {
                            c.size.w, 15.0
                        }
    };
}

static tRectangle start_rect(void) {
    return (tRectangle){{
                            GRID_X, HEAD_Y
                        }, {
                            60.0, BUTTON_H
                        }
    };
}

static tRectangle variation_rect(bool play, int v) {
    return (tRectangle){{
                            (play ? 380.0 : 132.0) + v * 26.0, HEAD_Y
                        }, {
                            22.0, BUTTON_H
                        }
    };
}

static tRectangle random_rect(int k) {
    return (tRectangle){{
                            gTab->width - GRID_X - (3 - k) * 58.0 + 4.0, HEAD_Y
                        }, {
                            54.0, BUTTON_H
                        }
    };
}

static tRectangle cc_rect(void) {   // notes §3: over GEN, MOD and UNDO, CC 102 first
    return (tRectangle){{
                            gTab->width - GRID_X - 170.0, HEAD_Y - BUTTON_H - 10.0
                        }, {
                            58.0, BUTTON_H
                        }
    };
}

static tRectangle drag_rect(void) {   // notes §3: beside CC 102
    tRectangle c = cc_rect();

    return (tRectangle){{
                            c.coord.x + c.size.w + 4.0, c.coord.y
                        }, {
                            170.0 - c.size.w - 4.0, BUTTON_H
                        }
    };
}

static tRectangle rotate_rect(int k) {   // notes §4: in the row over START
    return (tRectangle){{
                            GRID_X + k * 62.0, HEAD_Y - BUTTON_H - 10.0
                        }, {
                            56.0, BUTTON_H
                        }
    };
}

static tRectangle view_rect(int k) {
    tRectangle d = cc_rect();

    return (tRectangle){{
                            d.coord.x - 16.0 - (4 - k) * 26.0, d.coord.y
                        }, {
                            22.0, BUTTON_H
                        }
    };
}

static bool inside(tRectangle r, tCoord at) {
    return (at.x >= r.coord.x) && (at.x < r.coord.x + r.size.w) && (at.y >= r.coord.y) && (at.y < r.coord.y + r.size.h);
}

static bool selected(int at) {
    return (gSelLo >= 0) && (at >= gSelLo) && (at <= gSelHi);
}

static void select_to(int at) {   // notes §4: a shift-click: the first starts it, the next stretches it
    if (gSelLo < 0) {
        gSelAnchor = at;
    }
    gSelLo = (at < gSelAnchor) ? at : gSelAnchor;
    gSelHi = (at < gSelAnchor) ? gSelAnchor : at;
}

// ---- Drawing - notes §1, §2 -------------------------------------------------------------------------------------

static void text_centred(tRectangle r, const char * s, double h) {
    double w = get_text_width(s, h, eNoCache);

    render_text(mainArea, (tRectangle){{r.coord.x + (r.size.w - w) / 2.0, r.coord.y + (r.size.h - h) / 2.0}, {0.0, h}}, s);
}

static void button(tRectangle r, const char * label, bool lit, tRgb on) {
    set_rgb_colour(lit ? on : (tRgb){0.17, 0.17, 0.18});
    render_rectangle(mainArea, r);
    set_rgb_colour(lit ? (tRgb){0.08, 0.08, 0.08}
                                                  : (tRgb){0.7, 0.7, 0.7});
    text_centred(r, label, 11.0);
}

static void head_label(double x, double y, const char * s) {
    set_rgb_colour((tRgb)RGB_GREY_7);
    render_text(mainArea, (tRectangle){{x, y + 5.0}, {0.0, 12.0}}, s);
}

void mseqt_heading(void * user, const tSynthLibSection * s, double x, double y) {
    (void)user;

    if ((gTab != NULL) && (s->controls == gTab->keys)) {
        gKeysX = x;
        gKeysY = y;
    }
}

static tRgb fade(tRgb c, double f) {
    return (tRgb){
        c.red * f, c.green * f, c.blue * f
    };
}

static void draw_cell(const tMseqVar * v, int st, int row, tRectangle c, double small, bool narrow) {
    const tRgb        orange = {0.92, 0.55, 0.25}, tie = {0.70, 0.45, 0.25}, red = {0.85, 0.22, 0.16}, blue = {0.40, 0.70, 0.90};
    const tMseqStep * step   = &v->step[st];
    double            f      = (st >= v->last) ? 0.35 : 1.0;
    tRgb              back   = (st / 4 % 2 == 0) ? (tRgb){
        0.15, 0.15, 0.16
    }
                                                 : (tRgb){
        0.12, 0.12, 0.13
    };
    bool              on     = (row == eRowGate) ? (step->gate != eMseqRest) : (row == eRowAccent) ? step->accent : (row == eRowSlide) ? step->slide : false;
    tRgb              colour = (row == eRowAccent) ? red : (row == eRowSlide) ? blue : ((step->gate == eMseqTie) ? tie : orange);
    char              s[8];

    set_rgb_colour(on ? fade(colour, f) : back);
    render_rectangle(mainArea, c);
    set_rgb_colour(fade((tRgb){0.85, 0.85, 0.85}, f));

    if ((row == eRowNote) && narrow) {   // a letter, a sharp marked by a bar
        snprintf(s, sizeof(s), "%c", kNoteNames[step->note % 12][0]);
        text_centred(c, s, small);

        if (kNoteNames[step->note % 12][1] == '#') {
            render_rectangle(mainArea, (tRectangle){{c.coord.x + 1.0, c.coord.y + 1.0}, {c.size.w - 2.0, 2.0}});
        }
    } else if (row == eRowNote) {
        text_centred(c, kNoteNames[step->note % 12], small);
    } else if (row == eRowOctave) {
        snprintf(s, sizeof(s), "%d", step->note / 12 - 2);   // notes §2: C3 is note 60
        text_centred(c, s, small);
    } else if ((row == eRowGate) && (step->gate == eMseqTie)) {
        set_rgb_colour((tRgb){0.1, 0.1, 0.1});
        text_centred(c, narrow ? "T" : "TIE", small);
    }
}

static void tips(const tMseqPattern * p) {   // tooltip.c notes §1
    static const char *const kRandom[3]   = {
        "GEN\nWrites a new pattern into the variation shown, or the selected steps, as the RANDOMIZE controls say.",
        "MOD\nChanges the pattern you have a little.",
        "UNDO\nTakes back GEN and MOD, the last first."
    };
    static const char *const kRotate[3]   = {
        "Rotate Back\nMoves the selected steps, or the whole variation, one step earlier. The first goes to the end.",
        "Rotate On\nMoves the selected steps, or the whole variation, one step later. The last goes to the start.",
        "SELECT\nSelects every step shown, or clears the selection. Shift-click steps to select a run of them."
    };
    static const char *const kRow[eRows]  = {
        "Note\nThe step's note. Click its left half to go down, its right half to go up.",
        "Octave\nThe octave the step's note is in. Click its left half to go down, its right half to go up.",
        "Gate\nWhether the step plays: a rest, a note, or a tie that holds the note before it. Each click goes to the next.",
        "Accent\nMakes the step stand out, by as much as Accent says.",
        "Slide\nGlides from this step into the next without starting it afresh."
    };
    static const char *const kLast        = "Step Number\nMakes this the variation's last step. Shift-click to select steps.";
    int                      cols         = MSEQ_STEPS * gView;

    tooltip_at(start_rect(), "START\nRuns the pattern on its own, at the host's tempo. With Sync on, the host starts and stops it.");
    tooltip_at(cc_rect(), "CC 102\nMarks the slides in a dragged clip with controller 102 too, for an instrument that glides only while that is on.");
    tooltip_at(drag_rect(), "DRAG MIDI\nDrag this onto a track of the host for the pattern as a MIDI clip.");

    for (int k = 0; k < 4; k++) {
        tooltip_at(view_rect(k), "VIEW\nHow many variations are shown at once.");
    }

    for (int k = 0; k < 3; k++) {
        tooltip_at(random_rect(k), kRandom[k]);
        tooltip_at(rotate_rect(k), kRotate[k]);
    }

    for (int k = 0; k < MSEQ_VARIATIONS; k++) {
        tooltip_at(variation_rect(false, k), "EDIT\nShows this variation in the grid. Right-click to cut, copy, paste or clear it.");
        tooltip_at(variation_rect(true, k), ((p->chain >> k) & 1) ? "PLAY\nThis variation is played in turn with the others that are lit. Click to leave it out."
                                                                  : "PLAY\nAdds this variation to those played in turn.");
    }

    for (int col = 0; col < cols; col++) {
        tooltip_at(number_rect(col), kLast);

        for (int row = 0; row < eRows; row++) {
            tooltip_at(cell(row, col), kRow[row]);
        }
    }

    tCoord at = synthlib_panel_ui_pointed();

    if ((gKeysX >= 0.0) && (slsk_hit((tCoord){gKeysX, gKeysY}, at) >= 0)) {
        tooltip_at((tRectangle){{at.x - 1.0, gKeysY}, {2.0, at.y - gKeysY + 2.0}}, "Scale\nThe notes a random pattern may use. Click a key to put its note in or take it out.");
    }
}

void mseqt_draw(void * user) {   // notes §1
    const tRgb   orange = {0.92, 0.55, 0.25}, lit = {0.95, 0.85, 0.45}, blue = {0.40, 0.70, 0.90};
    tMseqPlug *  sp;
    tMseqPattern p;
    bool         running;
    int          nowStep, nowVar;
    char         s[8];

    if (!on_page()) {
        gKeysX = -1.0;
        return;
    }

    if (gKeysX >= 0.0) {
        slsk_draw((tCoord){gKeysX, gKeysY}, &synthlib_panel_ui_values()[gTab->randFirst + eMrandScale0]);
    }
    read_prefs();
    sp = gTab->seq(user);
    p  = *mseqp_lock(sp);
    mseqp_unlock(sp, false);
    mseqp_now(sp, &running, &nowStep, &nowVar);

    int          first = first_variation(), cols = MSEQ_STEPS * gView;
    bool         narrow = cell_w() - GAP < 16.0;
    double       small  = (gView > 4) ? 8.0 : (gView > 1) ? 9.0 : 11.0;

    button(start_rect(), running ? "STOP" : "START", running, (tRgb){0.4, 0.8, 0.4});
    head_label(100.0, HEAD_Y, "EDIT");
    head_label(346.0, HEAD_Y, "PLAY");

    for (int k = 0; k < MSEQ_VARIATIONS; k++) {
        snprintf(s, sizeof(s), "%c", 'A' + k);
        button(variation_rect(false, k), s, k == gEditVariation, lit);
        button(variation_rect(true, k), s, (p.chain >> k) & 1, orange);

        if (running && (nowVar == k)) {   // the variation playing, underlined
            tRectangle r = variation_rect(true, k);

            set_rgb_colour((tRgb){1.0, 1.0, 1.0});
            render_rectangle(mainArea, (tRectangle){{r.coord.x, r.coord.y + r.size.h + 2.0}, {r.size.w, 3.0}});
        }
    }

    for (int k = 0; k < 4; k++) {
        if (k < 3) {
            button(random_rect(k), kRandomNames[k], false, lit);
        }
        snprintf(s, sizeof(s), "%d", kViews[k]);
        button(view_rect(k), s, gView == kViews[k], lit);
    }

    button(drag_rect(), "DRAG MIDI", false, lit);
    button(cc_rect(), "CC 102", gCc102, blue);
    button(rotate_rect(0), kRotateNames[0], false, lit);
    button(rotate_rect(1), kRotateNames[1], false, lit);
    button(rotate_rect(2), kRotateNames[2], gSelLo >= 0, blue);
    set_rgb_colour((tRgb){0.45, 0.45, 0.45});
    render_text(mainArea, (tRectangle){{rotate_rect(2).coord.x + 62.0, rotate_rect(2).coord.y + 6.0}, {0.0, 10.0}}, "shift-click steps");
    head_label(view_rect(0).coord.x - 40.0, view_rect(0).coord.y, "VIEW");

    for (int col = 0; col < cols; col++) {   // a step's number, the last lit; side by side, each variation's letter first
        const tMseqVar * v      = &p.var[first + col / MSEQ_STEPS];
        int              st     = col % MSEQ_STEPS;
        bool             letter = (gView > 1) && (st == 0);

        if (selected((first + col / MSEQ_STEPS) * MSEQ_STEPS + st)) {
            tRectangle n = number_rect(col);

            set_rgb_colour((tRgb){0.25, 0.4, 0.7});
            render_rectangle(mainArea, (tRectangle){{n.coord.x - GAP / 2.0, n.coord.y}, {cell_w(), n.size.h}});
        }

        if ((gView > 1) && !letter && (st % 4 != 0) && (st != v->last - 1)) {
            continue;
        }
        set_rgb_colour((st == v->last - 1) ? lit : letter ? ((first + col / MSEQ_STEPS == gEditVariation) ? lit : (tRgb){0.8, 0.8, 0.8})
                                                         : (st % 4 == 0) ? (tRgb){0.8, 0.8, 0.8}
                                                                         : (tRgb){0.45, 0.45, 0.45});

        if (letter) {
            snprintf(s, sizeof(s), "%c", 'A' + first + col / MSEQ_STEPS);
        } else {
            snprintf(s, sizeof(s), "%d", st + 1);
        }
        text_centred(number_rect(col), s, letter ? 11.0 : small);
    }

    for (int row = 0; row < eRows; row++) {
        for (int band = 0; band < bands(); band++) {
            set_rgb_colour((tRgb){0.8, 0.8, 0.8});
            render_text(mainArea, (tRectangle){{GRID_X, band_y(band) + row * row_h() + (row_h() - 14.0) / 2.0}, {0.0, (bands() > 1) ? 9.0 : 11.0}}, kRowNames[row]);
        }

        for (int col = 0; col < cols; col++) {
            int        var = first + col / MSEQ_STEPS, st = col % MSEQ_STEPS;
            tRectangle c = cell(row, col);

            draw_cell(&p.var[var], st, row, c, small, narrow);

            if (running && (row == eRows - 1) && (nowStep == st) && (nowVar == var)) {   // the step playing
                set_rgb_colour((tRgb){1.0, 1.0, 1.0});
                render_rectangle(mainArea, (tRectangle){{c.coord.x, c.coord.y + c.size.h + 1.0}, {c.size.w, 3.0}});
            }
        }
    }
    tips(&p);
}

// ---- Editing - notes §4, §5 -------------------------------------------------------------------------------------

static int clamp_note(int n) {
    return (n < 0) ? 0 : ((n > 127) ? 127 : n);
}

static void rotate_run(tMseqPattern * p, int lo, int hi, int by) {   // steps lo..hi (v * 16 + step), one run
    int       n = hi - lo + 1;
    tMseqStep was[MSEQ_VARIATIONS * MSEQ_STEPS];

    for (int k = 0; k < n; k++) {
        was[k] = p->var[(lo + k) / MSEQ_STEPS].step[(lo + k) % MSEQ_STEPS];
    }

    for (int k = 0; k < n; k++) {
        int to = lo + (k + by + n) % n;

        p->var[to / MSEQ_STEPS].step[to % MSEQ_STEPS] = was[k];
    }
}

static void menu_chosen(void * user, int index) {   // notes §5: Cut, Copy, Paste, Clear
    tMseqPlug * sp = gTab->seq(gMenuUser);
    tMseqVar *  v  = &mseqp_lock(sp)->var[gMenuVar];

    (void)user;

    if (index <= 1) {
        gClip     = *v;
        gClipFull = true;
    } else if ((index == 2) && gClipFull) {
        *v = gClip;
    }

    if ((index == 0) || (index == 3)) {
        mseq_var_clear(v);
    }
    mseqp_unlock(sp, index != 1);
}

bool mseqt_context(void * user, tCoord at) {   // notes §5
    if (!on_page()) {
        return false;
    }

    for (int v = 0; v < MSEQ_VARIATIONS; v++) {
        for (int play = 0; play < 2; play++) {
            tRectangle r = variation_rect(play != 0, v);

            if (!inside(r, at)) {
                continue;
            }
            gMenuUser = user;
            gMenuVar  = v;
            snprintf(gMenuText[0], sizeof(gMenuText[0]), "Cut %c", 'A' + v);
            snprintf(gMenuText[1], sizeof(gMenuText[1]), "Copy %c", 'A' + v);
            snprintf(gMenuText[2], sizeof(gMenuText[2]), gClipFull ? "Paste to %c" : "(nothing copied)", 'A' + v);
            snprintf(gMenuText[3], sizeof(gMenuText[3]), "Clear %c", 'A' + v);
            synthlib_panel_ui_open_menu(r, gMenuNames, 4, 1, 110.0, menu_chosen, at);
            return true;
        }
    }

    return false;
}

static void randomize(void * user, int kind) {   // notes §6: on the editor's thread, into the editor's copy
    tMseqPlug *    sp      = gTab->seq(user);
    tMrand *       r       = gTab->rand(user);
    tMrandSettings set;
    tMseqPattern * p;
    bool           changed = true;

    mrand_settings(&set, synthlib_panel_ui_values(), gTab->randFirst);
    p = mseqp_lock(sp);

    if (kind == eUndo) {
        changed = mrand_undo(r, p);
    } else if (kind == eGen) {
        mrand_generate(r, p, &set, gEditVariation, gSelLo, gSelHi);
    } else {
        mrand_modify(r, p, &set, gEditVariation, gSelLo, gSelHi);
    }
    mseqp_unlock(sp, changed);
}

bool mseqt_release(void * user, const void * held, tCoord at) {   // notes §6
    tCoord replay;

    if (held == &gKeyHeld) {   // a scale key turns its note on or off on the release over it
        if ((gKeysX >= 0.0) && (slsk_hit((tCoord){gKeysX, gKeysY}, at) == gKeyHeld)) {
            uint32_t id = gTab->randFirst + eMrandScale0 + (uint32_t)gKeyHeld;

            synthlib_panel_ui_edit(user, id, (synthlib_panel_ui_values()[id] >= 0.5) ? 0.0 : 1.0);
        }
        return true;
    }

    if (held != &gHold) {
        return false;
    }

    if (slhold_release(&gHold, held, at, &replay)) {
        gHold.acting = true;
        (void)mseqt_press(user, replay);
        gHold.acting = false;
    }
    return true;
}

static bool press_step(void * user, tMseqPlug * sp, tCoord at) {   // a click edits the variation it is in
    for (int col = 0, first = first_variation(); col < MSEQ_STEPS * gView; col++) {
        int st = col % MSEQ_STEPS, var = first + col / MSEQ_STEPS;

        if (inside(number_rect(col), at)) {
            if (shift_modifier_held()) {
                select_to(var * MSEQ_STEPS + st);
            } else {
                gEditVariation                = var;
                mseqp_lock(sp)->var[var].last = (uint8_t)(st + 1);
                mseqp_unlock(sp, true);
            }
            return true;
        }

        for (int row = 0; row < eRows; row++) {
            tRectangle  c = cell(row, col);
            tMseqStep * step;
            int         dir;

            if (!inside(c, at)) {
                continue;
            }

            if (shift_modifier_held()) {
                select_to(var * MSEQ_STEPS + st);
                return true;
            }
            gEditVariation = var;
            step           = &mseqp_lock(sp)->var[var].step[st];
            dir            = (at.x < c.coord.x + c.size.w / 2.0) ? -1 : 1;   // the left half down, the right up

            switch (row) {
                case eRowNote:   step->note   = (uint8_t)clamp_note(step->note + dir);
                    break;
                case eRowOctave: step->note   = (uint8_t)clamp_note(step->note + 12 * dir);
                    break;
                case eRowGate:   step->gate   = (uint8_t)((step->gate + 1) % 3);   // rest, note, tie
                    break;
                case eRowAccent: step->accent = !step->accent;
                    break;
                default:         step->slide  = !step->slide;
                    break;
            }
            mseqp_unlock(sp, true);
            (void)user;
            return true;
        }
    }

    return false;
}

bool mseqt_press(void * user, tCoord at) {   // notes §1
    tMseqPlug * sp;

    if (!on_page()) {
        return false;
    }
    read_prefs();
    sp = gTab->seq(user);

    if ((gKeysX >= 0.0) && (gHold.acting == false)) {
        int k = slsk_hit((tCoord){gKeysX, gKeysY}, at);

        if (k >= 0) {
            gKeyHeld = k;
            synthlib_button_press(&gKeyHeld);
            return true;
        }
    }

    if (inside(drag_rect(), at)) {   // notes §3: the drag itself is the view's
        return true;
    }

    if (inside(cc_rect(), at)) {
        if (slhold_act(&gHold, cc_rect(), at)) {
            gCc102 = !gCc102;
            prefs_set_int("clipCc102", gCc102 ? 1 : 0);
        }
        return true;
    }

    for (int k = 0; k < 4; k++) {
        if (inside(view_rect(k), at)) {
            if (slhold_act(&gHold, view_rect(k), at)) {
                gView = kViews[k];
                prefs_set_int("seqView", gView);
            }
            return true;
        }
    }

    if (inside(start_rect(), at)) {
        if (slhold_act(&gHold, start_rect(), at)) {
            bool running;
            int  step, var;

            mseqp_now(sp, &running, &step, &var);
            mseqp_play(sp, !running);
        }
        return true;
    }

    for (int k = 0; k < 3; k++) {
        if (inside(random_rect(k), at)) {
            if (slhold_act(&gHold, random_rect(k), at)) {
                randomize(user, k);
            }
            return true;
        }
    }

    for (int k = 0; k < 2; k++) {
        if (inside(rotate_rect(k), at)) {
            if (slhold_act(&gHold, rotate_rect(k), at)) {
                tMseqPattern * p  = mseqp_lock(sp);
                int            lo = (gSelLo >= 0) ? gSelLo : gEditVariation * MSEQ_STEPS;
                int            hi = (gSelLo >= 0) ? gSelHi : lo + p->var[gEditVariation].last - 1;

                rotate_run(p, lo, hi, (k == 0) ? -1 : 1);
                mseqp_unlock(sp, true);
            }
            return true;
        }
    }

    if (inside(rotate_rect(2), at)) {   // SELECT: none, or every step shown
        if (slhold_act(&gHold, rotate_rect(2), at)) {
            gSelLo     = (gSelLo >= 0) ? -1 : first_variation() * MSEQ_STEPS;
            gSelHi     = (first_variation() + gView) * MSEQ_STEPS - 1;
            gSelAnchor = gSelLo;
        }
        return true;
    }

    for (int k = 0; k < MSEQ_VARIATIONS; k++) {
        if (inside(variation_rect(false, k), at)) {
            if (slhold_act(&gHold, variation_rect(false, k), at)) {
                gEditVariation = k;
            }
            return true;
        }

        if (inside(variation_rect(true, k), at)) {   // never the last one off
            if (slhold_act(&gHold, variation_rect(true, k), at)) {
                tMseqPattern * p = mseqp_lock(sp);
                uint8_t        c = (uint8_t)(p->chain ^ (1u << k));

                p->chain = (c == 0) ? p->chain : c;
                mseqp_unlock(sp, true);
                mseqp_chain_edited(sp);
            }
            return true;
        }
    }

    return press_step(user, sp, at);
}

bool mseqt_drag(void * user, tCoord at, const char * name, char * path, size_t len) {   // notes §3
    char       title[96];
    tMseqKnobs k;

    if (!on_page() || !inside(drag_rect(), at)) {
        return false;
    }
    gTab->knobs(user, &k);
    snprintf(title, sizeof(title), "%s %s", gTab->product, name);
    return mfw_temp_path(gTab->product, title, path, len) && mseqp_write_clip(gTab->seq(user), &k, path, title, gCc102);
}

// ---- The Custom controls - notes §7 -----------------------------------------------------------------------------

static const struct {
    const char * text;
    int          by;
} kTransposeButtons[4] = {{"-1", -1}, {"+1", 1}, {"-OCT", -12}, {"+OCT", 12}};

static tRectangle transpose_rect(int b, double x, double w, tRectangle dial) {   // two rows of two in the dial's place
    double bw = (w - 12.0) / 2.0, bh = (dial.size.h - 4.0) / 2.0;

    return (tRectangle){{
                            x + (b % 2) * bw, dial.coord.y + (b / 2) * (bh + 4.0)
                        }, {
                            bw - 2.0, bh
                        }
    };
}

static tRectangle scale_rect(double x, double w, tRectangle dial) {
    return (tRectangle){{
                            x, dial.coord.y + dial.size.h / 2.0 - 8.0
                        }, {
                            w - 8.0, 16.0
                        }
    };
}

static bool is_scale(const tSynthLibControl * c) {
    return c->paramId == gTab->randFirst + eMrandScale0;
}

bool mseqt_draw_control(void * user, const tSynthLibControl * c, double x, double w, tRectangle dial, tRgb colour) {
    (void)user;

    if (gTab == NULL) {
        return false;
    }

    if (c->paramId == gTab->transposeId) {
        for (int b = 0; b < 4; b++) {
            synthlib_panel_ui_fitted_button(transpose_rect(b, x, w, dial), kTransposeButtons[b].text, colour, (tRgb){0.0, 0.0, 0.0});
            tooltip_at(transpose_rect(b, x, w, dial), (b < 2) ? "Transpose\nMoves the whole pattern a semitone down or up." : "Transpose\nMoves the whole pattern an octave down or up.");
        }

        return true;
    }

    if (is_scale(c)) {
        synthlib_panel_ui_fitted_button(scale_rect(x, w, dial), "SCALE", colour, (tRgb){0.0, 0.0, 0.0});
        return true;
    }
    return false;
}

static void scale_chosen(void * user, int index) {   // notes §7: the scale's notes from the root
    const double * v    = synthlib_panel_ui_values();
    uint16_t       mask = mrand_scale_mask(index, (int)lround(v[gTab->randFirst + eMrandRoot] * 127.0));

    for (uint32_t n = 0; n < 12; n++) {
        double want = ((mask >> n) & 1u) ? 1.0 : 0.0;

        if (fabs(v[gTab->randFirst + eMrandScale0 + n] - want) > 0.25) {
            synthlib_panel_ui_edit(user, gTab->randFirst + eMrandScale0 + n, want);
        }
    }
}

bool mseqt_press_control(void * user, const tSynthLibControl * c, double x, double w, tRectangle dial, tCoord at) {
    (void)user;

    if ((gTab == NULL) || !is_scale(c) || !inside(scale_rect(x, w, dial), at)) {
        return false;
    }
    synthlib_panel_ui_open_menu(scale_rect(x, w, dial), gScaleNames, MRAND_SCALES, 1, 110.0, scale_chosen, at);
    return true;
}

bool mseqt_release_control(void * user, const tSynthLibControl * c, double x, double w, tRectangle dial, tCoord at) {
    if ((gTab == NULL) || (c->paramId != gTab->transposeId)) {
        return false;
    }

    for (int b = 0; b < 4; b++) {
        if (inside(transpose_rect(b, x, w, dial), at)) {
            int now = (int)lround(synthlib_plugin_param_value(user, gTab->transposeId) * 48.0) - 24 + kTransposeButtons[b].by;

            now = (now < -24) ? -24 : ((now > 24) ? 24 : now);
            synthlib_panel_ui_edit(user, gTab->transposeId, (now + 24) / 48.0);
            return true;
        }
    }

    return false;
}
