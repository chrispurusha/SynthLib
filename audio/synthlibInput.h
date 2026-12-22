/*
 * SynthLib - a host's side-chain at an engine's own rate.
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
// Notes: Docs/code-notes/synthlibInput.md

#ifndef __SYNTHLIB_INPUT_H__
#define __SYNTHLIB_INPUT_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "synthlibResample.h"

#define SYNTHLIB_INPUT_FRAMES    (4096u) // host frames held a channel, a call's own included

// notes §1: a host's side-chain, two channels, at the rate of an engine that runs at one of its own
typedef struct {
    tSynthLibResampler rate[2];
    float              held[2][SYNTHLIB_INPUT_FRAMES];
    uint32_t           count;
    uint32_t           ahead;   // notes §2: silence it starts with
} tSynthLibInput;

bool synthlib_input_init(tSynthLibInput * in, double hostRate, double engineRate);
void synthlib_input_free(tSynthLibInput * in);
void synthlib_input_reset(tSynthLibInput * in);
// The host's next frames in, the engine's next frames out; right NULL is a mono side-chain, heard on both
void synthlib_input_convert(tSynthLibInput * in, const float * left, const float * right, uint32_t frames, float * outLeft, float * outRight, uint32_t engineFrames);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_INPUT_H__
