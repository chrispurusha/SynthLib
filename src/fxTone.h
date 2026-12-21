/*
 * SynthLib - a two-way tone control: bass shelf one side of the centre, treble shelf the other.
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

// Notes: Docs/code-notes/fxModules.md, section "fxTone".

#ifndef FX_TONE_H
#define FX_TONE_H

#include "fxFilters.h"

typedef struct {
    double    rate;
    int       tone;               // the panel's 0..255; 127 and 128 are flat
    double    bassHz, trebleHz;
    double    bassMax, trebleMax; // linear gains at the ends
    double    bassCurve, trebleCurve;
    tFxBiquad shelf;
    bool      flat;
} tFxTone;

void fx_tone_init(tFxTone * t, double rate);                 // voiced as the synthesizer's tone (notes §T1)
void fx_tone_set_rate(tFxTone * t, double rate);
void fx_tone_reset(tFxTone * t);
void fx_tone_set(tFxTone * t, int tone);
void fx_tone_voice(tFxTone * t, double bassHz, double bassMaxDb, double trebleHz, double trebleMaxDb);
void fx_tone_process(tFxTone * t, float * io, int frames);  // mono, in place
double fx_tone_display(int tone);                           // -127 .. +127, as the panel shows it

#endif // FX_TONE_H
