/*
 * SynthLib - offline checks of synthlibCcIn.c.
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

#include <stdio.h>
#include "synthlibCcIn.h"

enum { kReceive = 0, kCutoff, kMode, kBase, kCount = kBase + SYNTHLIB_CC_IN_COUNT };

static int    gFails, gEdited, gSet;
static double gValues[kCount];

void synthlib_plugin_param_edited(void * inst, uint32_t id, double normalized) {   // the wrapper's, stubbed
    (void)inst;
    (void)id;
    (void)normalized;
    gEdited++;
}

static void set(void * inst, uint32_t id, double normalized) {
    (void)inst;
    gValues[id] = normalized;
    gSet++;
}

// 74 is the cutoff; NRPN 0x0102 the mode
static int translate(void * inst, const double * values, int control, int value, uint32_t ids[], double normalized[]) {
    (void)inst;
    (void)values;

    if (control == 74) {
        ids[0]        = kCutoff;
        normalized[0] = value / 127.0;
        return 1;
    }

    if (control == SYNTHLIB_CC_IN_NRPN(0x0102)) {
        ids[0]        = kMode;
        normalized[0] = value / 127.0;
        return 1;
    }
    return 0;
}

static void check(const char * what, bool ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    gFails += ok ? 0 : 1;
}

static void send(const tSynthLibCcIn * in, tSynthLibCcInState * s, int control, int value) {
    check("a controller's parameter is handled", synthlib_cc_in_set(in, s, NULL, gValues, kBase + (uint32_t)control, value / 127.0, set));
}

int main(void) {
    tSynthLibCcIn      in = {kBase, kReceive, translate, true};
    tSynthLibCcInState s;
    uint32_t           id = 0;

    synthlib_cc_in_reset(&s);
    check("controller 74 maps to its own parameter", synthlib_cc_in_mapping(&in, 74, &id) && (id == kBase + 74));
    check("controller 120 does not map", !synthlib_cc_in_mapping(&in, 120, &id));
    check("another parameter is not handled", !synthlib_cc_in_set(&in, &s, NULL, gValues, kCutoff, 0.5, set));

    send(&in, &s, 74, 100);
    check("Off: nothing moves", (gSet == 0) && (gValues[kCutoff] == 0.0));
    gValues[kReceive] = 1.0;
    send(&in, &s, 74, 101);
    check("On: the cutoff moves", (gSet == 1) && (gEdited == 1) && (gValues[kCutoff] == 101 / 127.0));
    send(&in, &s, 74, 101);
    check("the same value again moves nothing", gSet == 1);
    send(&in, &s, 75, 3);
    check("an unknown controller moves nothing", gSet == 1);
    send(&in, &s, 99, 2);
    send(&in, &s, 98, 2);
    send(&in, &s, 6, 64);
    check("an NRPN reaches its parameter", (gSet == 2) && (gValues[kMode] == 64 / 127.0));
    printf(gFails ? "%d FAILED\n" : "ccInTest: all passed\n", gFails);
    return gFails != 0;
}
