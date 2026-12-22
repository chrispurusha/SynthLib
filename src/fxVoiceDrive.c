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

#include "fxVoiceDrive.h"
#include <string.h>

// Voicing, by ear and measurement (notes §V1).
#define KNEE_START    (0.7f)
#define KNEE_WIDTH    (0.6f)
#define TOP_POLE      (0.6f)        // notes §V3

static inline float clip(float u) { // in units of the ceiling; odd
    float a = fabsf(u), y;

    if (a < KNEE_START) {
        return u;
    }

    if (a < KNEE_START + KNEE_WIDTH) {
        float k = a - KNEE_START;

        y = a - (k * k / (2.0f * KNEE_WIDTH));
    } else {
        y = 1.0f;
    }
    return copysignf(y, u);
}

static inline float clip_integral(float u) {   // even
    float a = fabsf(u);

    if (a < KNEE_START) {
        return 0.5f * a * a;
    }

    if (a < KNEE_START + KNEE_WIDTH) {
        float k = a - KNEE_START;

        return (0.5f * a * a) - (k * k * k / (6.0f * KNEE_WIDTH));
    }
    float e = KNEE_START + KNEE_WIDTH;

    return (0.5f * e * e) - (KNEE_WIDTH * KNEE_WIDTH / 6.0f) + (a - e);
}

double fx_voice_drive_display_db(int gain) {
    return (gain <= 128) ? ((gain - 128) * 40.0 / 128.0) : ((gain - 128) * 20.0 / 128.0);
}

double fx_voice_drive_db(int gain) {
    return (gain <= 0) ? -INFINITY : 2.0 * fx_voice_drive_display_db(gain);   // notes §V1: twice what is shown
}

void fx_voice_drive_init(tFxVoiceDrive * v, double rate) {
    memset(v, 0, sizeof(*v));
    v->antialias = true;
    fx_voice_drive_set_ceiling(v, FX_VOICE_DRIVE_CEILING);
    fx_voice_drive_set(v, 128);
    fx_voice_drive_set_rate(v, rate);
    fx_ramp_at(&v->g, v->g.target);
}

void fx_voice_drive_set_rate(tFxVoiceDrive * v, double rate) {
    v->glide = (int)(FX_VOICE_DRIVE_GLIDE_S * rate);
}

void fx_voice_drive_reset(tFxVoiceDrive * v) {
    fx_ramp_at(&v->g, v->g.target);
    v->x1 = 0.0f;
    v->F1 = 0.0f;
    v->y1 = 0.0f;
}

void fx_voice_drive_set(tFxVoiceDrive * v, int gain) {
    v->gain = (int)fx_clamp(gain, 0, 255);
    fx_ramp_to(&v->g, (v->gain == 0) ? 0.0f : (float)fx_db_to_gain(fx_voice_drive_db(v->gain)), v->glide);
}

void fx_voice_drive_set_ceiling(tFxVoiceDrive * v, double ceiling) {
    v->ceiling = (float)fx_clamp(ceiling, 1e-6, 1e6);
    v->inv     = 1.0f / v->ceiling;
}

void fx_voice_drive_set_antialias(tFxVoiceDrive * v, bool on) {
    if (on != v->antialias) {   // its memory is from when it last ran
        v->x1 = v->F1 = v->y1 = 0.0f;
    }
    v->antialias = on;
}

void fx_voice_drive_process(tFxVoiceDrive * v, float * io, int frames) {
    const float c = v->ceiling, inv = v->inv;

    for (int i = 0; i < frames; i++) {
        float u = io[i] * fx_ramp(&v->g) * inv;
        float y;

        if (v->antialias) {   // notes §V3: first-order antiderivative form
            float F = clip_integral(u), d = u - v->x1;

            y     = (fabsf(d) > 1e-4f) ? ((F - v->F1) / d) : clip(0.5f * (u + v->x1));
            v->x1 = u;
            v->F1 = F;
            v->y1 = ((1.0f + TOP_POLE) * y) - (TOP_POLE * v->y1);   // the top put back, where the curve is straight
            y    += (v->y1 - y) * (float)fx_clamp((KNEE_START + KNEE_WIDTH - fabsf(u)) / KNEE_WIDTH, 0.0, 1.0);
            y     = (y > 1.0f) ? 1.0f : ((y < -1.0f) ? -1.0f : y);
        } else {
            y = clip(u);
        }
        io[i] = y * c;
    }
}
