/*
 * SynthLib - the drive section: six drive types with Tone and Depth.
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

// Notes: Docs/code-notes/fxModules.md, section "fxDrive".

#ifndef FX_DRIVE_H
#define FX_DRIVE_H

#include "fxFilters.h"
#include "fxTone.h"

typedef enum {
    eFxDriveOverdrive,     // "Overdrive"
    eFxDriveDistortion,    // "Distortion"
    eFxDriveMetal,         // "Metal"
    eFxDriveFuzz,          // "Fuzz"
    eFxDriveDrive,         // "Drive"
    eFxDriveCompressor,    // "Compressor"
    eFxDriveTypes
} eFxDriveType;

#define FX_DRIVE_TAPS           (31)  // the oversampling filter (notes §R5)
#define FX_DRIVE_INPUT_SCALE    (0.2417)

typedef struct {
    double       rate;          // the caller's rate
    eFxDriveType type;
    int          tone, depth;   // the panel's 0..255
    bool         antialias;     // notes §R5: twice the rate around the whole stage
    double       inScale;
    // per-type voicing, resolved
    float        bias, biasOut, clean, shaperP;
    // smoothed controls
    float        k, kTarget, g, gTarget, mix, mixTarget, glide;
    // filters, at the internal rate
    tFxOnePole   inHp, outLp;
    tFxBiquad    pre, post;
    tFxTone      toneStage;
    // oversampling
    float        h[FX_DRIVE_TAPS];
    float        up[FX_DRIVE_TAPS], down[FX_DRIVE_TAPS];
    int          upAt, downAt;
} tFxDrive;

void fx_drive_init(tFxDrive * d, double rate);
void fx_drive_set_rate(tFxDrive * d, double rate);
void fx_drive_reset(tFxDrive * d);
void fx_drive_set(tFxDrive * d, eFxDriveType type, int tone, int depth);
void fx_drive_set_antialias(tFxDrive * d, bool on);
void fx_drive_set_input_scale(tFxDrive * d, double scale);   // notes §R4
void fx_drive_process(tFxDrive * d, float * io, int frames); // mono, in place
int fx_drive_latency(const tFxDrive * d);                    // in the caller's samples

#endif // FX_DRIVE_H
