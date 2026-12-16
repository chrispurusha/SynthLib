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

#include <math.h>
#include "synthlibCcIn.h"

void synthlib_cc_in_reset(tSynthLibCcInState * state) {
    state->nrpnMsb = -1;
    state->nrpnLsb = -1;
}

bool synthlib_cc_in_mapping(const tSynthLibCcIn * in, int16_t control, uint32_t * idOut) {
    if ((in == NULL) || (control < 0) || (control >= SYNTHLIB_CC_IN_COUNT)) {
        return false;
    }
    *idOut = in->base + (uint32_t)control;
    return true;
}

bool synthlib_cc_in_set(const tSynthLibCcIn * in, tSynthLibCcInState * state, void * inst, double * values, uint32_t id,
                        double normalized, void (*set)(void * inst, uint32_t id, double normalized)) {
    uint32_t ids[SYNTHLIB_CC_IN_MAX_MOVES];
    double   moves[SYNTHLIB_CC_IN_MAX_MOVES];

    if ((id < in->base) || (id >= (in->base + SYNTHLIB_CC_IN_COUNT))) {
        return false;
    }
    int  control = (int)(id - in->base);
    int  value   = (int)lround(normalized * 127.0);
    bool changed = normalized != values[id];   // notes §2: a host sending its values again moves nothing

    values[id] = normalized;

    if (!changed || (values[in->receive] < 0.5)) {
        return true;
    }

    if (in->nrpn && (control == 99)) {   // notes §3
        state->nrpnMsb = value;
        return true;
    }

    if (in->nrpn && (control == 98)) {
        state->nrpnLsb = value;
        return true;
    }

    if (in->nrpn && (control == 6) && (state->nrpnMsb >= 0) && (state->nrpnLsb >= 0)) {
        control = SYNTHLIB_CC_IN_NRPN((state->nrpnMsb << 7) | state->nrpnLsb);
    }
    int count = in->translate(inst, values, control, value, ids, moves);

    for (int i = 0; i < count; i++) {
        if (moves[i] != values[ids[i]]) {
            set(inst, ids[i], moves[i]);
            synthlib_plugin_param_edited(inst, ids[i], moves[i]);
        }
    }

    return true;
}
