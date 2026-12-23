/*
 * SynthLib - a drum machine's pattern randomizer: GEN, MOD and UNDO on the drums chosen.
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
// Notes: Docs/code-notes/drumRand.c.md - "// notes §k" refers there.

#include <math.h>
#include <string.h>

#include "drumRand.h"

typedef struct {          // notes §1
    float  w[DSEQ_STEPS]; // how much a hit belongs on each step of a bar
    float  perBar;        // hits in a bar at Density 50
    float  rolls;         // the share of hits Rolls/Flams 50 touches
    bool   divides;       // a roll divides the step; else a flam, now and then a double
    int8_t anchor[2];     // steps the drum keeps while Variation is low, -1 none
} tRole;

static const tRole  kRoles[eDrRoles] = {
    [eDrKick]      = {{ 1.0f,  0.0f, 0.1f, 0.05f,  0.5f, 0.0f, 0.15f,  0.1f,  0.8f,  0.0f,  0.3f,  0.1f, 0.45f, 0.0f, 0.25f, 0.15f}, 4.0f, 0.06f, false, { 0, -1}},
    [eDrSnare]     = {{ 0.0f,  0.0f, 0.0f, 0.05f,  1.0f, 0.0f,  0.0f, 0.12f,  0.0f, 0.05f,  0.0f, 0.08f,  1.0f, 0.0f, 0.15f,  0.2f}, 2.2f, 0.25f, false, { 4, 12}},
    [eDrClap]      = {{ 0.0f,  0.0f, 0.0f,  0.0f,  1.0f, 0.0f,  0.0f,  0.1f,  0.0f,  0.0f, 0.05f,  0.0f,  1.0f, 0.0f,  0.1f, 0.08f}, 2.0f,  0.2f, false, {-1, -1}},
    [eDrRim]       = {{0.05f,  0.1f, 0.2f,  0.5f,  0.1f, 0.2f,  0.5f, 0.15f, 0.05f,  0.3f, 0.15f,  0.5f,  0.1f, 0.2f,  0.4f, 0.15f}, 3.0f,  0.1f, false, {-1, -1}},
    [eDrTom]       = {{0.05f, 0.05f, 0.1f, 0.05f, 0.05f, 0.1f, 0.15f,  0.1f, 0.05f,  0.1f,  0.2f, 0.15f, 0.35f, 0.4f,  0.5f, 0.45f}, 2.0f,  0.3f, false, {-1, -1}},
    [eDrClosedHat] = {{ 1.0f,  0.3f, 0.9f,  0.3f,  1.0f, 0.3f,  0.9f,  0.3f,  1.0f,  0.3f,  0.9f,  0.3f,  1.0f, 0.3f,  0.9f,  0.3f}, 8.0f, 0.15f, true,  {-1, -1}},
    [eDrOpenHat]   = {{ 0.0f,  0.0f, 1.0f,  0.0f,  0.0f, 0.0f,  1.0f,  0.0f,  0.0f,  0.0f,  1.0f,  0.0f,  0.0f, 0.0f,  1.0f,  0.1f}, 2.5f, 0.05f, true,  {-1, -1}},
    [eDrCrash]     = {{ 1.0f,  0.0f, 0.0f,  0.0f,  0.0f, 0.0f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f, 0.0f,  0.0f, 0.05f}, 0.8f,  0.0f, false, {-1, -1}},
    [eDrRide]      = {{ 1.0f,  0.1f, 0.6f,  0.2f,  1.0f, 0.1f,  0.6f,  0.2f,  1.0f,  0.1f,  0.6f,  0.2f,  1.0f, 0.1f,  0.6f,  0.3f}, 6.0f,  0.1f, true,  {-1, -1}},
    [eDrCowbell]   = {{ 0.4f,  0.1f, 0.3f,  0.5f,  0.1f, 0.3f,  0.5f,  0.1f,  0.4f,  0.1f,  0.3f,  0.5f,  0.1f, 0.3f,  0.5f,  0.2f}, 3.0f, 0.08f, false, {-1, -1}},
};

static const double kAccentAt[4]     = {0.75, 0.1, 0.35, 0.15}; // notes §4: the total-accent row, by place in a beat

void drand_init(tDrRand * r, uint32_t seed) {
    memset(r, 0, sizeof(*r));
    r->state = (seed == 0u) ? 0x2545f491u : seed;
}

static double chance(tDrRand * r) {   // notes §2: xorshift32, 0 to 1
    uint32_t x = r->state;

    x       ^= x << 13;
    x       ^= x >> 17;
    x       ^= x << 5;
    r->state = x;
    return (x >> 8) / 16777216.0;
}

static bool roll(tDrRand * r, double p) {
    return chance(r) < p;
}

static void save(tDrRand * r, const tDsPattern * p, int v) {
    tDrUndo * u;

    if (r->undoCount == DRAND_UNDO) {
        memmove(&r->undo[0], &r->undo[1], sizeof(r->undo[0]) * (DRAND_UNDO - 1));
        r->undoCount--;
    }
    u            = &r->undo[r->undoCount++];
    memcpy(u->step, p->step[v], sizeof(u->step));
    u->accent    = p->accent[v];
    u->variation = v;
    u->group     = r->group;
}

void drand_save(tDrRand * r, const tDsPattern * p, int variation) {
    drand_group(r);
    save(r, p, variation);
}

void drand_group(tDrRand * r) {   // notes §5
    r->group++;
}

int drand_undo(tDrRand * r, tDsPattern * p) {
    const tDrUndo * u;

    if (r->undoCount == 0) {
        return -1;
    }

    do {   // the whole group, newest first
        u                       = &r->undo[--r->undoCount];
        memcpy(p->step[u->variation], u->step, sizeof(u->step));
        p->accent[u->variation] = u->accent;
    } while ((r->undoCount > 0) && (r->undo[r->undoCount - 1].group == u->group));

    return u->variation;
}

static bool targeted(const tDrSettings * s, int bit) {
    return (s->targets >> bit) & 1u;
}

static double hit_chance(const tDsPattern * p, int track, eDrRole role, const tDrSettings * s, int step) {   // notes §3
    const tRole * k   = &kRoles[role];
    int           len = 1 + p->last[track] % DSEQ_STEPS;
    double        var = s->variation / 100.0, sum = 0.0;

    for (int i = 0; i < len; i++) {
        sum += (1.0 - var) * k->w[i] + var * 0.5;
    }

    double        w   = (1.0 - var) * k->w[step] + var * 0.5;
    double        n   = k->perBar * 2.0 * s->density / 100.0 * len / DSEQ_STEPS;

    return (sum > 0.0) ? fmin(1.0, n * w / sum) : 0.0;
}

static bool anchored(const tDsPattern * p, int track, eDrRole role, const tDrSettings * s, int step) {
    const tRole * k = &kRoles[role];

    return (s->density >= 15) && (s->variation < 60) && (step <= p->last[track]) && ((step == k->anchor[0]) || (step == k->anchor[1]));
}

static uint8_t new_hit(tDrRand * r, const tDsPattern * p, int track, eDrRole role, const tDrSettings * s, int step) {   // notes §4
    const tRole * k  = &kRoles[role];
    uint8_t       st = eDsOn;

    if (!anchored(p, track, role, s, step) && roll(r, s->soft / 100.0 * (((step & 1) != 0) ? 1.0 : 0.35))) {
        st = eDsSoft;
    }

    if ((st == eDsOn) && roll(r, s->accents / 100.0 * 0.4 * k->w[step])) {
        st |= DS_ACCENT;
    }

    if (roll(r, fmin(0.9, s->rolls / 50.0 * k->rolls))) {
        if (k->divides) {
            double x = chance(r);

            st = ds_with_hits(st, (x < 0.5) ? 2 : ((x < 0.7) ? 3 : 4));
        } else if (roll(r, 0.65)) {
            st |= DS_FLAM;
        } else {
            st = ds_with_hits(st, 2);
        }
    }
    return st;
}

static void chokes(tDsPattern * p, int v, int tracks, const eDrRole * roles, const tDrSettings * s) {   // an open hat over a closed one
    for (int i = 0; i < tracks; i++) {
        for (int j = 0; (roles[i] == eDrOpenHat) && (j < tracks); j++) {
            for (int st = 0; (roles[j] == eDrClosedHat) && targeted(s, j) && (st < DSEQ_STEPS); st++) {
                if (ds_level(p->step[v][i][st]) != eDsOff) {
                    p->step[v][j][st] = 0;
                }
            }
        }
    }
}

static void accents(tDrRand * r, tDsPattern * p, int v, int tracks, const tDrSettings * s) {   // notes §4
    p->accent[v] = 0;

    for (int st = 0; st < DSEQ_STEPS; st++) {
        bool any = false;

        for (int i = 0; i < tracks; i++) {
            any = any || (ds_level(p->step[v][i][st]) != eDsOff);
        }

        if (any && roll(r, s->accents / 100.0 * kAccentAt[st & 3])) {
            p->accent[v] |= (uint16_t)(1u << st);
        }
    }
}

void drand_generate(tDrRand * r, tDsPattern * p, int v, int tracks, const eDrRole * roles, const tDrSettings * s) {   // notes §3
    save(r, p, v);

    for (int i = 0; i < tracks; i++) {
        if (!targeted(s, i)) {
            continue;
        }

        for (int st = 0; st < DSEQ_STEPS; st++) {
            bool on = anchored(p, i, roles[i], s, st) || roll(r, hit_chance(p, i, roles[i], s, st));

            p->step[v][i][st] = on ? new_hit(r, p, i, roles[i], s, st) : 0;
        }
    }

    chokes(p, v, tracks, roles, s);

    if (targeted(s, tracks)) {
        accents(r, p, v, tracks, s);
    }
}

void drand_modify(tDrRand * r, tDsPattern * p, int v, int tracks, const eDrRole * roles, const tDrSettings * s) {   // notes §5
    save(r, p, v);

    for (int i = 0; i < tracks; i++) {
        uint8_t * w   = p->step[v][i];
        int       len = 1 + p->last[i] % DSEQ_STEPS;

        if (!targeted(s, i)) {
            continue;
        }

        for (int st = 0; st < len; st++) {
            if (ds_level(w[st]) == eDsOff) {
                if (roll(r, 0.1 * hit_chance(p, i, roles[i], s, st))) {
                    w[st] = new_hit(r, p, i, roles[i], s, st);
                }
                continue;
            }

            if (anchored(p, i, roles[i], s, st)) {
                continue;
            }

            if (roll(r, 0.12)) {   // a step early or late, onto an empty one
                int to = st + (roll(r, 0.5) ? 1 : -1);

                if ((to >= 0) && (to < len) && (ds_level(w[to]) == eDsOff)) {
                    w[to] = w[st];
                    w[st] = 0;
                    st   += (to > st) ? 1 : 0;   // not moved twice
                }
            } else if (roll(r, 0.08)) {
                w[st] = 0;
            } else if (roll(r, 0.1)) {
                w[st] = (uint8_t)((w[st] & ~DS_LEVEL) | ((ds_level(w[st]) == eDsSoft) ? eDsOn : eDsSoft));
            } else if (roll(r, fmin(0.5, s->rolls / 50.0 * kRoles[roles[i]].rolls))) {   // a roll or flam, on or off
                if ((w[st] & DS_FLAM) || (ds_hits(w[st]) > 1)) {
                    w[st] = (uint8_t)(ds_with_hits(w[st], 1) & ~DS_FLAM);
                } else {
                    w[st] = kRoles[roles[i]].divides ? ds_with_hits(w[st], 2) : (uint8_t)(w[st] | DS_FLAM);
                }
            }
        }
    }

    chokes(p, v, tracks, roles, s);

    for (int st = 0; targeted(s, tracks) && (st < DSEQ_STEPS); st++) {
        if (roll(r, 0.08)) {
            p->accent[v] ^= (uint16_t)(1u << st);
        }
    }
}
