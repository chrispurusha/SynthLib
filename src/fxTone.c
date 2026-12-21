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

#include "fxTone.h"
#include <string.h>

// Voicing, by ear and measurement (notes §T1).
#define TONE_BASS_HZ         (256.0)
#define TONE_BASS_MAX        (3.55)
#define TONE_BASS_CURVE      (1.0)
#define TONE_TREBLE_HZ       (4073.0)
#define TONE_TREBLE_MAX      (3.87)
#define TONE_TREBLE_CURVE    (1.0)

static void update(tFxTone * t) {
    double u;

    if (t->tone <= 127) {
        u       = (127 - t->tone) / 127.0;
        t->flat = (u <= 0.0);
        fx_biquad_low_shelf(&t->shelf, t->bassHz, 1.0 + ((t->bassMax - 1.0) * pow(u, t->bassCurve)), t->rate);
    } else {
        u       = (t->tone - 128) / 127.0;
        t->flat = (u <= 0.0);
        fx_biquad_high_shelf(&t->shelf, t->trebleHz, 1.0 + ((t->trebleMax - 1.0) * pow(u, t->trebleCurve)), t->rate);
    }
}

void fx_tone_init(tFxTone * t, double rate) {
    memset(t, 0, sizeof(*t));
    t->rate        = rate;
    t->tone        = 128;
    t->bassHz      = TONE_BASS_HZ;
    t->bassMax     = TONE_BASS_MAX;
    t->bassCurve   = TONE_BASS_CURVE;
    t->trebleHz    = TONE_TREBLE_HZ;
    t->trebleMax   = TONE_TREBLE_MAX;
    t->trebleCurve = TONE_TREBLE_CURVE;
    update(t);
}

void fx_tone_voice(tFxTone * t, double bassHz, double bassMaxDb, double trebleHz, double trebleMaxDb) {
    t->bassHz    = bassHz;
    t->bassMax   = fx_db_to_gain(bassMaxDb);
    t->trebleHz  = trebleHz;
    t->trebleMax = fx_db_to_gain(trebleMaxDb);
    update(t);
}

void fx_tone_set_rate(tFxTone * t, double rate) {
    t->rate = rate;
    update(t);
    fx_tone_reset(t);
}

void fx_tone_reset(tFxTone * t) {
    fx_biquad_clear(&t->shelf);
}

void fx_tone_set(tFxTone * t, int tone) {
    t->tone = (int)fx_clamp(tone, 0, 255);
    update(t);
}

void fx_tone_process(tFxTone * t, float * io, int frames) {
    if (t->flat) {
        fx_biquad_clear(&t->shelf);
        return;
    }

    for (int i = 0; i < frames; i++) {
        io[i] = fx_biquad(&t->shelf, io[i]);
    }
}

double fx_tone_display(int tone) {
    return (tone <= 127) ? (tone - 127) : (tone - 128);
}
