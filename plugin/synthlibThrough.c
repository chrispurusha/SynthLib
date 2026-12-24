/*
 * SynthLib - what the host plays to a plug-in, played on its linked instrument too.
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

// Notes: Docs/code-notes/synthlibThrough.md

#include <stdlib.h>
#include <string.h>

#include "synthlibThrough.h"

static const tSynthLibBus kInput = {"In", 2, false, true};

void synthlib_through_describe(tSynthLibPluginDesc * effect, const tSynthLibPluginDesc * instrument, const char * name,
                               const uint8_t * processorUid, const uint8_t * controllerUid, uint32_t auSubType) {
    *effect                   = *instrument;
    effect->name              = name;
    effect->isInstrument      = false;
    effect->vst3SubCategory   = "Fx";
    effect->inputs            = &kInput;
    effect->numInputs         = 1;
    effect->vst3ProcessorUid  = processorUid;
    effect->vst3ControllerUid = controllerUid;
    effect->auType            = 0x61756678u;    // 'aufx'
    effect->auSubType         = auSubType;
    effect->cb.latencySamples = NULL;           // nothing is added to what goes through
}

void synthlib_through_prepare(tSynthLibThrough * t, const tSynthLibSetup * setup) {
    synthlib_through_free(t);

    if (t->on) {
        t->spare  = (float *)calloc((size_t)setup->maxFrames * 2u, sizeof(float));
        t->frames = (t->spare != NULL) ? setup->maxFrames : 0u;
    }
}

void synthlib_through_free(tSynthLibThrough * t) {
    free(t->spare);
    t->spare  = NULL;
    t->frames = 0;
}

// A mono input goes to both sides. memmove: a host may give one buffer for both
static void pass(const float *const * in, uint32_t numIn, float ** out, uint32_t numOut, uint32_t frames) {
    for (uint32_t ch = numOut; ch-- > 0u;) {
        const float * from = ((in != NULL) && (numIn > 0u)) ? in[(ch < numIn) ? ch : (numIn - 1u)] : NULL;

        if (out[ch] == NULL) {
            continue;
        }

        if (from == NULL) {
            memset(out[ch], 0, frames * sizeof(float));
        } else if (from != out[ch]) {
            memmove(out[ch], from, frames * sizeof(float));
        }
    }
}

// notes §2
void synthlib_through_process(tSynthLibThrough * t, tSynthLibProcess process, bool (*muted)(const void * inst), void * inst, const float *const * in,
                              uint32_t numIn, float ** out, uint32_t numOut, uint32_t frames, const tSynthLibTransport * transport) {
    if (t->on) {
        float * spare[2] = {t->spare, t->spare + t->frames};

        if ((t->spare != NULL) && (frames <= t->frames)) {
            process(inst, NULL, 0, spare, 2, frames, transport);
        }

        if (out != NULL) {
            pass(in, numIn, out, numOut, frames);
        }
        return;
    }
    process(inst, in, numIn, out, numOut, frames, transport);

    if ((out != NULL) && muted(inst)) {
        pass(NULL, 0, out, numOut, frames);
    }
}
