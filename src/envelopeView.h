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
// Notes: Docs/code-notes/envelopeView.c.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_ENVELOPE_VIEW_H__
#define __SYNTHLIB_ENVELOPE_VIEW_H__

#include <stdbool.h>
#include <stdint.h>
#include "synthlibTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_ENV_NONE          (UINT32_MAX)
#define SYNTHLIB_ENV_MAX_STAGES    (8)

typedef enum {
    eEnvCurveLinear = 0,
    eEnvCurveFalling,      // fast then slow: an exponential decay or release
    eEnvCurveRising        // slow then fast: an exponential (cubed) attack
} tEnvCurve;

// notes §1: one stage - a time (a dial) going to a level (a dial, or fixed)
typedef struct {
    uint32_t  timeParam;   // SYNTHLIB_ENV_NONE: the held stage (the sustain), drawn a fixed width
    uint32_t  levelParam;  // SYNTHLIB_ENV_NONE: `level`
    double    level;       // 0..1
    tEnvCurve curve;
    uint32_t  curveParam;  // a switch which, when on, gives `curveOn` instead (Exp Attack)
    tEnvCurve curveOn;
} tEnvStage;

typedef struct {
    const tEnvStage * stages;
    uint32_t          count;
    double            startLevel;
    double            maxSeconds;   // notes §2: the far end of every stage's time scale
    uint32_t          startParam;   // notes §1: the start level as a dial, its point numbered `count`; SYNTHLIB_ENV_NONE: `startLevel`
} tEnvelope;

// notes §3: what the plug-in supplies; the functions given NULL fall back as each says
typedef struct {
    double (*value)(uint32_t paramId, void * user);                        // normalised 0..1
    double (*seconds)(uint32_t paramId, double normalized, void * user);   // NULL: normalized x maxSeconds
    double (*level)(uint32_t paramId, double normalized, void * user);     // NULL: normalized
    int32_t (*steps)(uint32_t paramId, void * user);                       // a dial's steps; NULL: 127
    void * user;
} tEnvValues;

typedef struct {
    uint32_t paramId;
    double   normalized;
} tEnvEdit;

// notes §4: `hover` and `held` are point numbers (stage numbers), or -1
void synthlib_envelope_draw(tRectangle rectangle, const tEnvelope * env, const tEnvValues * values, tRgb colour, int hover, int held);
int synthlib_envelope_hit(tRectangle rectangle, const tEnvelope * env, const tEnvValues * values, tCoord at);
// notes §5: the edits (up to two) that put `point` under `at`; `grabAt` is where the drag began, for `fine`
int synthlib_envelope_drag(tRectangle rectangle, const tEnvelope * env, const tEnvValues * values, int point, tCoord grabAt, tCoord at, bool fine, tEnvEdit edits[2]);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_ENVELOPE_VIEW_H__
