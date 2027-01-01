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

#ifndef DRUM_SEQ_GRID_H
#define DRUM_SEQ_GRID_H

#include "synthlibTypes.h"
#include "drumSeq.h"
#include "drumRand.h"

typedef struct {
    const char *const * names;       // the tracks', top to bottom
    int                 tracks;
    double              width;       // the canvas's
    double              height;
    uint32_t            page;        // the SEQ tab's index: drawn and pressed only there
    const eDrRole *     roles;       // the randomizer's, a track each
    uint32_t            randParam;   // notes §2: Density, Variation, Accents, Soft, Rolls and Targets, in that order from here
    uint32_t            muteParam;   // notes §3: a mute a track from here, then a solo a track
    const uint8_t *     keys;        // notes §4: each track's note in a clip
    const char *        product;     // and the clip's folder and first word
    tDsPlug * (*plug)(void * inst);
    tDrRand * (*rand)(void * inst);
} tDsGrid;

void dsg_draw(const tDsGrid * grid, void * inst);                                    // notes §1: a panel's drawAfter
bool dsg_press(const tDsGrid * grid, void * inst, tCoord at);                        // its press; false: not the grid's
bool dsg_release(const tDsGrid * grid, void * inst, const void * held, tCoord at);   // notes §7: its buttons act here
bool dsg_context(const tDsGrid * grid, void * inst, tCoord at);                      // notes §6: the panel's contextPress
// notes §4: the panel's dragOut - from DRAG MIDI, the pattern as a clip named after `name`
const char * dsg_help(int topic);                                                    // notes §9: 0 the sequencer, 1 editing a pattern, 2 the randomizer
bool dsg_drag(const tDsGrid * grid, void * inst, tCoord at, const char * name, char * path, size_t len);

// notes §11: a drawn front panel's keys, on the variation the SEQ tab edits; track -1 is the total accent
int dsg_variation(void);
void dsg_edit_variation(tDsPlug * plug, int variation);                              // plays it too where one plays alone
uint8_t dsg_step(tDsPlug * plug, int track, int step);                               // its eDsOff, eDsSoft or eDsOn
void dsg_set_step(tDsPlug * plug, int track, int step, uint8_t level);
void dsg_clear(tDsPlug * plug, tDrRand * rand, int track);                           // -2 for all of it; UNDO brings it back
int dsg_last_step(tDsPlug * plug);                                                   // the longest track's
void dsg_set_last_step(tDsPlug * plug, int step);                                    // every track's
uint8_t dsg_chain(tDsPlug * plug);
void dsg_set_chain(tDsPlug * plug, uint8_t chain);

// For the product's tooltip table: the tab's own controls
/* *INDENT-OFF* */
#define DSG_HELP \
    {"SEQUENCER", "Sync", "On starts and stops the pattern with the host. Off leaves it to START, in the host's tempo."}, \
    {"SEQUENCER", "Shuffle", "Delays every other step. 50% is straight, 67% a triplet swing, 75% the hardest shuffle."}, \
    {"SEQUENCER", "Flam", "How far apart the two strokes of a flam are: close together it is one thick hit, further apart two."}, \
    {"SEQUENCER", "Accent", "How much louder the accented steps are. At zero they are no louder than the others."}, \
    {"RANDOMIZE", "Density", "How many hits a random pattern has in each bar."}, \
    {"RANDOMIZE", "Variation", "How far a random pattern strays from each drum's usual places. At zero it keeps to them, at the top hits can fall anywhere."}, \
    {"RANDOMIZE", "Accents", "How many of the steps in a random pattern are accented."}, \
    {"RANDOMIZE", "Soft", "How many of the hits in a random pattern are soft ones, mostly off the beat."}, \
    {"RANDOMIZE", "Rolls", "How often a hit in a random pattern becomes a quick roll on the hats and cymbals, or a flam on the other drums."}
/* *INDENT-ON* */

#endif // DRUM_SEQ_GRID_H
