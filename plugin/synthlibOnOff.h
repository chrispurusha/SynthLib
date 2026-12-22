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
// Notes: Docs/code-notes/synthlibOnOff.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_ON_OFF_H__
#define __SYNTHLIB_ON_OFF_H__

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SYNTHLIB_ON_OFF_FADE        (0.01)     // seconds, each way
#define SYNTHLIB_ON_OFF_PAUSE       (0.05)     // notes §1: the least that counts as a pause
#define SYNTHLIB_ON_OFF_HEARD       (1e-4f)    // notes §1: a first sample under this is a clean start, not a cut
#define SYNTHLIB_ON_OFF_CHANNELS    (8)
#define SYNTHLIB_ON_OFF_INPUTS      (32)

// One plug-in instance switched off and on: the host's bypass, and calls that stop and start again. Used by every
// format's wrapper; everything but prepare and free is for the audio thread.
typedef struct {
    double   rate;
    float *  dry;          // notes §3: the input, a ring for each channel, long enough for the latency
    uint32_t channels, size, at;
    float *  faded;        // notes §4: the input of a block that is fading
    uint32_t fadedFrames;
    const float * in[SYNTHLIB_ON_OFF_INPUTS];
    float    wet;          // 1 the plug-in's own output, 0 bypassed
    bool     settled;      // notes §2: the first block takes the bypass as it finds it
    uint32_t fadeLeft;     // samples to go of the fade back in
    bool     back;         // the next block is the first after a pause
    bool     called;
    double   lastCall;     // seconds
    bool     placed;
    double   next;         // where the timeline goes on, if nothing stops
} tSynthLibOnOff;

static inline void synthlib_on_off_free(tSynthLibOnOff * t) {
    free(t->dry);
    free(t->faded);
    memset(t, 0, sizeof(*t));
}

// Not on the audio thread. channels: the main input's, 0 for an instrument
static inline void synthlib_on_off_prepare(tSynthLibOnOff * t, double rate, uint32_t channels, uint32_t latency, uint32_t maxFrames) {
    uint32_t size = latency + ((maxFrames > 0u) ? maxFrames : 4096u);
    bool     back = t->called;      // notes §1: nothing to come back to the first time

    synthlib_on_off_free(t);
    t->rate     = rate;
    t->channels = (channels < SYNTHLIB_ON_OFF_CHANNELS) ? channels : SYNTHLIB_ON_OFF_CHANNELS;
    t->size     = size;
    t->wet      = 1.0f;
    t->back     = back;

    if (t->channels > 0u) {
        t->dry         = (float *)calloc((size_t)t->channels * size, sizeof(float));
        t->fadedFrames = size - latency;
        t->faded       = (float *)calloc((size_t)t->channels * t->fadedFrames, sizeof(float));
    }
}

static inline void synthlib_on_off_resume(tSynthLibOnOff * t) {
    t->back = t->back || t->called;
}

// notes §1: whether the calls had stopped before this one. now: seconds; position: samples, where the host gives one
static inline bool synthlib_on_off_called(tSynthLibOnOff * t, double now, uint32_t frames, bool offline, bool placed, double position) {
    double pause   = fmax(SYNTHLIB_ON_OFF_PAUSE, 4.0 * (double)frames / t->rate);
    bool   goesOn  = placed && t->placed && (fabs(position - t->next) < 1.0);
    bool   resumed = t->called && !offline && !goesOn && ((now - t->lastCall) > pause);

    t->called   = true;
    t->lastCall = now;
    t->placed   = placed;
    t->next     = position + (double)frames;

    t->back     = !offline && (t->back || resumed);
    return resumed;
}

// notes §2: before the plug-in's block - false when it is all the way off and need not be run
static inline bool synthlib_on_off_runs(tSynthLibOnOff * t, bool bypassed, const float * const * in, uint32_t numIn, uint32_t frames) {
    if (!t->settled) {
        t->settled = true;
        t->wet     = bypassed ? 0.0f : 1.0f;
    }

    for (uint32_t c = 0; (t->dry != NULL) && (c < t->channels); c++) {   // kept now: the host may use one buffer for in and out
        const float * from = ((in != NULL) && (numIn > 0u)) ? in[(c < numIn) ? c : (numIn - 1u)] : NULL;
        float *       ring = t->dry + ((size_t)c * t->size);

        for (uint32_t i = 0; i < frames; i++) {
            ring[(t->at + i) % t->size] = (from != NULL) ? from[i] : 0.0f;
        }
    }

    t->at = (t->size > 0u) ? ((t->at + frames) % t->size) : 0u;
    return !bypassed || (t->wet > 0.0f);
}

