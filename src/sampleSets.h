/*
 * SynthLib - sample sets: a drum's hits rendered ahead on a worker thread, held in memory, played at random.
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
// Notes: Docs/code-notes/sampleSets.c.md - "// notes §k" refers there.

#ifndef SYNTHLIB_SAMPLE_SETS_H
#define SYNTHLIB_SAMPLE_SETS_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SSET_VARIANTS    (16)

typedef struct tSset tSset;

typedef struct {                // notes §2: one hit taken from a set
    const float * data;
    int           length;
    void *        set;          // hand it back to sset_release() when the hit ends
} tSsetHit;

typedef uint32_t (*tSsetSig)(void * ctx, int voice);                                                                       // worker: the voice's settings as they are now
typedef int (*tSsetRender)(void * ctx, int voice, int alt, int velocity, float * out, int max, uint32_t * sig);            // worker: one hit, its length; *sig the settings it was rendered with

tSset * sset_create(int voices, int variants, int maxLength, size_t budget, tSsetSig sig, tSsetRender render, void * ctx); // not on the audio thread
void sset_free(tSset * p);                                                                                                 // not on the audio thread
void sset_enable(tSset * p, bool on);                                                                                      // any thread
bool sset_enabled(const tSset * p);

// notes §8: for a machine too slow to play the voice itself. Both before the audio starts
void sset_nearest(tSset * p, bool on);                         // a hit with no set yet takes the nearest one there is
void sset_ask(tSset * p, int voice, int alt, int velocity);    // a set to have ready

// the audio thread
void sset_block(tSset * p, bool inside);                                                                             // notes §3: around every render
bool sset_take(tSset * p, int voice, int alt, int velocity, uint32_t sig, int avoid, tSsetHit * hit, int * variant); // notes §2: false asks for the set
void sset_release(tSset * p, void * set);

// notes §6: what a voice's circuit was given, written where it is given and read by the worker
#define SSET_ROW    (16)

typedef struct {
    atomic_uint seq;            // odd while it changes
    uint32_t    set, sig;       // the caller's bits for what was given; their signature
    double      v[SSET_ROW];
} tSsetRow;

void sset_row_put(tSsetRow * r, int at, const double * x, int n, uint32_t set);   // the one thread that sets the circuit up
bool sset_row_read(tSsetRow * r, uint32_t * set, uint32_t * sig, double * v);     // the worker: a whole row or none
uint32_t sset_row_sig(tSsetRow * r);                                              // the worker: 0 if it could not read

// notes §7: a sound playing from a set, and the one it cut
typedef struct {
    const float * data;
    void *        set;
    int           length, pos;
    float         gain, fade;
} tSsetPlay;

typedef struct {
    tSsetPlay play[2];
    int8_t    last;              // the render played last
} tSsetSound;

bool sset_sound_start(tSset * p, tSsetSound * s, int voice, int alt, int velocity, uint32_t sig, float cutFade); // the audio thread; false: play the circuit
float sset_sound_step(tSset * p, tSsetSound * s, bool * more);                                                   // one sample; *more while it sounds
void sset_sound_fade(tSsetSound * s, float fade);                                                                // from now, each sample times this
void sset_sound_cut(tSset * p, tSsetSound * s);                                                                  // silent at once

size_t sset_bytes(const tSset * p);                                                                              // what the sets hold now
int sset_ready(const tSset * p);                                                                                 // the sets ready now

#endif
