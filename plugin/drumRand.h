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

#ifndef DRUM_RAND_H
#define DRUM_RAND_H

#include <stdbool.h>
#include <stdint.h>

#include "drumSeq.h"

#define DRAND_UNDO    (32)

typedef enum {   // notes §1: what a track plays like
    eDrKick,
    eDrSnare,
    eDrClap,
    eDrRim,
    eDrTom,
    eDrClosedHat,
    eDrOpenHat,
    eDrCrash,
    eDrRide,
    eDrCowbell,
    eDrRoles
} eDrRole;

typedef struct {         // the RANDOMIZE dials, 0..100 each
    int      density;    // how many hits
    int      variation;  // how far from each drum's own places
    int      accents;
    int      soft;       // soft hits
    int      rolls;      // rolls and flams
    uint32_t targets;    // notes §6: a bit a track, then the total-accent row's at bit `tracks`
} tDrSettings;

typedef struct {
    uint8_t  step[DSEQ_TRACKS][DSEQ_STEPS];
    uint16_t accent;
    int      variation, group;
} tDrUndo;

typedef struct {
    uint32_t state;   // notes §2: our generator
    tDrUndo  undo[DRAND_UNDO];
    int      undoCount, group;
} tDrRand;

void drand_init(tDrRand * r, uint32_t seed);
// Each saves the variation first; roles one a track, top to bottom
void drand_generate(tDrRand * r, tDsPattern * p, int variation, int tracks, const eDrRole * roles, const tDrSettings * s);
void drand_modify(tDrRand * r, tDsPattern * p, int variation, int tracks, const eDrRole * roles, const tDrSettings * s);
void drand_save(tDrRand * r, const tDsPattern * p, int variation); // for an edit of another kind, undone by the same UNDO
void drand_group(tDrRand * r);                                     // notes §5: before a GEN or MOD over one or more variations
int drand_undo(tDrRand * r, tDsPattern * p);                       // the variation brought back, or -1

#endif // DRUM_RAND_H