// notes §4: what the plug-in is to be given for this block - the host's own channels, except while it fades
static inline const float * const * synthlib_on_off_input(tSynthLibOnOff * t, bool bypassed, const float * const * in, uint32_t numIn, uint32_t frames) {
    float step = (float)(1.0 / (SYNTHLIB_ON_OFF_FADE * t->rate));

    if ((t->wet == (bypassed ? 0.0f : 1.0f)) || (t->faded == NULL) || (in == NULL) || (numIn > SYNTHLIB_ON_OFF_INPUTS) || (frames > t->fadedFrames)) {
        return in;
    }

    for (uint32_t c = 0; c < numIn; c++) {
        t->in[c] = in[c];

        if ((c < t->channels) && (in[c] != NULL)) {
            float * to = t->faded + ((size_t)c * t->fadedFrames);
            float   w  = t->wet;

            for (uint32_t i = 0; i < frames; i++) {
                w     = bypassed ? fmaxf(0.0f, w - step) : fminf(1.0f, w + step);
                to[i] = in[c][i] * w;
            }

            t->in[c] = to;
        }
    }

    return t->in;
}

static inline float synthlib_on_off_dry(const tSynthLibOnOff * t, uint32_t channel, uint32_t back) {
    uint32_t c = (channel < t->channels) ? channel : (t->channels - 1u);

    return t->dry[((size_t)c * t->size) + ((t->at + t->size - (back % t->size)) % t->size)];
}

// notes §2: after it - ran is what synthlib_on_off_runs() said, mainOut the main bus's channels. True when this block
// was the one that ended the fade out
static inline bool synthlib_on_off_apply(tSynthLibOnOff * t, bool bypassed, bool ran, float * const * outs, uint32_t numOut, uint32_t mainOut, uint32_t frames, uint32_t latency) {
    uint32_t length = (uint32_t)(SYNTHLIB_ON_OFF_FADE * t->rate);
    float    step   = (length > 0u) ? (1.0f / (float)length) : 1.0f;
    float    wet    = t->wet;
    float    target = bypassed ? 0.0f : 1.0f;
    bool     ends   = bypassed && ran;

    if (outs == NULL) {
        return false;
    }

    if ((frames + latency) > t->size) {
        latency = (t->size > frames) ? (t->size - frames) : 0u;
    }

    for (uint32_t c = 0; (c < numOut) && (!ran || (wet != target)); c++) {
        bool  dry = (c < mainOut) && (t->dry != NULL);
        float w   = wet;

        for (uint32_t i = 0; (outs[c] != NULL) && (i < frames); i++) {
            float under = dry ? synthlib_on_off_dry(t, c, frames - i + latency) : 0.0f;

            w          = !ran ? 0.0f : (bypassed ? fmaxf(0.0f, w - step) : fminf(1.0f, w + step));
            outs[c][i] = (w > 0.0f) ? ((outs[c][i] * w) + (under * (1.0f - w))) : under;
        }
    }

    if (ran && (wet != target)) {
        float moved = step * (float)frames;

        t->wet = bypassed ? fmaxf(0.0f, wet - moved) : fminf(1.0f, wet + moved);
        t->wet = (fabsf(t->wet - target) < (0.5f * step)) ? target : t->wet;
    }

    for (uint32_t c = 0; t->back && (c < numOut); c++) {   // notes §1
        if ((outs[c] != NULL) && (frames > 0u) && (fabsf(outs[c][0]) > SYNTHLIB_ON_OFF_HEARD)) {
            t->fadeLeft = length;
        }
    }

    t->back = false;

    for (uint32_t i = 0; (i < frames) && (t->fadeLeft > 0u); i++, t->fadeLeft--) {
        for (uint32_t c = 0; c < numOut; c++) {
            if (outs[c] != NULL) {
                outs[c][i] *= 1.0f - ((float)t->fadeLeft / (float)length);
            }
        }
    }

    return ends && (t->wet <= 0.0f);
}

#endif
