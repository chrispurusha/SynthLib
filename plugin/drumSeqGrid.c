/*
 * SynthLib - a drum machine's step sequencer on a SEQ tab: the grid, the variations, the entry modes, the randomizer.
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
// Notes: Docs/code-notes/drumSeqGrid.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "synthlibDefs.h"
#include "synthlibPanelUi.h"
#include "tooltip.h"
#include "utilsGraphics.h"

#include "prefs.h"
#include "midiFileWrite.h"
#include "inputState.h"
#include "synthlibHold.h"
#include "drumSeqGrid.h"

#define GRID_X       (30.0)
#define LABEL_W      (96.0)
#define HEAD_Y       (232.0)
#define BUTTON_H     (24.0)
#define RANDOM_Y     (266.0)  // notes §2: GEN, MOD and UNDO under START
#define NUMBER_Y     (302.0)
#define ROWS_Y       (320.0)
#define GAP          (3.0)
#define TRACK_W      (176.0)  // notes §3: M, S, the track's scale and shuffle, right of the steps
#define BAND_GAP     (20.0)   // notes §8: VIEW 8's second row of four, its numbers in this gap
#define BLOCK_GAP    (6.0)    // notes §5: between the variations side by side

enum {
    eEnterNormal,
    eEnterSoft,
    eEnterAccent,
    eEnterFlam,
    eEnterTwo,
    eEnterThree,
    eEnterFour,
    eEnterLast,
    eEnters
};

static const char *const kEnterNames[eEnters] = {"NORMAL", "SOFT", "ACCENT", "FLAM", "1/2", "1/3", "1/4", "LAST"};
static int               gEditVariation       = 0;
static int               gEnter               = eEnterNormal;
static double            gWidth = 1220.0, gHeight = 720.0;     // the canvas's, the last drawn
static int               gTracks              = 11;
static tSlHold           gHold;                                // notes §7: the button pressed
static int               gView;                                // notes §5: variations side by side, 1, 2, 4 or 8; 0 not yet read
static const int         kViews[4]            = {1, 2, 4, 8};
static int               gSelLo = -1, gSelHi = -1, gSelAnchor; // notes §8: the steps selected, v * 16 + step, -1 none

static void take(const tDsGrid * grid) {
    gWidth  = grid->width;
    gHeight = grid->height;
    gTracks = (grid->tracks > DSEQ_TRACKS) ? DSEQ_TRACKS : grid->tracks;
}

static int per_row(void) {   // notes §8: VIEW 8 is two rows of four
    return (gView > 4) ? 4 : gView;
}

static int bands(void) {
    return gView / per_row();
}

static double row_h(void) {   // the accent row and the tracks fill what is left below
    double h = (gHeight - ROWS_Y - 16.0 - (bands() - 1) * BAND_GAP) / ((gTracks + 1) * bands());

    return (h > 31.0) ? 31.0 : h;
}

static void read_prefs(void) {   // the product's prefs, as its dial mode
    if (gView == 0) {
        long v = prefs_get_int("seqView", 1);

        gView = ((v == 2) || (v == 4) || (v == 8)) ? (int)v : 1;
    }
}

static int first_variation(void) {   // the block of gView the edited one is in
    return gEditVariation / gView * gView;
}

static double cell_w(void) {
    return (gWidth - 2.0 * GRID_X - LABEL_W - TRACK_W - (per_row() - 1) * BLOCK_GAP) / (DSEQ_STEPS * per_row());
}

static double band_y(int band) {   // notes §8: the top of a row of variations
    return ROWS_Y + band * ((gTracks + 1) * row_h() + BAND_GAP);
}

static tRectangle cell(int row, int col) {   // row 0 TOTAL ACCENT, then the tracks; col: the steps of every variation shown
    int band = col / (DSEQ_STEPS * per_row()), c = col % (DSEQ_STEPS * per_row());

    return (tRectangle){{
                            GRID_X + LABEL_W + c * cell_w() + (c / DSEQ_STEPS) * BLOCK_GAP, band_y(band) + row * row_h()
                        }, {
                            cell_w() - GAP, row_h() - GAP
                        }
    };
}

static double number_y(int col) {   // a column's step number, over its band
    return cell(0, col).coord.y - (ROWS_Y - NUMBER_Y);
}

static bool selected(int at) {   // notes §8: at, v * 16 + step
    return (gSelLo >= 0) && (at >= gSelLo) && (at <= gSelHi);
}

static void select_to(int at) {   // notes §8: a shift-click: the first starts it, the next stretches it
    if (gSelLo < 0) {
        gSelAnchor = at;
    }
    gSelLo = (at < gSelAnchor) ? at : gSelAnchor;
    gSelHi = (at < gSelAnchor) ? gSelAnchor : at;
}

enum {
    eTrackMute,
    eTrackSolo,
    eTrackScale,
    eTrackShuffle,
    eTrackItems
};

static const double      kItemX[eTrackItems]        = {10.0, 39.0, 68.0, 122.0}; // from the steps' right end
static const double      kItemW[eTrackItems]        = {26.0, 26.0, 51.0, 54.0};
static const char *const kItemNames[eTrackItems]    = {"M", "S", "SCALE", "SHUFFLE"};
static const char *const kScaleNames[1 + eDsScales] = {"PTN", "1/16", "1/32", "1/8T", "1/16T"};

static tRectangle track_rect(int row, int item) {   // notes §3
    tRectangle c = cell(row, DSEQ_STEPS * per_row() - 1);

    return (tRectangle){{
                            c.coord.x + cell_w() + kItemX[item], c.coord.y
                        }, {
                            kItemW[item], c.size.h
                        }
    };
}

static bool param_on(uint32_t id) {
    return synthlib_panel_ui_values()[id] >= 0.5;
}

static uint16_t silent_rows(const tDsGrid * grid) {
    uint16_t mutes = 0, solos = 0;

    for (int i = 0; i < gTracks; i++) {
        mutes |= (uint16_t)(param_on(grid->muteParam + (uint32_t)i) << i);
        solos |= (uint16_t)(param_on(grid->muteParam + (uint32_t)gTracks + (uint32_t)i) << i);
    }

    return dseq_silent(mutes, solos);
}

static tDsPlug * gMenuPlug;   // the scale menu's, till it is chosen
static int       gMenuTrack;

static void scale_chosen(void * user, int index) {
    tDsPattern * p = dsq_lock(gMenuPlug);

    (void)user;
    p->scale[gMenuTrack] = (uint8_t)index;
    dsq_unlock(gMenuPlug, true);
}

static tRectangle start_rect(void) {
    return (tRectangle){{
                            GRID_X, HEAD_Y
                        }, {
                            80.0, BUTTON_H
                        }
    };
}

static tRectangle variation_rect(bool play, int v) {
    return (tRectangle){{
                            GRID_X + (play ? 420.0 : 150.0) + v * 28.0, HEAD_Y
                        }, {
                            25.0, BUTTON_H
                        }
    };
}

static const char *const kRandomNames[3] = {"GEN", "MOD", "UNDO"};
static const char *const kRotateNames[3] = {"ROT <", "ROT >", "SELECT"};   // notes §8: SELECT, lit with a selection
static const char *const kTargetNames[2] = {"ALL", "NONE"};                // notes §2: which drums GEN and MOD write

typedef struct {   // notes §6: one variation, cut or copied
    bool     full;
    uint8_t  step[DSEQ_TRACKS][DSEQ_STEPS];
    uint16_t accent;
} tDsClip;

static tDsClip           gClip;
static tDsPlug *         gMenuUser; // the variation menu's, till an entry is chosen
static int               gMenuVar;
static char              gMenuText[4][24];
static const char *      gMenuNames[4]   = {gMenuText[0], gMenuText[1], gMenuText[2], gMenuText[3]};

static tRectangle random_rect(int k) {
    return (tRectangle){{
                            GRID_X + k * 86.0, RANDOM_Y
                        }, {
                            80.0, BUTTON_H
                        }
    };
}

static tRectangle rotate_rect(int k) {   // notes §6: right of UNDO
    return (tRectangle){{
                            GRID_X + 3 * 86.0 + k * 62.0, RANDOM_Y
                        }, {
                            56.0, BUTTON_H
                        }
    };
}

static tRectangle target_rect(int k) {   // notes §2: right of SELECT
    return (tRectangle){{
                            GRID_X + 444.0 + k * 50.0, RANDOM_Y
                        }, {
                            46.0, BUTTON_H
                        }
    };
}

static tRectangle drag_rect(void) {   // notes §4
    return (tRectangle){{
                            gWidth - GRID_X - 120.0, RANDOM_Y
                        }, {
                            120.0, BUTTON_H
                        }
    };
}

static tRectangle view_rect(int k) {   // notes §5
    return (tRectangle){{
                            GRID_X + 740.0 + k * 28.0, RANDOM_Y
                        }, {
                            25.0, BUTTON_H
                        }
    };
}

static tRectangle name_rect(int row) {   // a track's name: a click puts it in or out of GEN and MOD
    return (tRectangle){{
                            GRID_X - 16.0, cell(row, 0).coord.y
                        }, {
                            LABEL_W + 10.0, row_h() - GAP
                        }
    };
}

static tRectangle enter_rect(int e) {
    return (tRectangle){{
                            GRID_X + 696.0 + e * 54.0, HEAD_Y
                        }, {
                            50.0, BUTTON_H
                        }
    };
}

static uint32_t all_targets(void) {
    return (1u << (gTracks + 1)) - 1u;
}

static uint32_t targets(const tDsGrid * grid) {
    return (uint32_t)lround(synthlib_panel_ui_values()[grid->randParam + 5] * all_targets());
}

static void set_targets(const tDsGrid * grid, void * inst, uint32_t to) {
    synthlib_panel_ui_edit(inst, grid->randParam + 5, (to & all_targets()) / (double)all_targets());
}

static bool inside(tRectangle r, tCoord at) {
    return (at.x >= r.coord.x) && (at.x < r.coord.x + r.size.w) && (at.y >= r.coord.y) && (at.y < r.coord.y + r.size.h);
}

static tRgb dim(tRgb c, double f) {
    return (tRgb){
        c.red * f, c.green * f, c.blue * f
    };
}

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

static void label_at(double x, double y, const char * s) {
    set_rgb_colour((tRgb)RGB_GREY_7);
    render_text(mainArea, (tRectangle){{x, y + 6.0}, {0.0, 12.0}}, s);
}

static void draw_step(tRectangle c, uint8_t st, double fade, tRgb back, tRgb orange, tRgb red) {   // notes §1
    int level = ds_level(st), hits = ds_hits(st);

    set_rgb_colour(dim((level == eDsOff) ? back : (level == eDsSoft) ? dim(orange, 0.5) : orange, fade));
    render_rectangle(mainArea, c);

    if (level == eDsOff) {
        return;
    }

    if (st & DS_ACCENT) {   // a bar along its top
        set_rgb_colour(dim(red, fade));
        render_rectangle(mainArea, (tRectangle){{c.coord.x, c.coord.y}, {c.size.w, fmax(3.0, c.size.h * 0.18)}});
    }
    set_rgb_colour((tRgb){0.1, 0.1, 0.1});

    if (st & DS_FLAM) {
        text_centred((tRectangle){{c.coord.x, c.coord.y + 1.0}, {c.size.w * ((hits > 1) ? 0.4 : 1.0), c.size.h}}, "F",
                     (gView == 8) ? 8.0 : (gView == 4) ? 10.0 : 12.0);
    }

    for (int k = 1; k < hits; k++) {   // the sub-hits, as bars between them
        render_rectangle(mainArea, (tRectangle){{c.coord.x + c.size.w * k / hits - 1.0, c.coord.y + 4.0}, {2.0, c.size.h - 8.0}});
    }
}

static void tips(const tDsPattern * p) {   // tooltip.c notes §1
    static const char *const kRandom[3]        = {
        "GEN\nWrites a new pattern for the drums whose lamp is lit, as the RANDOMIZE dials say.",
        "MOD\nChanges the pattern a little: hits move, drop out, turn soft or loud, or gain a roll.",
        "UNDO\nTakes back GEN and MOD, the last first."
    };
    static const char *const kRotate[3]        = {
        "Rotate Back\nMoves the selected steps, or the whole variation, one step earlier. The first goes to the end.",
        "Rotate On\nMoves the selected steps, or the whole variation, one step later. The last goes to the start.",
        "SELECT\nSelects every step shown, or clears the selection. Shift-click steps to select a run of them."
    };
    static const char *const kEnter[eEnters]   = {
        "NORMAL\nA click on a step then sets or clears a hit.",
        "SOFT\nA click on a step then sets or clears a soft hit, at about two thirds of a normal one.",
        "ACCENT\nA click on a step then makes it louder, or takes its accent away.",
        "FLAM\nA click on a step then adds a quieter stroke just before it, or takes it away.",
        "1/2\nA click on a step then splits it into two quick hits, or makes it one again.",
        "1/3\nA click on a step then splits it into three quick hits, or makes it one again.",
        "1/4\nA click on a step then splits it into four quick hits, or makes it one again.",
        "LAST\nA click on a step then ends the drum's pattern there, so each drum can loop at its own length. On TOTAL ACCENT it sets them all."
    };
    static const char *const kItem[eTrackItems] = {
        [eTrackMute]    = "Mute\nSilences this drum in the pattern.",
        [eTrackSolo]    = "Solo\nPlays only this drum, and any others soloed.",
        [eTrackScale]   = "Scale\nHow long this drum's steps are. PTN follows the pattern's own Scale.",
        [eTrackShuffle] = "Shuffle\nThis drum's own swing. PTN follows the Shuffle dial. Click the left half for less, the right half for more."
    };

    tooltip_at(start_rect(), "START\nRuns the pattern on its own, at the host's tempo. With Sync on, the host starts and stops it.");
    tooltip_at(drag_rect(), "DRAG MIDI\nDrag this onto a track of the host for the pattern as a MIDI clip, each drum on its own key.");
    tooltip_at(target_rect(0), "ALL\nLets GEN and MOD write every drum.");
    tooltip_at(target_rect(1), "NONE\nKeeps GEN and MOD off every drum, to choose a few by name.");

    for (int k = 0; k < 4; k++) {
        tooltip_at(view_rect(k), "VIEW\nHow many variations are shown at once.");
    }

    for (int k = 0; k < 3; k++) {
        tooltip_at(random_rect(k), kRandom[k]);
        tooltip_at(rotate_rect(k), kRotate[k]);
    }

    for (int e = 0; e < eEnters; e++) {
        tooltip_at(enter_rect(e), kEnter[e]);
    }

    for (int v = 0; v < DSEQ_VARIATIONS; v++) {
        tooltip_at(variation_rect(false, v), "EDIT\nShows this variation in the grid. Right-click to cut, copy, paste or clear it.");
        tooltip_at(variation_rect(true, v), ((p->chain >> v) & 1) ? "PLAY\nThis variation is played in turn with the others that are lit. Click to leave it out."
                                                                  : "PLAY\nAdds this variation to those played in turn.");
    }

    for (int row = 0; row <= gTracks; row++) {
        tooltip_at(name_rect(row), (row == 0) ? "TOTAL ACCENT\nIts steps make every drum louder there. Click the name to let GEN and MOD write it, or keep them off."
                                              : "Drum\nWhile its lamp is lit, GEN and MOD write this drum. Click to change that; Shift-click for it alone.");

        for (int item = 0; (row > 0) && (item < eTrackItems); item++) {
            tooltip_at(track_rect(row, item), kItem[item]);
        }
    }
}

void dsg_draw(const tDsGrid * grid, void * inst) {
    const tRgb orange = {0.92, 0.55, 0.25}, red = {0.85, 0.22, 0.16}, lit = {0.95, 0.85, 0.45};
    tDsPlug *  user = grid->plug(inst);
    tDsPattern p;
    char       s[8];
    bool       running;
    int        nowStep[DSEQ_TRACKS], nowVar[DSEQ_TRACKS];

    if (synthlib_panel_ui_page() != grid->page) {
        return;
    }
    take(grid);
    read_prefs();
    p       = *dsq_lock(user);
    dsq_unlock(user, false);
    running = atomic_load(&user->seq.running);

    for (int i = 0; i < gTracks; i++) {   // read while the audio thread writes: a frame may be a step behind
        nowStep[i] = atomic_load(&user->seq.shownStep[i]);
        nowVar[i]  = atomic_load(&user->seq.shownVar[i]);
    }

    button(start_rect(), running ? "STOP" : "START", running, (tRgb){0.4, 0.8, 0.4});
    label_at(GRID_X + 108.0, HEAD_Y, "EDIT");
    label_at(GRID_X + 380.0, HEAD_Y, "PLAY");
    label_at(GRID_X + 652.0, HEAD_Y, "ENTER");

    for (int v = 0; v < DSEQ_VARIATIONS; v++) {
        snprintf(s, sizeof(s), "%c", 'A' + v);
        button(variation_rect(false, v), s, v == gEditVariation, lit);
        button(variation_rect(true, v), s, (p.chain >> v) & 1, orange);

        for (int i = 0; running && (i < gTracks); i++) {   // notes §1: a variation playing, underlined
            if ((nowVar[i] == v) && (nowStep[i] >= 0)) {
                tRectangle r = variation_rect(true, v);

                set_rgb_colour((tRgb){1.0, 1.0, 1.0});
                render_rectangle(mainArea, (tRectangle){{r.coord.x, r.coord.y + r.size.h + 2.0}, {r.size.w, 3.0}});
                break;
            }
        }
    }

    for (int e = 0; e < eEnters; e++) {
        button(enter_rect(e), kEnterNames[e], e == gEnter, lit);
    }

    for (int k = 0; k < 3; k++) {
        button(random_rect(k), kRandomNames[k], false, lit);
        button(rotate_rect(k), kRotateNames[k], (k == 2) && (gSelLo >= 0), (k == 2) ? (tRgb){0.45, 0.65, 0.95}
                                                                                                               : lit);
    }

    for (int k = 0; k < 2; k++) {
        button(target_rect(k), kTargetNames[k], targets(grid) == ((k == 0) ? all_targets() : 0u), (tRgb){0.4, 0.85, 0.45});
    }

    label_at(target_rect(1).coord.x + 56.0, RANDOM_Y, "or a drum's name");
    label_at(view_rect(0).coord.x - 42.0, RANDOM_Y, "VIEW");

    for (int k = 0; k < 4; k++) {
        snprintf(s, sizeof(s), "%d", kViews[k]);
        button(view_rect(k), s, gView == kViews[k], lit);
    }

    button(drag_rect(), "DRAG MIDI", false, lit);
    label_at(drag_rect().coord.x - 128.0, RANDOM_Y, "onto a track: a clip");

    for (int item = 0; item < eTrackItems; item++) {   // notes §3
        tRectangle r = track_rect(0, item);

        set_rgb_colour((tRgb){0.6, 0.6, 0.6});
        text_centred((tRectangle){{r.coord.x, NUMBER_Y}, {r.size.w, 14.0}}, kItemNames[item], 11.0);
    }

    int first = first_variation(), cols = DSEQ_STEPS * gView;

    set_rgb_colour((tRgb){0.45, 0.45, 0.45});
    render_text(mainArea, (tRectangle){{GRID_X, NUMBER_Y + 1.0}, {0.0, 9.0}}, "SHIFT: SELECT");   // notes §8

    for (int col = 0; col < cols; col++) {   // side by side, each variation's letter in place of its 1
        tRectangle c      = cell(0, col);
        int        st = col % DSEQ_STEPS, var = first + col / DSEQ_STEPS;
        bool       letter = (gView > 1) && (st == 0);

        if (selected(var * DSEQ_STEPS + st)) {   // notes §8
            set_rgb_colour((tRgb){0.25, 0.4, 0.7});
            render_rectangle(mainArea, (tRectangle){{c.coord.x - GAP / 2.0, number_y(col)}, {cell_w(), 15.0}});
        }

        if ((gView > 1) && !letter && (st % 4 != 0)) {
            continue;
        }
        set_rgb_colour(letter ? ((var == gEditVariation) ? lit : (tRgb){0.8, 0.8, 0.8})
                              : (st % 4 == 0) ? (tRgb){0.8, 0.8, 0.8}
                                                                      : (tRgb){0.45, 0.45, 0.45});

        if (letter) {
            snprintf(s, sizeof(s), "%c", 'A' + var);
        } else {
            snprintf(s, sizeof(s), "%d", st + 1);
        }
        text_centred((tRectangle){{c.coord.x, number_y(col)}, {c.size.w, 14.0}}, s, (letter || (gView == 1)) ? 11.0 : 9.0);
    }

    for (int row = 0; row <= gTracks; row++) {
        int  i     = row - 1;
        bool in    = (targets(grid) >> ((row == 0) ? gTracks : i)) & 1u;

        for (int band = 0; band < bands(); band++) {   // notes §2: a lamp, lit while GEN and MOD write the row
            double y = band_y(band) + row * row_h();

            set_rgb_colour(in ? (tRgb){0.4, 0.85, 0.45}
                                                        : (tRgb){0.22, 0.22, 0.23});
            render_rectangle(mainArea, (tRectangle){{GRID_X - 14.0, y + (row_h() - GAP) / 2.0 - 4.0}, {8.0, 8.0}});
            set_rgb_colour(!in ? (tRgb){0.5, 0.5, 0.5}
                                                       : (row == 0) ? red : (tRgb){0.85, 0.85, 0.85});
            render_text(mainArea, (tRectangle){{GRID_X, y + (row_h() - 14.0) / 2.0}, {0.0, (row_h() < 20.0) ? 9.0 : 11.0}},
                        (row == 0) ? "TOTAL ACCENT" : grid->names[i]);
        }

        bool quiet = (row > 0) && ((silent_rows(grid) >> i) & 1u);

        if (row > 0) {   // notes §3
            char sh[8];

            button(track_rect(row, eTrackMute), "M", param_on(grid->muteParam + (uint32_t)i), (tRgb){0.95, 0.65, 0.25});
            button(track_rect(row, eTrackSolo), "S", param_on(grid->muteParam + (uint32_t)gTracks + (uint32_t)i), (tRgb){0.45, 0.8, 0.45});
            button(track_rect(row, eTrackScale), kScaleNames[(p.scale[i] <= eDsScales) ? p.scale[i] : 0], p.scale[i] != 0, lit);

            if (p.shuffle[i] == 0) {
                snprintf(sh, sizeof(sh), "PTN");
            } else {
                snprintf(sh, sizeof(sh), "%d%%", p.shuffle[i]);
            }
            button(track_rect(row, eTrackShuffle), sh, p.shuffle[i] != 0, lit);
        }

        for (int col = 0; col < cols; col++) {
            int        st = col % DSEQ_STEPS, var = first + col / DSEQ_STEPS;
            tRectangle c      = cell(row, col);
            bool       beyond = (row > 0) && (st > p.last[i]);
            tRgb       back   = (st / 4 % 2 == 0) ? (tRgb){
                0.15, 0.15, 0.16
            }
                                                                           : (tRgb){
                0.12, 0.12, 0.13
            };

            if (row == 0) {
                set_rgb_colour(((p.accent[var] >> st) & 1u) ? red : back);
                render_rectangle(mainArea, c);
                continue;
            }
            draw_step(c, p.step[var][i][st], (beyond || quiet) ? 0.35 : 1.0, back, orange, red);

            if (running && (nowStep[i] == st) && (nowVar[i] == var)) {   // the step playing
                set_rgb_colour((tRgb){1.0, 1.0, 1.0});
                render_rectangle(mainArea, (tRectangle){{c.coord.x, c.coord.y + c.size.h - 3.0}, {c.size.w, 3.0}});
            }
        }
    }
    tips(&p);
}

static uint8_t entered(uint8_t st, int enter) {   // a click on a step, in the mode ENTER names
    int level = ds_level(st);

    switch (enter) {
        case eEnterNormal: return (level == eDsOn) ? 0 : (uint8_t)((st & ~DS_LEVEL) | eDsOn);

        case eEnterSoft:   return (level == eDsSoft) ? 0 : (uint8_t)((st & ~DS_LEVEL) | eDsSoft);

        case eEnterAccent: return (level == eDsOff) ? (uint8_t)(eDsOn | DS_ACCENT) : (uint8_t)(st ^ DS_ACCENT);

        case eEnterFlam:   return (level == eDsOff) ? (uint8_t)(eDsOn | DS_FLAM) : (uint8_t)(st ^ DS_FLAM);

        default:
        {
            int want = 2 + (enter - eEnterTwo);

            if (level == eDsOff) {
                return ds_with_hits(eDsOn, want);
            }
            return ds_with_hits(st, (ds_hits(st) == want) ? 1 : want);
        }
    }
}

static void randomize(const tDsGrid * grid, void * inst, int kind) {   // notes §2
    const double * v    = synthlib_panel_ui_values();
    tDsPlug *      user = grid->plug(inst);
    tDrRand *      r    = grid->rand(inst);
    tDrSettings    s    = {
        (int)lround(v[grid->randParam] * 100.0),     (int)lround(v[grid->randParam + 1] * 100.0),
        (int)lround(v[grid->randParam + 2] * 100.0), (int)lround(v[grid->randParam + 3] * 100.0),
        (int)lround(v[grid->randParam + 4] * 100.0), targets(grid),
    };
    tDsPattern *   p    = dsq_lock(user);
    int            lo   = (gSelLo >= 0) ? gSelLo : gEditVariation * DSEQ_STEPS;
    int            hi   = (gSelLo >= 0) ? gSelHi : lo + DSEQ_STEPS - 1;
    int            back;

    if (kind == 2) {
        if ((back = drand_undo(r, p)) >= 0) {
            gEditVariation = back;
        }
        dsq_unlock(user, true);
        return;
    }
    drand_group(r);

    for (int var = lo / DSEQ_STEPS; var <= hi / DSEQ_STEPS; var++) {   // notes §8: each variation the selection touches
        tDsPattern was = *p;

        if (kind == 0) {
            drand_generate(r, p, var, gTracks, grid->roles, &s);
        } else {
            drand_modify(r, p, var, gTracks, grid->roles, &s);
        }

        for (int st = 0; st < DSEQ_STEPS; st++) {   // the steps outside it as they were
            uint16_t bit = (uint16_t)(1u << st);

            if ((var * DSEQ_STEPS + st >= lo) && (var * DSEQ_STEPS + st <= hi)) {
                continue;
            }

            for (int i = 0; i < gTracks; i++) {
                p->step[var][i][st] = was.step[var][i][st];
            }

            p->accent[var] = (uint16_t)((p->accent[var] & ~bit) | (was.accent[var] & bit));
        }
    }

    dsq_unlock(user, true);
}

static uint16_t rotate_bits(uint16_t bits, int len, int by) {   // the low len bits, round
    uint16_t out = bits & (uint16_t) ~((1u << len) - 1u);

    for (int s = 0; s < len; s++) {
        if ((bits >> s) & 1u) {
            out |= (uint16_t)(1u << ((s + by + len) % len));
        }
    }

    return out;
}

static void rotate(tDsPattern * p, int v, int by) {   // notes §6: each track round its own length, the accents round the longest
    int longest = 1;

    for (int i = 0; i < gTracks; i++) {
        int     len = 1 + p->last[i] % DSEQ_STEPS;
        uint8_t was[DSEQ_STEPS];

        longest = (len > longest) ? len : longest;
        memcpy(was, p->step[v][i], sizeof(was));

        for (int s = 0; s < len; s++) {
            p->step[v][i][(s + by + len) % len] = was[s];
        }
    }

    p->accent[v] = rotate_bits(p->accent[v], longest, by);
}

static void rotate_run(tDsPattern * p, int lo, int hi, int by) {   // notes §8: steps lo..hi (v * 16 + step), one run across variations
    int     n = hi - lo + 1;
    uint8_t was[DSEQ_VARIATIONS * DSEQ_STEPS];
    bool    acc[DSEQ_VARIATIONS * DSEQ_STEPS];

    for (int i = 0; i < gTracks; i++) {
        for (int k = 0; k < n; k++) {
            was[k] = p->step[(lo + k) / DSEQ_STEPS][i][(lo + k) % DSEQ_STEPS];
        }

        for (int k = 0; k < n; k++) {
            int to = lo + (k + by + n) % n;

            p->step[to / DSEQ_STEPS][i][to % DSEQ_STEPS] = was[k];
        }
    }

    for (int k = 0; k < n; k++) {
        acc[k] = (p->accent[(lo + k) / DSEQ_STEPS] >> ((lo + k) % DSEQ_STEPS)) & 1u;
    }

    for (int k = 0; k < n; k++) {
        int      to  = lo + (k + by + n) % n;
        uint16_t bit = (uint16_t)(1u << (to % DSEQ_STEPS));

        p->accent[to / DSEQ_STEPS] = (uint16_t)((p->accent[to / DSEQ_STEPS] & ~bit) | (acc[k] ? bit : 0u));
    }
}

static void menu_chosen(void * user, int index) {   // notes §6: Cut, Copy, Paste, Clear
    tDsPattern * p = dsq_lock(gMenuUser);
    int          v = gMenuVar;

    (void)user;

    if (index <= 1) {
        gClip.full   = true;
        memcpy(gClip.step, p->step[v], sizeof(gClip.step));
        gClip.accent = p->accent[v];
    } else if ((index == 2) && gClip.full) {
        memcpy(p->step[v], gClip.step, sizeof(gClip.step));
        p->accent[v] = gClip.accent;
    }

    if ((index == 0) || (index == 3)) {
        memset(p->step[v], 0, sizeof(p->step[v]));
        p->accent[v] = 0;
    }
    dsq_unlock(gMenuUser, index != 1);
}

bool dsg_context(const tDsGrid * grid, void * inst, tCoord at) {   // notes §6
    if (synthlib_panel_ui_page() != grid->page) {
        return false;
    }
    take(grid);

    for (int v = 0; v < DSEQ_VARIATIONS; v++) {
        for (int play = 0; play < 2; play++) {
            tRectangle r = variation_rect(play != 0, v);

            if (!inside(r, at)) {
                continue;
            }
            gMenuUser = grid->plug(inst);
            gMenuVar  = v;
            snprintf(gMenuText[0], sizeof(gMenuText[0]), "Cut %c", 'A' + v);
            snprintf(gMenuText[1], sizeof(gMenuText[1]), "Copy %c", 'A' + v);
            snprintf(gMenuText[2], sizeof(gMenuText[2]), gClip.full ? "Paste to %c" : "(nothing copied)", 'A' + v);
            snprintf(gMenuText[3], sizeof(gMenuText[3]), "Clear %c", 'A' + v);
            synthlib_panel_ui_open_menu(r, gMenuNames, 4, 1, 110.0, menu_chosen, at);
            return true;
        }
    }

    return false;
}

bool dsg_release(const tDsGrid * grid, void * inst, const void * held, tCoord at) {   // notes §7
    tCoord replay;

    if (held != &gHold) {
        return false;
    }

    if (slhold_release(&gHold, held, at, &replay)) {
        gHold.acting = true;
        (void)dsg_press(grid, inst, replay);
        gHold.acting = false;
    }
    return true;
}

static bool press_buttons(const tDsGrid * grid, void * inst, tDsPlug * user, tCoord at) {   // START, the heads, the randomizer
    if (inside(start_rect(), at)) {
        if (slhold_act(&gHold, start_rect(), at)) {   // notes §7: buttons on the release
            dsq_play(user, !atomic_load(&user->seq.running));
        }
        return true;
    }

    if (inside(drag_rect(), at)) {   // notes §4: the drag itself is the view's
        return true;
    }

    for (int k = 0; k < 4; k++) {
        if (inside(view_rect(k), at)) {   // notes §5
            if (slhold_act(&gHold, view_rect(k), at)) {
                gView = kViews[k];
                prefs_set_int("seqView", gView);
            }
            return true;
        }
    }

    for (int e = 0; e < eEnters; e++) {
        if (inside(enter_rect(e), at)) {
            if (slhold_act(&gHold, enter_rect(e), at)) {
                gEnter = e;
            }
            return true;
        }
    }

    for (int k = 0; k < 3; k++) {
        if (inside(random_rect(k), at)) {
            if (slhold_act(&gHold, random_rect(k), at)) {
                randomize(grid, inst, k);
            }
            return true;
        }
    }

    for (int k = 0; k < 2; k++) {
        if (inside(target_rect(k), at)) {   // notes §2
            if (slhold_act(&gHold, target_rect(k), at)) {
                set_targets(grid, inst, (k == 0) ? all_targets() : 0u);
            }
            return true;
        }

        if (inside(rotate_rect(k), at)) {   // notes §6
            if (slhold_act(&gHold, rotate_rect(k), at)) {
                if (gSelLo >= 0) {   // notes §8: the selection, as one run
                    rotate_run(dsq_lock(user), gSelLo, gSelHi, (k == 0) ? -1 : 1);
                } else {
                    rotate(dsq_lock(user), gEditVariation, (k == 0) ? -1 : 1);
                }
                dsq_unlock(user, true);
            }
            return true;
        }
    }

    if (inside(rotate_rect(2), at)) {   // notes §8: SELECT: none, or every step shown
        if (slhold_act(&gHold, rotate_rect(2), at)) {
            gSelLo     = (gSelLo >= 0) ? -1 : first_variation() * DSEQ_STEPS;
            gSelHi     = (first_variation() + gView) * DSEQ_STEPS - 1;
            gSelAnchor = gSelLo;
        }
        return true;
    }

    for (int v = 0; v < DSEQ_VARIATIONS; v++) {
        if (inside(variation_rect(false, v), at)) {
            if (slhold_act(&gHold, variation_rect(false, v), at)) {
                gEditVariation = v;
            }
            return true;
        }

        if (inside(variation_rect(true, v), at)) {   // never the last one off
            if (slhold_act(&gHold, variation_rect(true, v), at)) {
                tDsPattern * p = dsq_lock(user);
                uint8_t      c = (uint8_t)(p->chain ^ (1u << v));

                p->chain = (c == 0) ? p->chain : c;
                dsq_unlock(user, true);
            }
            return true;
        }
    }

    return false;
}

static bool press_tracks(const tDsGrid * grid, void * inst, tDsPlug * user, tCoord at) {   // notes §3: the column right of the steps, the names
    for (int i = 0; i < gTracks; i++) {
        tRectangle sh = track_rect(i + 1, eTrackShuffle);

        for (int item = eTrackMute; item <= eTrackSolo; item++) {
            uint32_t id = grid->muteParam + (uint32_t)i + ((item == eTrackSolo) ? (uint32_t)gTracks : 0u);

            if (inside(track_rect(i + 1, item), at)) {
                if (slhold_act(&gHold, track_rect(i + 1, item), at)) {
                    synthlib_panel_ui_edit(inst, id, param_on(id) ? 0.0 : 1.0);
                }
                return true;
            }
        }

        if (inside(track_rect(i + 1, eTrackScale), at)) {
            gMenuPlug  = user;
            gMenuTrack = i;
            synthlib_panel_ui_open_menu(track_rect(i + 1, eTrackScale), kScaleNames, 1 + eDsScales, 1, 60.0, scale_chosen, at);
            return true;
        }

        if (inside(sh, at)) {   // the left half lowers it, the right half raises it, 5 % a click; below 50 % the pattern's
            if (slhold_act(&gHold, sh, at)) {
                tDsPattern * p = dsq_lock(user);
                int          up = (at.x >= sh.coord.x + sh.size.w / 2.0), x = p->shuffle[i];

                x             = up ? ((x == 0) ? 50 : x + 5) : ((x <= 50) ? 0 : x - 5);
                p->shuffle[i] = (uint8_t)((x > 75) ? 75 : x);
                dsq_unlock(user, true);
            }
            return true;
        }
    }

    for (int row = 0; row <= gTracks; row++) {
        if (inside(name_rect(row), at)) {   // notes §2: in or out of GEN and MOD; shift: it alone, or all again
            uint32_t bit   = 1u << ((row == 0) ? gTracks : row - 1);
            bool     alone = shift_modifier_held();

            if (slhold_act(&gHold, name_rect(row), at)) {
                uint32_t to = targets(grid) ^ bit;

                if (alone) {
                    to = (targets(grid) == bit) ? all_targets() : bit;
                }
                set_targets(grid, inst, to);
            }
            return true;
        }
    }

    return false;
}

bool dsg_press(const tDsGrid * grid, void * inst, tCoord at) {
    tDsPlug * user = grid->plug(inst);

    if (synthlib_panel_ui_page() != grid->page) {
        return false;
    }
    take(grid);
    read_prefs();

    if (press_buttons(grid, inst, user, at) || press_tracks(grid, inst, user, at)) {
        return true;
    }

    for (int col = 0, first = first_variation(); col < DSEQ_STEPS * gView; col++) {   // notes §8: a step number selects
        tRectangle c = cell(0, col);

        if (inside((tRectangle){{c.coord.x, number_y(col)}, {cell_w(), 15.0}}, at)) {
            select_to((first + col / DSEQ_STEPS) * DSEQ_STEPS + col % DSEQ_STEPS);
            return true;
        }
    }

    for (int row = 0; row <= gTracks; row++) {
        for (int col = 0, first = first_variation(); col < DSEQ_STEPS * gView; col++) {   // a click edits the variation it is in
            int          st = col % DSEQ_STEPS;

            if (!inside(cell(row, col), at)) {
                continue;
            }

            if (shift_modifier_held()) {   // notes §8: a selection, not an edit
                select_to((first + col / DSEQ_STEPS) * DSEQ_STEPS + st);
                return true;
            }
            gEditVariation = first + col / DSEQ_STEPS;
            tDsPattern * p  = dsq_lock(user);

            if (gEnter == eEnterLast) {   // the accent row sets every track's
                for (int i = 0; i < gTracks; i++) {
                    if ((row == 0) || (i == row - 1)) {
                        p->last[i] = (uint8_t)st;
                    }
                }
            } else if (row == 0) {
                p->accent[gEditVariation] ^= (uint16_t)(1u << st);
            } else {
                uint8_t * w = &p->step[gEditVariation][row - 1][st];

                *w = entered(*w, gEnter);
            }
            dsq_unlock(user, true);
            return true;
        }
    }

    return false;
}

// ---- For a drawn front panel - notes §11 -----------------------------------------------------------------------

int dsg_variation(void) {
    return gEditVariation;
}

void dsg_set_chain(tDsPlug * plug, uint8_t chain) {
    if (chain != 0) {
        dsq_lock(plug)->chain = chain;
        dsq_unlock(plug, true);
    }
}

uint8_t dsg_chain(tDsPlug * plug) {
    uint8_t chain = dsq_lock(plug)->chain;

    dsq_unlock(plug, false);
    return chain;
}

void dsg_edit_variation(tDsPlug * plug, int variation) {
    uint8_t chain = dsg_chain(plug);

    gEditVariation = (variation + DSEQ_VARIATIONS) % DSEQ_VARIATIONS;

    if ((chain & (chain - 1)) == 0) {
        dsg_set_chain(plug, (uint8_t)(1u << gEditVariation));
    }
}

uint8_t dsg_step(tDsPlug * plug, int track, int step) {
    const tDsPattern * p = dsq_lock(plug);
    uint8_t            s = (track < 0) ? (((p->accent[gEditVariation] >> step) & 1u) ? eDsOn : eDsOff) : (uint8_t)ds_level(p->step[gEditVariation][track][step]);

    dsq_unlock(plug, false);
    return s;
}

void dsg_set_step(tDsPlug * plug, int track, int step, uint8_t level) {
    tDsPattern * p = dsq_lock(plug);

    if (track < 0) {
        uint16_t bit = (uint16_t)(1u << step);

        p->accent[gEditVariation] = (uint16_t)((p->accent[gEditVariation] & ~bit) | ((level != eDsOff) ? bit : 0u));
    } else {
        uint8_t * s = &p->step[gEditVariation][track][step];

        *s = (level == eDsOff) ? 0 : (uint8_t)((*s & ~DS_LEVEL) | level);
    }
    dsq_unlock(plug, true);
}

void dsg_clear(tDsPlug * plug, tDrRand * rand, int track) {
    tDsPattern * p = dsq_lock(plug);

    drand_save(rand, p, gEditVariation);

    for (int i = 0; i < DSEQ_TRACKS; i++) {
        if ((track == -2) || (track == i)) {
            memset(p->step[gEditVariation][i], 0, sizeof(p->step[gEditVariation][i]));
        }
    }

    if (track < 0) {
        p->accent[gEditVariation] = 0;
    }
    dsq_unlock(plug, true);
}

int dsg_last_step(tDsPlug * plug) {
    const tDsPattern * p    = dsq_lock(plug);
    int                last = 0;

    for (int i = 0; i < plug->seq.tracks; i++) {
        last = (p->last[i] > last) ? p->last[i] : last;
    }

    dsq_unlock(plug, false);
    return last;
}

void dsg_set_last_step(tDsPlug * plug, int step) {
    tDsPattern * p = dsq_lock(plug);

    for (int i = 0; i < DSEQ_TRACKS; i++) {
        p->last[i] = (uint8_t)step;
    }

    dsq_unlock(plug, true);
}

bool dsg_drag(const tDsGrid * grid, void * inst, tCoord at, const char * name, char * path, size_t len) {   // notes §4
    char title[96];

    if ((synthlib_panel_ui_page() != grid->page) || !inside(drag_rect(), at) || (grid->keys == NULL)) {
        return false;
    }
    snprintf(title, sizeof(title), "%s %s", grid->product, name);
    return mfw_temp_path(grid->product, title, path, len) && dsq_midi(grid->plug(inst), grid->keys, path, title);
}

static const char kHelpSequencer[]  =  // notes §9
                                      "The SEQ tab: a step sequencer, a row for each drum, sixteen steps to a variation and eight variations, A to H.\n\n"
                                      "Sync On (the default) plays with the host: it starts and stops with the host's transport and puts every step on its "
                                      "sample, at any tempo and sample rate, loops included. Off, or while the host is stopped, START runs it on its own "
                                      "clock at the host's last tempo, and so do MIDI keys 22 (start) and 23 (stop).\n\n"
                                      "EDIT picks the variation the grid shows; VIEW shows 1, 2, 4 or 8 side by side. PLAY picks the variations played: "
                                      "a click adds or removes one, and they play in turn, A first. Keys 12 to 19 play A to H alone.\n\n"
                                      "ENTER says what a click on a step does: NORMAL and SOFT set or clear a hit, ACCENT and FLAM add or take away their "
                                      "mark, 1/2, 1/3 and 1/4 divide a step into that many hits (the same again makes it one), and LAST makes the step the row's "
                                      "last, so each drum can loop its own length; on the TOTAL ACCENT row LAST sets every row's. A soft hit plays at "
                                      "about two thirds of a normal one. An accent, the step's own or the TOTAL ACCENT row's, adds up to Accent's amount; "
                                      "both together add all of it. A flam plays a quieter hit Flam milliseconds before the step.";

static const char kHelpEditing[]    =
    "Scale sets a step's length: 1/16, 1/32, 1/8 triplet or 1/16 triplet. Shuffle (50 % straight, up to 75 %) delays "
    "every second step of 1/16 and 1/32. Each row can have its own: SCALE and SHUFFLE right of the steps (PTN follows "
    "the dials; the left half of SHUFFLE lowers it, the right half raises it). M mutes a row, S solos it.\n\n"
    "Click a step number, or shift-click a step, to select a run of steps; ROT < and ROT > then turn just those, and without a "
    "selection they turn the whole variation, each row round its own length. SELECT clears a selection, or selects "
    "everything shown. A right-click on an EDIT or PLAY letter cuts, copies, pastes or clears that variation.\n\n"
    "DRAG MIDI: drag it onto a host's track to get the pattern as a MIDI clip, each drum on its own key, the "
    "variations played in turn.\n\n"
    "The Pat row of the preset bar saves and loads patterns with Scale, Shuffle, Flam and Accent; the Kit row the "
    "drums' sound. The pattern itself is saved with the host's project.";

static const char kHelpRandomizer[] =
    "GEN writes a new pattern into the variation shown (or into every variation a selection touches); MOD changes the "
    "one there a little: hits move a step, drop out, turn soft or loud, gain or lose a roll. UNDO takes back GEN and "
    "MOD, the last first, up to 32 variations' worth.\n\n"
    "Each drum writes like itself: the kick on the beats, the snare and clap on two and four, the hats on the "
    "eighths and sixteenths, the toms towards the end of the bar, the crash on the one.\n\n"
    "RANDOMIZE's dials steer it. Density: how many hits. Variation: how far from each drum's usual places, until at "
    "100 % any step is as likely as any other. Accents: how many accented steps, and how many on the TOTAL ACCENT row. "
    "Soft: how many soft hits, more of them off the beat. Rolls: how many flams and divided steps.\n\n"
    "GEN and MOD write only the drums whose lamp, left of the name, is lit: click a name to put it in or take it out, "
    "shift-click to have it alone (and again for all). ALL and NONE set every lamp; the TOTAL ACCENT row has one too. "
    "The choice is saved with the project.";

const char * dsg_help(int topic) {
    return (topic == 2) ? kHelpRandomizer : ((topic == 1) ? kHelpEditing : kHelpSequencer);
}
