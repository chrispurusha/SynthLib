/*
 * SynthLib - a sampler's sample, read from a file.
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
// Notes: Docs/code-notes/samplerSample.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_SAMPLER_SAMPLE_H__
#define __SYNTHLIB_SAMPLER_SAMPLE_H__

#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SAMPLER_TAKES    (24)

// A whole sample in memory, one float array per channel (mono or stereo)
typedef struct tSamplerSample {
    uint32_t                      serial;   // unique to this load: what a cached copy is keyed by, never reused
    uint32_t                      frames;
    uint32_t                      channels; // 1 or 2
    double                        rate;     // the file's own sample rate
    float *                       data[2];  // data[1] == data[0] for mono
    float                         peak;     // notes §7: the largest sample, either channel - what Normalise works from
    char                          path[2048];
    bool                          made;     // set by the plug-in for one it made (sampler_sample_adopt), not read from a file
    // notes §9: the same sound at other velocities, or struck again, each freed with the sample it belongs to
    const struct tSamplerSample * of;       // that sample; NULL for a sample of its own
    _Atomic(struct tSamplerSample *) take[SAMPLER_TAKES];
} tSamplerSample;

// notes §1: WAV (PCM 8/16/24/32, float 32/64, extensible) and AIFF/AIFC (PCM, sowt, fl32/fl64).
// NULL on failure, with why in error.
tSamplerSample * sampler_sample_load(const char * path, char * error, size_t errorLength);
void sampler_sample_free(tSamplerSample * sample);
// notes §8: a mono sample that takes over data (malloc'd); NULL, with data freed, when out of memory
tSamplerSample * sampler_sample_adopt(float * data, uint32_t frames, double rate);
void sampler_sample_give_take(tSamplerSample * sample, uint32_t at, tSamplerSample * take);   // notes §9: any thread, once a place

// notes §7: Normalise's gain - amount 0..1 of the gain that brings the peak to full scale, never past it
static inline double sampler_normalise_gain(const tSamplerSample * s, double amount) {
    double most = ((s != NULL) && (s->peak > 0.0f)) ? fmax(0.0, -20.0 * log10((double)s->peak)) : 0.0;

    return pow(10.0, fmin(1.0, fmax(0.0, amount)) * most / 20.0);
}

bool sampler_sample_is_audio_file(const char * name);    // by extension: what the loader can read

// notes §6: the frame nearest `frame` where the sample (left and right summed) crosses zero, within radius frames;
// `frame` itself when there is none
uint32_t sampler_sample_zero_crossing(const tSamplerSample * sample, uint32_t frame, uint32_t radius);
uint32_t sampler_zero_crossing(const float * left, const float * right, uint32_t frames, uint32_t frame, uint32_t radius);   // right = left for mono

#endif // __SYNTHLIB_SAMPLER_SAMPLE_H__
