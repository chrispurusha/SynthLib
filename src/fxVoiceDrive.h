/*
 * SynthLib - a drum voice's gain stage: a wide gain range into a soft ceiling.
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

// Notes: Docs/code-notes/fxModules.md, section "fxVoiceDrive".

#ifndef FX_VOICE_DRIVE_H
#define FX_VOICE_DRIVE_H

#include "fxFilters.h"

#define FX_VOICE_DRIVE_CEILING    (1.0)   // notes §V2: in the caller's units; set it
#define FX_VOICE_DRIVE_GLIDE_S    (0.010) // notes §V1: glide a Level after it over the same time

typedef struct {
    int     gain;               // the panel's 0..255
    tFxRamp g;                  // linear gain, gliding
    int     glide;              // samples
    float   ceiling, inv;
    bool    antialias;          // notes §V3
    float   x1, F1;             // the previous input and its antiderivative
    float   y1;                 // notes §V3: the top put back
} tFxVoiceDrive;

void fx_voice_drive_init(tFxVoiceDrive * v, double rate);
void fx_voice_drive_set_rate(tFxVoiceDrive * v, double rate);
void fx_voice_drive_reset(tFxVoiceDrive * v);
void fx_voice_drive_set(tFxVoiceDrive * v, int gain);
void fx_voice_drive_set_ceiling(tFxVoiceDrive * v, double ceiling);
void fx_voice_drive_set_antialias(tFxVoiceDrive * v, bool on);
void fx_voice_drive_process(tFxVoiceDrive * v, float * io, int frames); // mono, in place
double fx_voice_drive_db(int gain);                                     // the gain applied, in dB (-inf at 0)
double fx_voice_drive_display_db(int gain);                             // what the panel shows

#endif // FX_VOICE_DRIVE_H
