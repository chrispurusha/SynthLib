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

#include <math.h>
#include <string.h>

#include "synthlibInput.h"

bool synthlib_input_init(tSynthLibInput * in, double hostRate, double engineRate) {
    bool ok = synthlib_resample_init(&in->rate[0], hostRate, engineRate) && synthlib_resample_init(&in->rate[1], hostRate, engineRate);

    in->ahead = (uint32_t)ceil(3.0 * hostRate / engineRate) + 2u;   // notes §2
    synthlib_input_reset(in);
    return ok;
}

void synthlib_input_free(tSynthLibInput * in) {
    synthlib_resample_free(&in->rate[0]);
    synthlib_resample_free(&in->rate[1]);
}

void synthlib_input_reset(tSynthLibInput * in) {
    if ((in->rate[0].ring == NULL) || (in->rate[1].ring == NULL)) {
        return;
    }
    memset(in->held, 0, sizeof(in->held));
    in->count = in->ahead;
    synthlib_resample_reset(&in->rate[0]);
    synthlib_resample_reset(&in->rate[1]);
}

void synthlib_input_convert(tSynthLibInput * in, const float * left, const float * right, uint32_t frames, float * outLeft, float * outRight, uint32_t engineFrames) {
    const float * from[2] = {left, (right != NULL) ? right : left};
    float *       to[2]   = {outLeft, outRight};

    if ((in->rate[0].ring == NULL) || (in->rate[1].ring == NULL) || (frames > (SYNTHLIB_INPUT_FRAMES / 2u))) {
        memset(outLeft, 0, engineFrames * sizeof(float));
        memset(outRight, 0, engineFrames * sizeof(float));
        return;
    }
    uint32_t      need    = synthlib_resample_needed(&in->rate[0], engineFrames);
    uint32_t      over    = ((in->count + frames) > SYNTHLIB_INPUT_FRAMES) ? (in->count + frames - SYNTHLIB_INPUT_FRAMES) : 0u;
    uint32_t      kept    = in->count - over;
    uint32_t      count   = kept + frames;
    uint32_t      used    = (need < count) ? need : count;

    for (int c = 0; c < 2; c++) {
        float * h = in->held[c];

        memmove(h, h + over, kept * sizeof(float));
        memcpy(h + kept, from[c], frames * sizeof(float));

        if (need > SYNTHLIB_INPUT_FRAMES) {   // no engine asks this; its output stays quiet rather than wrong
            memset(to[c], 0, engineFrames * sizeof(float));
            continue;
        }

        if (need > count) {
            memset(h + count, 0, (need - count) * sizeof(float));
        }
        synthlib_resample_process(&in->rate[c], h, to[c], engineFrames);
        memmove(h, h + used, (count - used) * sizeof(float));
    }

    in->count = count - used;
}
