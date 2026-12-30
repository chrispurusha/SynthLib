/*
 * SynthLib - an instrument's own controllers moving a plug-in's parameters.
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
// Notes: Docs/code-notes/synthlibCcIn.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_CC_IN_H__
#define __SYNTHLIB_CC_IN_H__

#include <stdbool.h>
#include <stdint.h>
#include "synthlibPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_CC_IN_COUNT        (120)     // controllers 0-119; 120-127 are the channel-mode messages
#define SYNTHLIB_CC_IN_NRPN(n)      (1000 + (n))   // notes §3: a translator's control for NRPN n
#define SYNTHLIB_CC_IN_MAX_MOVES    (4)

// notes §1a: where each parameter rests, normalized; a product that must tell a real 0 from "nothing sent" defines its own
#ifndef SYNTHLIB_CC_IN_REST
#define SYNTHLIB_CC_IN_REST         (0.0)
#endif

// notes §1: one hidden, unsaved parameter per controller, at the end of a product's table
#define SYNTHLIB_CC_IN_ROW(base, n) \
    {(base) + (n), "CC " #n " In", "CC" #n, eSynthLibUnitGeneric, 0.0, 127.0, SYNTHLIB_CC_IN_REST, 0, SYNTHLIB_MIDI_NONE, SYNTHLIB_PARAM_HIDDEN | SYNTHLIB_PARAM_NO_SAVE | SYNTHLIB_PARAM_EVENT}
#define SYNTHLIB_CC_IN_ROWS(base) \
    SYNTHLIB_CC_IN_ROW(base, 0), \
    SYNTHLIB_CC_IN_ROW(base, 1), \
    SYNTHLIB_CC_IN_ROW(base, 2), \
    SYNTHLIB_CC_IN_ROW(base, 3), \
    SYNTHLIB_CC_IN_ROW(base, 4), \
    SYNTHLIB_CC_IN_ROW(base, 5), \
    SYNTHLIB_CC_IN_ROW(base, 6), \
    SYNTHLIB_CC_IN_ROW(base, 7), \
    SYNTHLIB_CC_IN_ROW(base, 8), \
    SYNTHLIB_CC_IN_ROW(base, 9), \
    SYNTHLIB_CC_IN_ROW(base, 10), \
    SYNTHLIB_CC_IN_ROW(base, 11), \
    SYNTHLIB_CC_IN_ROW(base, 12), \
    SYNTHLIB_CC_IN_ROW(base, 13), \
    SYNTHLIB_CC_IN_ROW(base, 14), \
    SYNTHLIB_CC_IN_ROW(base, 15), \
    SYNTHLIB_CC_IN_ROW(base, 16), \
    SYNTHLIB_CC_IN_ROW(base, 17), \
    SYNTHLIB_CC_IN_ROW(base, 18), \
    SYNTHLIB_CC_IN_ROW(base, 19), \
    SYNTHLIB_CC_IN_ROW(base, 20), \
    SYNTHLIB_CC_IN_ROW(base, 21), \
    SYNTHLIB_CC_IN_ROW(base, 22), \
    SYNTHLIB_CC_IN_ROW(base, 23), \
    SYNTHLIB_CC_IN_ROW(base, 24), \
    SYNTHLIB_CC_IN_ROW(base, 25), \
    SYNTHLIB_CC_IN_ROW(base, 26), \
    SYNTHLIB_CC_IN_ROW(base, 27), \
    SYNTHLIB_CC_IN_ROW(base, 28), \
    SYNTHLIB_CC_IN_ROW(base, 29), \
    SYNTHLIB_CC_IN_ROW(base, 30), \
    SYNTHLIB_CC_IN_ROW(base, 31), \
    SYNTHLIB_CC_IN_ROW(base, 32), \
    SYNTHLIB_CC_IN_ROW(base, 33), \
    SYNTHLIB_CC_IN_ROW(base, 34), \
    SYNTHLIB_CC_IN_ROW(base, 35), \
    SYNTHLIB_CC_IN_ROW(base, 36), \
    SYNTHLIB_CC_IN_ROW(base, 37), \
    SYNTHLIB_CC_IN_ROW(base, 38), \
    SYNTHLIB_CC_IN_ROW(base, 39), \
    SYNTHLIB_CC_IN_ROW(base, 40), \
    SYNTHLIB_CC_IN_ROW(base, 41), \
    SYNTHLIB_CC_IN_ROW(base, 42), \
    SYNTHLIB_CC_IN_ROW(base, 43), \
    SYNTHLIB_CC_IN_ROW(base, 44), \
    SYNTHLIB_CC_IN_ROW(base, 45), \
    SYNTHLIB_CC_IN_ROW(base, 46), \
    SYNTHLIB_CC_IN_ROW(base, 47), \
    SYNTHLIB_CC_IN_ROW(base, 48), \
    SYNTHLIB_CC_IN_ROW(base, 49), \
    SYNTHLIB_CC_IN_ROW(base, 50), \
    SYNTHLIB_CC_IN_ROW(base, 51), \
    SYNTHLIB_CC_IN_ROW(base, 52), \
    SYNTHLIB_CC_IN_ROW(base, 53), \
    SYNTHLIB_CC_IN_ROW(base, 54), \
    SYNTHLIB_CC_IN_ROW(base, 55), \
    SYNTHLIB_CC_IN_ROW(base, 56), \
    SYNTHLIB_CC_IN_ROW(base, 57), \
    SYNTHLIB_CC_IN_ROW(base, 58), \
    SYNTHLIB_CC_IN_ROW(base, 59), \
    SYNTHLIB_CC_IN_ROW(base, 60), \
    SYNTHLIB_CC_IN_ROW(base, 61), \
    SYNTHLIB_CC_IN_ROW(base, 62), \
    SYNTHLIB_CC_IN_ROW(base, 63), \
    SYNTHLIB_CC_IN_ROW(base, 64), \
    SYNTHLIB_CC_IN_ROW(base, 65), \
    SYNTHLIB_CC_IN_ROW(base, 66), \
    SYNTHLIB_CC_IN_ROW(base, 67), \
    SYNTHLIB_CC_IN_ROW(base, 68), \
    SYNTHLIB_CC_IN_ROW(base, 69), \
    SYNTHLIB_CC_IN_ROW(base, 70), \
    SYNTHLIB_CC_IN_ROW(base, 71), \
    SYNTHLIB_CC_IN_ROW(base, 72), \
    SYNTHLIB_CC_IN_ROW(base, 73), \
    SYNTHLIB_CC_IN_ROW(base, 74), \
    SYNTHLIB_CC_IN_ROW(base, 75), \
    SYNTHLIB_CC_IN_ROW(base, 76), \
    SYNTHLIB_CC_IN_ROW(base, 77), \
    SYNTHLIB_CC_IN_ROW(base, 78), \
    SYNTHLIB_CC_IN_ROW(base, 79), \
    SYNTHLIB_CC_IN_ROW(base, 80), \
    SYNTHLIB_CC_IN_ROW(base, 81), \
    SYNTHLIB_CC_IN_ROW(base, 82), \
    SYNTHLIB_CC_IN_ROW(base, 83), \
    SYNTHLIB_CC_IN_ROW(base, 84), \
    SYNTHLIB_CC_IN_ROW(base, 85), \
    SYNTHLIB_CC_IN_ROW(base, 86), \
    SYNTHLIB_CC_IN_ROW(base, 87), \
    SYNTHLIB_CC_IN_ROW(base, 88), \
    SYNTHLIB_CC_IN_ROW(base, 89), \
    SYNTHLIB_CC_IN_ROW(base, 90), \
    SYNTHLIB_CC_IN_ROW(base, 91), \
    SYNTHLIB_CC_IN_ROW(base, 92), \
    SYNTHLIB_CC_IN_ROW(base, 93), \
    SYNTHLIB_CC_IN_ROW(base, 94), \
    SYNTHLIB_CC_IN_ROW(base, 95), \
    SYNTHLIB_CC_IN_ROW(base, 96), \
    SYNTHLIB_CC_IN_ROW(base, 97), \
    SYNTHLIB_CC_IN_ROW(base, 98), \
    SYNTHLIB_CC_IN_ROW(base, 99), \
    SYNTHLIB_CC_IN_ROW(base, 100), \
    SYNTHLIB_CC_IN_ROW(base, 101), \
    SYNTHLIB_CC_IN_ROW(base, 102), \
    SYNTHLIB_CC_IN_ROW(base, 103), \
    SYNTHLIB_CC_IN_ROW(base, 104), \
    SYNTHLIB_CC_IN_ROW(base, 105), \
    SYNTHLIB_CC_IN_ROW(base, 106), \
    SYNTHLIB_CC_IN_ROW(base, 107), \
    SYNTHLIB_CC_IN_ROW(base, 108), \
    SYNTHLIB_CC_IN_ROW(base, 109), \
    SYNTHLIB_CC_IN_ROW(base, 110), \
    SYNTHLIB_CC_IN_ROW(base, 111), \
    SYNTHLIB_CC_IN_ROW(base, 112), \
    SYNTHLIB_CC_IN_ROW(base, 113), \
    SYNTHLIB_CC_IN_ROW(base, 114), \
    SYNTHLIB_CC_IN_ROW(base, 115), \
    SYNTHLIB_CC_IN_ROW(base, 116), \
    SYNTHLIB_CC_IN_ROW(base, 117), \
    SYNTHLIB_CC_IN_ROW(base, 118), \
    SYNTHLIB_CC_IN_ROW(base, 119)

// notes §2: what a controller (or an NRPN) and its value move - written into ids and normalized, the count returned
typedef int (*tSynthLibCcTranslate)(void * inst, const double * values, int control, int value,
                                    uint32_t ids[SYNTHLIB_CC_IN_MAX_MOVES], double normalized[SYNTHLIB_CC_IN_MAX_MOVES]);

typedef struct {
    uint32_t             base;        // the parameter of controller 0
    uint32_t             receive;     // the Receive CCs switch, Off below 0.5
    tSynthLibCcTranslate translate;
    bool                 nrpn;        // notes §3: 99/98 select and 6 sends an NRPN
} tSynthLibCcIn;

typedef struct {
    int nrpnMsb, nrpnLsb;   // -1 until selected
} tSynthLibCcInState;

void synthlib_cc_in_reset(tSynthLibCcInState * state);

// notes §1: for a product's MIDI mapping, after its own controllers - every other one to its hidden parameter
bool synthlib_cc_in_mapping(const tSynthLibCcIn * in, int16_t control, uint32_t * idOut);

// notes §2: from a product's setParam, before anything else; true when id was a controller's, handled here. values
// is the product's own normalized array; set puts one parameter into the engine as setParam would.
bool synthlib_cc_in_set(const tSynthLibCcIn * in, tSynthLibCcInState * state, void * inst, double * values, uint32_t id,
                        double normalized, void (*set)(void * inst, uint32_t id, double normalized));

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_CC_IN_H__
