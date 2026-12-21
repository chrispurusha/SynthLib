/*
 * SynthLib - a randomizer for a mono step sequencer's pattern: GEN, MODIFY and a deep UNDO.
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
// Notes: Docs/code-notes/monoRand.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "monoRand.h"

#define MODIFY_SHARE      (0.3)    // notes §3: of the steps MODIFY touches
#define MODIFY_FLIP       (0.25)   // notes §3: of those, the share whose gate it flips
#define ROOT_PULL         (0.35)   // notes §2: at Spread 0 this much more often on the root
#define SPREAD_DEGREES    (7.0)    // notes §2: scale degrees either side of the root at Spread full

// ---- The generator - notes §1 -----------------------------------------------------------------------------------

static uint64_t next64(tMrandRng * g) {   // SplitMix64
    uint64_t z = (g->state += 0x9E3779B97F4A7C15ull);

    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static double unit(tMrandRng * g) {   // [0, 1)
    return (double)(next64(g) >> 11) * (1.0 / 9007199254740992.0);
}

static int below(tMrandRng * g, int n) {   // 0..n-1
    return (n <= 1) ? 0 : (int)(unit(g) * n);
}

void mrand_init(tMrand * r, uint64_t seed) {
    memset(r, 0, sizeof(*r));
    r->rng.state = seed;
}

void mrand_settings(tMrandSettings * s, const double * values, uint32_t first) {
    const double * v = values + first;

    s->root      = (int)lround(v[eMrandRoot] * 127.0);
    s->low       = (int)lround(v[eMrandLow] * 127.0);
    s->high      = (int)lround(v[eMrandHigh] * 127.0);
    s->density   = v[eMrandDensity];
    s->accent    = v[eMrandAccent];
    s->slide     = v[eMrandSlide];
    s->tie       = v[eMrandTie];
    s->octave    = v[eMrandOctave];
    s->spread    = v[eMrandSpread];
    s->usePitch  = v[eMrandUsePitch] >= 0.5;
    s->useGate   = v[eMrandUseGate] >= 0.5;
    s->useAccent = v[eMrandUseAccent] >= 0.5;
    s->useSlide  = v[eMrandUseSlide] >= 0.5;
    s->scale     = 0;

    for (int n = 0; n < 12; n++) {
        s->scale |= (uint16_t)((v[eMrandScale0 + n] >= 0.5) << n);
    }
}

// ---- The notes allowed - notes §2 -------------------------------------------------------------------------------

typedef struct {
    uint8_t note[128];
    int     count;
    int     rootAt;   // the one nearest the root
    int     low, high;
} tNotes;

static void allowed(tNotes * a, const tMrandSettings * s) {
    int lo = (s->low < s->high) ? s->low : s->high, hi = (s->low < s->high) ? s->high : s->low, best = 1 << 30;

    a->count  = 0;
    a->rootAt = 0;
    a->low    = (lo < 0) ? 0 : lo;
    a->high   = (hi > 127) ? 127 : hi;

    for (int n = a->low; n <= a->high; n++) {
        if ((s->scale >> (n % 12)) & 1u) {
            a->note[a->count++] = (uint8_t)n;
        }
    }

    if (a->count == 0) {   // nothing lit in the range: the root alone
        a->note[a->count++] = (uint8_t)((s->root < a->low) ? a->low : ((s->root > a->high) ? a->high : s->root));
    }

    for (int i = 0; i < a->count; i++) {
        int d = abs(a->note[i] - s->root);

        if (d < best) {
            best      = d;
            a->rootAt = i;
        }
    }
}

static int nearest(const tNotes * a, int note) {
    int at = 0, best = 1 << 30;

    for (int i = 0; i < a->count; i++) {
        if (abs(a->note[i] - note) < best) {
            best = abs(a->note[i] - note);
            at   = i;
        }
    }

    return at;
}

static int octave_jump(tMrandRng * g, const tNotes * a, const tMrandSettings * s, int note) {   // notes §2
    int by;

    if (unit(g) >= s->octave) {
        return note;
    }
    by = (unit(g) < 0.5) ? 12 : -12;

    if ((note + by >= a->low) && (note + by <= a->high)) {
        return note + by;
    }
    return ((note - by >= a->low) && (note - by <= a->high)) ? note - by : note;
}

static int pick_note(tMrandRng * g, const tNotes * a, const tMrandSettings * s) {   // notes §2
    int w  = (int)lround(s->spread * SPREAD_DEGREES);
    int at = a->rootAt;

    if ((w > 0) && (unit(g) >= ROOT_PULL * (1.0 - s->spread))) {
        at += below(g, 2 * w + 1) - w;
        at  = (at < 0) ? 0 : ((at >= a->count) ? a->count - 1 : at);
    }
    return octave_jump(g, a, s, a->note[at]);
}

// ---- GEN and MODIFY - notes §2, §3, §4 --------------------------------------------------------------------------

static void push_undo(tMrand * r, const tMseqPattern * p, uint8_t mask) {
    r->undoTop                 = (r->undoTop + 1) % MRAND_UNDO_DEPTH;
    r->undo[r->undoTop].before = *p;
    r->undo[r->undoTop].mask   = mask;
    r->undoCount              += (r->undoCount < MRAND_UNDO_DEPTH) ? 1 : 0;
}

static void range(int v, int * lo, int * hi) {
    if (*lo < 0) {
        *lo = v * MSEQ_STEPS;
        *hi = *lo + MSEQ_STEPS - 1;
    }
    *hi = (*hi < *lo) ? *lo : ((*hi >= MSEQ_VARIATIONS * MSEQ_STEPS) ? MSEQ_VARIATIONS * MSEQ_STEPS - 1 : *hi);
}

static uint8_t mask_of(int lo, int hi) {
    uint8_t m = 0;

    for (int v = lo / MSEQ_STEPS; v <= hi / MSEQ_STEPS; v++) {
        m |= (uint8_t)(1u << v);
    }

    return m;
}

void mrand_generate(tMrand * r, tMseqPattern * p, const tMrandSettings * s, int v, int lo, int hi) {   // notes §2
    tNotes a;

    range(v, &lo, &hi);
    allowed(&a, s);
    push_undo(r, p, mask_of(lo, hi));

    for (int at = lo; at <= hi; at++) {
        tMseqVar *  var   = &p->var[at / MSEQ_STEPS];
        int         i     = at % MSEQ_STEPS;
        tMseqStep * st    = &var->step[i];
        bool        prior = (i > 0) && (var->step[i - 1].gate != eMseqRest);

        if (s->useGate) {
            bool on = (i == 0) ? (s->density > 0.0) : (unit(&r->rng) < s->density);

            st->gate = !on ? eMseqRest : ((prior && (unit(&r->rng) < s->tie)) ? eMseqTie : eMseqNote);
        }

        if (s->usePitch) {
            st->note = (uint8_t)((st->gate == eMseqTie) && (i > 0) ? var->step[i - 1].note : pick_note(&r->rng, &a, s));
        }

        if (s->useAccent) {
            st->accent = (st->gate != eMseqRest) && (unit(&r->rng) < s->accent);
        }

        if (s->useSlide) {
            st->slide = (st->gate != eMseqRest) && (unit(&r->rng) < s->slide);
        }
    }
}

void mrand_modify(tMrand * r, tMseqPattern * p, const tMrandSettings * s, int v, int lo, int hi) {   // notes §3
    tNotes a;

    range(v, &lo, &hi);
    allowed(&a, s);
    push_undo(r, p, mask_of(lo, hi));

    for (int at = lo; at <= hi; at++) {
        tMseqStep * st = &p->var[at / MSEQ_STEPS].step[at % MSEQ_STEPS];

        if (unit(&r->rng) >= MODIFY_SHARE) {
            continue;
        }

        if (s->useGate && (st->gate != eMseqTie) && (unit(&r->rng) < MODIFY_FLIP)) {
            st->gate = (st->gate == eMseqRest) ? eMseqNote : eMseqRest;
        }

        if (s->usePitch && (st->gate == eMseqNote)) {   // a scale step up or down, or an octave
            int k = nearest(&a, st->note) + ((unit(&r->rng) < 0.5) ? -1 : 1);

            k        = (k < 0) ? 1 : ((k >= a.count) ? a.count - 2 : k);
            k        = (k < 0) ? 0 : k;
            st->note = (uint8_t)octave_jump(&r->rng, &a, s, a.note[k]);
        }

        if (s->useAccent) {
            st->accent = (st->gate != eMseqRest) && (unit(&r->rng) < s->accent);
        }

        if (s->useSlide) {
            st->slide = (st->gate != eMseqRest) && (unit(&r->rng) < s->slide);
        }
    }
}

bool mrand_undo(tMrand * r, tMseqPattern * p) {   // notes §4
    tMrandUndo * u;

    if (r->undoCount == 0) {
        return false;
    }
    u          = &r->undo[r->undoTop];

    for (int v = 0; v < MSEQ_VARIATIONS; v++) {
        if ((u->mask >> v) & 1u) {
            p->var[v] = u->before.var[v];
        }
    }

    r->undoTop = (r->undoTop + MRAND_UNDO_DEPTH - 1) % MRAND_UNDO_DEPTH;
    r->undoCount--;
    return true;
}

// ---- The parameters - notes §1 ----------------------------------------------------------------------------------

void mrand_note_name(int note, char * out, size_t len) {
    static const char *const names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

    note = (note < 0) ? 0 : ((note > 127) ? 127 : note);
    snprintf(out, len, "%s%d", names[note % 12], note / 12 - 2);
}

bool mrand_param_text(int which, double n, char * out, size_t len) {
    if ((which == eMrandRoot) || (which == eMrandLow) || (which == eMrandHigh)) {
        mrand_note_name((int)lround(n * 127.0), out, len);
        return true;
    }

    if ((which >= eMrandDensity) && (which <= eMrandSpread)) {
        snprintf(out, len, "%.0f %%", n * 100.0);
        return true;
    }

    if ((which >= eMrandUsePitch) && (which < eMrandParams)) {
        snprintf(out, len, "%s", (n >= 0.5) ? "On" : "Off");
        return true;
    }
    return false;
}

// ---- Scales - notes §5 ------------------------------------------------------------------------------------------

static const struct {
    const char * name;
    uint16_t     steps;   // from the root, bit 0 the root
} kScales[MRAND_SCALES] = {
    {"Chromatic",    0x0FFF},
    {"Major",        0x0AB5},    // 0 2 4 5 7 9 11
    {"Minor",        0x05AD},    // 0 2 3 5 7 8 10
    {"Dorian",       0x06AD},    // 0 2 3 5 7 9 10
    {"Phrygian",     0x05AB},    // 0 1 3 5 7 8 10
    {"Mixolydian",   0x06B5},    // 0 2 4 5 7 9 10
    {"Harmonic Min", 0x09AD},    // 0 2 3 5 7 8 11
    {"Minor Penta",  0x04A9},    // 0 3 5 7 10
    {"Major Penta",  0x0295},    // 0 2 4 7 9
    {"Blues",        0x04E9},    // 0 3 5 6 7 10
};

const char * mrand_scale_name(int scale) {
    return ((scale >= 0) && (scale < MRAND_SCALES)) ? kScales[scale].name : "";
}

uint16_t mrand_scale_mask(int scale, int root) {
    uint16_t steps = kScales[((scale >= 0) && (scale < MRAND_SCALES)) ? scale : 0].steps;
    int      pc    = ((root % 12) + 12) % 12;

    return (uint16_t)(((steps << pc) | (steps >> (12 - pc))) & 0x0FFF);
}
