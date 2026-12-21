/*
 * SynthLib - a small plate-like reverb: pre-delay, diffusion and an eight-line feedback network.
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

// Notes: Docs/code-notes/fxModules.md, section "fxReverb".

#ifndef FX_REVERB_H
#define FX_REVERB_H

#include "fxFilters.h"

#define FX_REVERB_LINES        8
#define FX_REVERB_DIFFUSERS    4

typedef struct {
    float *  buf;
    uint32_t mask, at, len;
} tFxLine;

typedef struct {
    double     rate;
    int        amount;                   // the panel's 0..255: the wet level
    double     decaySeconds;             // RT60
    double     preDelayMs;
    bool       rich;                     // notes §RV3: slow movement in two lines
    float      wet, wetTarget, wetGlide;
    float      width;                    // notes §RV2: L/R mix
    float      loopGain[FX_REVERB_LINES];
    tFxLine    pre;
    tFxLine    diffuser[FX_REVERB_DIFFUSERS];
    tFxLine    line[FX_REVERB_LINES];
    tFxBiquad  inLp;
    tFxOnePole inHp;
    double     modPhase, modStep;
} tFxReverb;

bool fx_reverb_init(tFxReverb * r, double rate);   // allocates; false when out of memory
void fx_reverb_free(tFxReverb * r);
bool fx_reverb_set_rate(tFxReverb * r, double rate);
void fx_reverb_reset(tFxReverb * r);
void fx_reverb_set(tFxReverb * r, int amount);
void fx_reverb_set_decay(tFxReverb * r, double seconds);   // the voiced value unless changed
void fx_reverb_set_rich(tFxReverb * r, bool rich);
// Mono in, stereo out, the dry signal included. in may be outL or outR.
void fx_reverb_process(tFxReverb * r, const float * in, float * outL, float * outR, int frames);
double fx_reverb_wet_gain(int amount);

#endif // FX_REVERB_H
