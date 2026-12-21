/*
 * SynthLib - a drum machine's step sequencer: the pattern, its timing on the host's clock, its saved forms.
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
// Notes: Docs/code-notes/drumSeq.c.md - "// notes §k" refers there.

#ifndef DRUM_SEQ_H
#define DRUM_SEQ_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "synthlibPlugin.h"

#define DSEQ_TRACKS        (16)   // at most; a product plays fewer
#define DSEQ_STEPS         (16)
#define DSEQ_VARIATIONS    (8)
#define DSEQ_EVENTS        (256)  // hits in one block at most

#define DSEQ_KEY_FIRST     (12)   // notes §6: keys 12-19 play variation A-H alone
#define DSEQ_KEY_START     (22)
#define DSEQ_KEY_STOP      (23)

// notes §2: a step is one byte - its level, its accent and flam, its sub-hits
#define DS_LEVEL           (3u)
#define DS_ACCENT          (4u)
#define DS_FLAM            (8u)
#define DS_HITS_SHIFT      (4)

enum {
    eDsOff,
    eDsSoft,
    eDsOn
};

enum {             // notes §3: a step's length
    eDsScale16,    // 1/16
    eDsScale32,    // 1/32
    eDsScale8T,    // 1/8 triplet
    eDsScale16T,   // 1/16 triplet
    eDsScales
};

typedef struct {                      // notes §2
    uint8_t  step[DSEQ_VARIATIONS][DSEQ_TRACKS][DSEQ_STEPS];
    uint16_t accent[DSEQ_VARIATIONS]; // the total-accent row
    uint8_t  last[DSEQ_TRACKS];       // the track's last step, 0..15
    uint8_t  scale[DSEQ_TRACKS];      // 0 the pattern's, else eDsScale + 1
    uint8_t  shuffle[DSEQ_TRACKS];    // 0 the pattern's, else 50..75 (%)
    uint8_t  chain;                   // the variations played in turn, a bit each; never 0
    uint8_t  spare[3];
} tDsPattern;

typedef struct {        // the SEQUENCER dials and the mutes, read each block
    int      scale;     // eDsScale
    double   shuffle;   // notes §4: 50 (straight) to 75 %
    double   flamMs;    // notes §5
    double   accent;    // 0..1
    uint16_t silent;    // tracks not played
} tDsKnobs;

typedef struct {
    uint32_t offset;   // the host sample in the block
    uint8_t  track, velocity;
} tDsEvent;

typedef struct {                               // the audio thread's
    tDsPattern  live;
    int         tracks;
    double      tempo;                         // the host's, the last it gave
    double      doneTo;                        // notes §7: hits up to here have played, quarters
    double      expect;                        // where the next block should start, quarters; NAN none
    double      freeAt;                        // the free clock's position, quarters
    bool        hostRan, free;                 // the host played last block; START runs it alone
    atomic_bool running;
    atomic_int  shownStep[DSEQ_TRACKS], shownVar[DSEQ_TRACKS];
} tDseq;

typedef struct {                // notes §8: the pattern between the editor and the audio thread
    tDseq           seq;
    tDsPattern      shown;      // the editor's and the saved state's, under lock
    pthread_mutex_t lock;
    atomic_bool     dirty;      // shown changed since live was taken from it
    atomic_int      command;    // notes §6: 1 start, 2 stop, 3 + v play variation v alone; its sample + 1 << 8
    uint8_t         chainSeen;
    tDsKnobs        knobs;      // the last block's, for a clip
} tDsPlug;

// ---- The pattern ------------------------------------------------------------------------------------------------

void dseq_clear(tDsPattern * p);

static inline int ds_level(uint8_t s) {
    return (int)(s & DS_LEVEL);
}

static inline int ds_hits(uint8_t s) {
    return 1 + ((s >> DS_HITS_SHIFT) & 3);
}

static inline uint8_t ds_with_hits(uint8_t s, int hits) {
    return (uint8_t)((s & ~(3u << DS_HITS_SHIFT)) | ((uint32_t)(hits - 1) << DS_HITS_SHIFT));
}

uint16_t dseq_silent(uint16_t mutes, uint16_t solos);                                                         // notes §9
int dseq_velocity(uint8_t step, bool totalAccent, double accent);                                             // notes §5
double dseq_step_quarters(int scale);                                                                         // notes §3
void dseq_write(const tDsPattern * p, FILE * f);                                                              // notes §10: a preset's lines
bool dseq_read_line(tDsPattern * p, const char * line);

// ---- Playing ----------------------------------------------------------------------------------------------------

void dseq_init(tDseq * q, int tracks);
// notes §7: one host block. events: what plays, by offset; their count is returned
int dseq_block(tDseq * q, const tSynthLibTransport * tr, bool sync, const tDsKnobs * k, int command, uint32_t frames, double rate, tDsEvent * events, int max);

// ---- In a plug-in - notes §8 ------------------------------------------------------------------------------------

void dsq_init(tDsPlug * p, int tracks);
void dsq_free(tDsPlug * p);
int dsq_block(tDsPlug * p, const tSynthLibTransport * tr, bool sync, const tDsKnobs * k, uint32_t frames, double rate, tDsEvent * events, int max);
bool dsq_key(tDsPlug * p, uint8_t key, uint32_t offset);   // notes §6: true if the key is the sequencer's
tDsPattern * dsq_lock(tDsPlug * p);
void dsq_unlock(tDsPlug * p, bool changed);
void dsq_play(tDsPlug * p, bool start);
size_t dsq_get_state(tDsPlug * p, void * out, size_t len);                              // notes §11
void dsq_set_state(tDsPlug * p, const void * data, size_t len);
bool dsq_midi(tDsPlug * p, const uint8_t * keys, const char * path, const char * name); // notes §12: the pattern as a clip

#endif // DRUM_SEQ_H
