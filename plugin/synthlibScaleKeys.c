/*
 * SynthLib - a scale shown as a keyboard octave, its keys lit or not, for a sequencer or randomizer panel.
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
// Notes: Docs/code-notes/synthlibScaleKeys.c.md.

#include <stdbool.h>
#include "synthlibDefs.h"
#include "synthlibScaleKeys.h"

#define KEY_W      (30.0)
#define KEY_H      (56.0)
#define KEYS_DY    (30.0)

static const int kWhite[7]   = {0, 2, 4, 5, 7, 9, 11};
static const int kBlack[5]   = {1, 3, 6, 8, 10};
static const int kBlackAt[5] = {1, 2, 4, 5, 6};   // which white key's left edge it sits on

static tRectangle key_rect(tCoord at, int pc) {
    for (int i = 0; i < 7; i++) {
        if (kWhite[i] == pc) {
            return (tRectangle){{
                                    at.x + 4.0 + i * KEY_W, at.y + KEYS_DY
                                }, {
                                    KEY_W - 2.0, KEY_H
                                }
            };
        }
    }

    for (int i = 0; i < 5; i++) {
        if (kBlack[i] == pc) {
            return (tRectangle){{
                                    at.x + 4.0 + kBlackAt[i] * KEY_W - 10.0, at.y + KEYS_DY
                                }, {
                                    18.0, KEY_H * 0.58
                                }
            };
        }
    }

    return (tRectangle){{
                            0.0, 0.0
                        }, {
                            0.0, 0.0
                        }
    };
}

static bool inside(tRectangle r, tCoord at) {
    return (at.x >= r.coord.x) && (at.x < r.coord.x + r.size.w) && (at.y >= r.coord.y) && (at.y < r.coord.y + r.size.h);
}

void slsk_draw(tCoord at, const double * lit) {
    for (int pass = 0; pass < 2; pass++) {   // white, then black over them
        for (int pc = 0; pc < 12; pc++) {
            bool black = (pc == 1) || (pc == 3) || (pc == 6) || (pc == 8) || (pc == 10);
            bool on    = lit[pc] >= 0.5;

            if (black != (pass == 1)) {
                continue;
            }
            set_rgb_colour(on ? (black ? (tRgb){0.80, 0.45, 0.10}
                                                                  : (tRgb){1.0, 0.70, 0.28})
                              : (black ? (tRgb){0.12, 0.12, 0.12}
                                                                  : (tRgb){0.82, 0.82, 0.82}));
            render_rectangle(mainArea, key_rect(at, pc));
        }
    }
}

int slsk_hit(tCoord at, tCoord press) {
    for (int k = 0; k < 12; k++) {   // black keys first: they sit over the white
        int pc = (k < 5) ? kBlack[k] : kWhite[k - 5];

        if (inside(key_rect(at, pc), press)) {
            return pc;
        }
    }

    return -1;
}
