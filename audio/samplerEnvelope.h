/*
 * SynthLib - a sampler's envelope.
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
// Notes: Docs/code-notes/samplerEnvelope.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_SAMPLER_ENVELOPE_H__
#define __SYNTHLIB_SAMPLER_ENVELOPE_H__

#include <stdbool.h>

// notes §1: the shape, in seconds and curves; hold < 0 means it holds for ever (Inf)
typedef struct {
    bool   adsr;                                  // false: AHR - attack, hold, release to silence; true: AHDSR with a hold
    double attack, hold, decay, release;
    double sustain;                               // 0..1, AHDSR only; decay is AHDSR's only too
    double attackCurve, decayCurve, releaseCurve; // -1..1, 0 straight
} tSamplerEnvShape;

typedef enum {
    eSamplerEnvAttack = 0,
    eSamplerEnvHold,
    eSamplerEnvDecay,
    eSamplerEnvSustain,
    eSamplerEnvRelease,
    eSamplerEnvDone
} tSamplerEnvStage;

typedef struct {
    tSamplerEnvStage stage;
    double           x;       // notes §4: how far through the stage, 0..1 - not seconds, so a changed time continues smoothly
    double           level;   // the shape's level, 0..1
    double           out;     // what is played: the level, slewed past any jump
    double           from;    // the level the release started at
    bool             started;
} tSamplerEnv;

void sampler_env_start(tSamplerEnv * e);
void sampler_env_release(tSamplerEnv * e);                                           // a note off: release from wherever it is
double sampler_env_step(tSamplerEnv * e, const tSamplerEnvShape * shape, double dt); // advances dt, returns the level
bool sampler_env_done(const tSamplerEnv * e);

// notes §2: the dials' laws, shared by the plug-in, the panel's text and its drawing
double sampler_env_time(double normalized);                  // 0 .. 10 s
double sampler_env_attack_time(double normalized);           // notes §2a: 0 .. 10 s, fine at the bottom
double sampler_env_curve(double normalized);                 // -1 .. 1

#endif // __SYNTHLIB_SAMPLER_ENVELOPE_H__
