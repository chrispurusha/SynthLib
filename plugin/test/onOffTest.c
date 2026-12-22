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
// synthlibOnOff.h: a bypass that fades and stops the plug-in, the input lined up with the latency, and a pause that
// comes back without a click - but never in a bounce, nor over a clean start.

#include <stdio.h>

#include "synthlibOnOff.h"

#define RATE     (48000.0)
#define BLOCK    (64)

static int gFailed;

static void check(bool ok, const char * what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    gFailed += ok ? 0 : 1;
}

typedef struct {
    tSynthLibOnOff t;
    double         now, position;
    uint32_t       latency;
    uint64_t       at;       // samples of input so far
    int            ran, ended;
    float          given;        // how much of the input the plug-in got, at the block's start
    float          last, step;   // the biggest change between two samples
    float          out[BLOCK];
} tRig;

// the input is a ramp, so a sample says when it went in; the plug-in puts out level
static void block(tRig * r, bool bypassed, bool offline, bool placed, float level, bool inPlace) {
    float                in[BLOCK];
    float *              outs[1] = {inPlace ? in : r->out};
    const float *        ins[1]  = {in};

    for (int i = 0; i < BLOCK; i++) {
        in[i] = (float)(r->at + (uint64_t)i) * 1e-6f;
    }

    (void)synthlib_on_off_called(&r->t, r->now, BLOCK, offline, placed, r->position);
    bool                 runs    = synthlib_on_off_runs(&r->t, bypassed, ins, 1, BLOCK);

    const float * const * given = synthlib_on_off_input(&r->t, bypassed, ins, 1, BLOCK);

    r->given = given[0][0] / ins[0][0];

    for (int i = 0; runs && (i < BLOCK); i++) {
        outs[0][i] = level;
    }

    r->ran   += runs ? 1 : 0;
    r->ended += synthlib_on_off_apply(&r->t, bypassed, runs, outs, 1, 1, BLOCK, r->latency) ? 1 : 0;

    if (inPlace) {
        memcpy(r->out, in, sizeof(in));
    }

    for (int i = 0; i < BLOCK; i++) {
        r->step = fmaxf(r->step, fabsf(r->out[i] - r->last));
        r->last = r->out[i];
    }

    r->at       += BLOCK;
    r->now      += BLOCK / RATE;
    r->position += BLOCK;
}

int main(void) {
    tRig a = {.latency = 100};

    // ---- bypass
    synthlib_on_off_prepare(&a.t, RATE, 1, 100, BLOCK);
    block(&a, false, false, false, 0.5f, false);
    check(a.out[0] == 0.5f, "the first block is not faded");
    a.step = 0.0f;

    block(&a, true, false, false, 0.5f, false);
    block(&a, true, false, false, 0.5f, true);
    check((a.given < 0.9f) && (a.given > 0.8f), "fading out, its input falls too");

    for (int i = 0; i < 18; i++) {
        block(&a, true, false, false, 0.5f, i & 1);
    }

    check((a.ran > 5) && (a.ran < 12) && (a.ended == 1), "bypassed: fades, says so once, then is not run");
    check(a.step < 0.002f, "with no step");
    check(fabsf(a.out[BLOCK - 1] - ((float)(a.at - 1 - 100) * 1e-6f)) < 1e-7f, "the input comes through, as late as the plug-in says");
    a.step = 0.0f;
    block(&a, false, false, false, 0.5f, false);
    check(a.given < 0.01f, "coming back, its input rises from nothing too");

    for (int i = 0; i < 20; i++) {
        block(&a, false, false, false, 0.5f, false);
    }

    check(a.given == 1.0f, "and is then the host's own");

    check((a.step < 0.002f) && (a.out[BLOCK - 1] == 0.5f), "and back, with no step, to exactly its own output");

    // ---- a project saved bypassed
    tRig b = {0};

    synthlib_on_off_prepare(&b.t, RATE, 0, 0, BLOCK);
    block(&b, true, false, false, 0.5f, false);
    check((b.ran == 0) && (b.out[0] == 0.0f), "opened bypassed: never run, silent");

    // ---- pauses
    tRig p = {0};

    synthlib_on_off_prepare(&p.t, RATE, 0, 0, BLOCK);
    block(&p, false, false, false, 0.5f, false);
    p.now += 1.0;
    block(&p, false, false, false, 0.5f, false);
    check((p.out[0] == 0.0f) && (p.out[BLOCK - 1] < 0.1f), "after a pause: from nothing");

    for (int i = 0; i < 10; i++) {
        block(&p, false, false, false, 0.5f, false);
    }

    check(p.out[0] == 0.5f, "and then as it was");
    p.now += 1.0;
    block(&p, false, true, false, 0.5f, false);
    check(p.out[0] == 0.5f, "not in a bounce");
    block(&p, false, false, true, 0.5f, false);
    p.now += 1.0;
    block(&p, false, false, true, 0.5f, false);
    check(p.out[0] == 0.5f, "not when the timeline ran on without a gap");
    p.now += 1.0;
    p.position += 48000.0;
    block(&p, false, false, true, 0.5f, false);
    check(p.out[0] == 0.0f, "but when it moved");

    for (int i = 0; i < 10; i++) {
        block(&p, false, false, false, 0.0f, false);
    }

    p.now += 1.0;
    block(&p, false, false, false, 0.0f, false);
    block(&p, false, false, false, 0.5f, false);
    check(p.out[0] == 0.5f, "a clean start is left alone");

    // ---- never prepared
    tRig n = {0};

    block(&n, false, false, false, 0.5f, false);
    check(n.out[0] == 0.5f, "a host that never activated it");

    synthlib_on_off_free(&a.t);
    synthlib_on_off_free(&b.t);
    synthlib_on_off_free(&p.t);
    return (gFailed == 0) ? 0 : 1;
}
