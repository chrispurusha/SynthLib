/*
 * SynthLib - what leaves a plug-in, on its panel: the oscilloscope, the main output's meters and the CLIP lamp.
 *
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
// Notes: Docs/code-notes/synthlibLevels.c.md - "// notes §k" refers there.

#ifndef SYNTHLIB_LEVELS_H
#define SYNTHLIB_LEVELS_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include "meterView.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    tSynthLibLevels    levels;    // the audio thread writes its tap, the panel its meters
    _Atomic bool       clipped;   // the audio thread saw full scale since the panel last looked
    double             clipUntil; // the panel's: the lamp is held until then
    tSynthLibHeldNotes held;      // the audio thread's
} tSlLevels;

void sllv_init(tSlLevels * p, double rate);
void sllv_write(tSlLevels * p, const float * left, const float * right, uint32_t frames);                                             // notes §1: the main output, last
void sllv_note(tSlLevels * p, int note, bool on);                                                                                     // notes §2: steadies the scope
void sllv_draw(tSlLevels * p, const char * product, double canvasWidth);
double sllv_draw_taps(const tSynthLibTap * voices, const tSynthLibTap * output, bool clip, const char * product, double canvasWidth); // notes §6
void sllv_pair_draw(tSynthLibLevels * levels, tRectangle area);                                                                       // notes §5: a left and right meter, centred in it

#ifdef __cplusplus
}
#endif

#endif // SYNTHLIB_LEVELS_H
