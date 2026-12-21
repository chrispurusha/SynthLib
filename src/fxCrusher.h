/*
 * SynthLib - a crusher: the signal held at a lower rate and rounded to coarse steps.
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

// Notes: Docs/code-notes/fxModules.md, section "fxCrusher".

#ifndef FX_CRUSHER_H
#define FX_CRUSHER_H

#include "fxFilters.h"

typedef struct {
    double     rate;
    int        amount;   // the panel's 0..255
    double     step;     // the rounding step, in the caller's units
    double     holdStep; // the hold clock's phase step per sample
    double     phase;
    float      held, mix;
    tFxOnePole smooth[2];
} tFxCrusher;

void fx_crusher_init(tFxCrusher * c, double rate);
void fx_crusher_set_rate(tFxCrusher * c, double rate);
void fx_crusher_reset(tFxCrusher * c);
void fx_crusher_set(tFxCrusher * c, int amount);
void fx_crusher_set_full_scale(tFxCrusher * c, double fullScale);   // notes §C2: the level the steps are counted from
void fx_crusher_process(tFxCrusher * c, float * io, int frames);    // mono, in place
double fx_crusher_hold_hz(int amount);

#endif // FX_CRUSHER_H
