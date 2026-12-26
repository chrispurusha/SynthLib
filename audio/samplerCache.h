/*
 * SynthLib - a sampler's resampled and stretched copies.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If
 * not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/samplerCache.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_SAMPLER_CACHE_H__
#define __SYNTHLIB_SAMPLER_CACHE_H__

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include "samplerSample.h"

#define SAMPLER_CACHE_ENTRIES     (24)
#define SAMPLER_CACHE_REQUESTS    (32)

// What a copy is of: one load of a sample, its direction, the playback step it was resampled for (the file's rate
// over the host's, times the pitch), and - stretch not 1 - how far it is stretched, keeping its first protect seconds
typedef struct {
    uint32_t serial;
    bool     reverse;
    double   step;
    double   hostRate;
    double   stretch;   // 1: resampled only
    double   protect;   // seconds of the original; 0 unless stretched
    int      material;  // tSynthLibMaterial; 0 unless stretched
} tSamplerCacheKey;

// notes §7: how the copy is laid out - source frames [0, protectIn) resampled into [0, protectOut), the rest
// stretched into [protectOut, frames)
typedef struct {
    uint32_t frames;
    uint32_t protectIn, protectOut;
    uint32_t regionIn, regionOut;
    double   step;
} tSamplerCopyPlan;

// notes §6: only - no other pitch is wanted (Key Track off): every other copy goes
typedef struct {
    tSamplerCacheKey key;
    bool             only;
} tSamplerCacheRequest;

// notes §2: state >= 0 is ready, with that many voices reading it; -1 is free or being built
typedef struct {
    _Atomic int32_t  state;
    _Atomic uint64_t lastUsed;
    tSamplerCacheKey key;          // these are written only while state is -1
    float *          data[2];      // data[1] == data[0] for mono
    tSamplerCopyPlan plan;
    uint32_t         frames;
    size_t           bytes;
} tSamplerCacheEntry;

// notes §3: how the worker reaches the sample - borrow returns it only if it is still the one with that serial,
// and keeps it from being freed until give_back
typedef struct {
    const tSamplerSample * (*borrow)(void * user, uint32_t serial);
    void (*give_back)(void * user, const tSamplerSample * sample);
} tSamplerCacheSource;

typedef struct {
    tSamplerCacheEntry   entry[SAMPLER_CACHE_ENTRIES];
    tSamplerCacheRequest request[SAMPLER_CACHE_REQUESTS];    // single producer (the audio thread), single consumer (the worker)
    _Atomic uint32_t     head, tail;
    _Atomic uint64_t     clock;
    tSamplerCacheSource  source;
    void *               user;
    size_t               budget;                   // bytes, all entries together
    pthread_t            thread;
    pthread_mutex_t      lock;
    pthread_mutex_t      building;                 // notes §9: one builder at a time - the worker, or an offline note
    pthread_cond_t       wake;
    _Atomic bool         quit;
    bool                 running;
} tSamplerCache;

bool sampler_cache_init(tSamplerCache * c, tSamplerCacheSource source, void * user); // starts the worker
void sampler_cache_destroy(tSamplerCache * c);                                       // stops it; no voice may still hold an entry

// Audio thread. acquire returns a ready copy (held until release) or NULL; request asks the worker for one.
const tSamplerCacheEntry * sampler_cache_acquire(tSamplerCache * c, tSamplerCacheKey key);
const tSamplerCacheEntry * sampler_cache_acquire_similar(tSamplerCache * c, tSamplerCacheKey key);   // notes §8: stretched, any amount
void sampler_cache_release(const tSamplerCacheEntry * e);
void sampler_cache_request(tSamplerCache * c, tSamplerCacheKey key, bool only);

// notes §9: offline only - builds the copy on the calling thread, waiting for the worker if it is building, and
// returns it held (or NULL if it cannot be made). Never in real time: it takes as long as the build.
const tSamplerCacheEntry * sampler_cache_build_now(tSamplerCache * c, tSamplerCacheKey key);

// notes §4: what the copy holds - the step's resampling of the sample, read forwards or backwards. Frame n is
// played position n x step; the copy runs on through the filter's ring after the last frame.
uint32_t sampler_cache_length(const tSamplerSample * s, double step);
void sampler_cache_render(const tSamplerSample * s, bool reverse, double step, float * left, float * right, uint32_t frames);

tSamplerCopyPlan sampler_cache_plan(const tSamplerSample * s, tSamplerCacheKey key);
double sampler_cache_position(const tSamplerCacheEntry * e, uint32_t sourceFrame);   // a source frame (as played), in the copy
double sampler_cache_source_frame(const tSamplerCacheEntry * e, double position);    // the other way: a copy's frame, as a source frame

#endif // __SYNTHLIB_SAMPLER_CACHE_H__
