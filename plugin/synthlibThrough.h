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

#ifndef __SYNTHLIB_THROUGH_H__
#define __SYNTHLIB_THROUGH_H__

// Notes: Docs/code-notes/synthlibThrough.md

#include <stdbool.h>
#include <stdint.h>

#include "synthlibPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

// An instrument's other variant: an effect for the audio track its real counterpart comes in on. The sound goes through
// untouched, and the plug-in edits the instrument.
typedef struct {
    bool     on;          // this instance is the effect
    float *  spare;       // where the engine's own output goes, two channels
    uint32_t frames;
} tSynthLibThrough;

// The effect's description, from the instrument's: its own name, ids and an input; the rest is the same plug-in
void synthlib_through_describe(tSynthLibPluginDesc * effect, const tSynthLibPluginDesc * instrument, const char * name, const uint8_t * processorUid, const uint8_t * controllerUid, uint32_t auSubType);

void synthlib_through_prepare(tSynthLibThrough * t, const tSynthLibSetup * setup);
void synthlib_through_free(tSynthLibThrough * t);

typedef void (*tSynthLibProcess)(void * inst, const float *const * in, uint32_t numIn, float ** out, uint32_t numOut, uint32_t frames, const tSynthLibTransport * transport);

// Audio thread: an instrument's process(), silenced when muted says so after it; or, for the effect, the input unchanged
void synthlib_through_process(tSynthLibThrough * t, tSynthLibProcess process, bool (*muted)(const void * inst), void * inst, const float *const * in, uint32_t numIn, float ** out, uint32_t numOut, uint32_t frames, const tSynthLibTransport * transport);

// In place of SYNTHLIB_PLUGIN_REGISTER: the instrument, and its effect where an instrument can be linked - notes §1
#ifdef __APPLE__
#define SYNTHLIB_THROUGH_VARIANTS    (2)
#else
#define SYNTHLIB_THROUGH_VARIANTS    (1)
#endif

#define SYNTHLIB_THROUGH_REGISTER(instrument, effectName, processorUid, controllerUid, auSubType, logName)                 \
   static tSynthLibPluginDesc gThroughVariants[2];                                                                         \
   __attribute__((constructor)) static void synthlib_through_variants(void) {                                              \
       gThroughVariants[0] = (instrument);                                                                                 \
       synthlib_through_describe(&gThroughVariants[1], &(instrument), effectName, processorUid, controllerUid, auSubType); \
   }                                                                                                                       \
   static const tSynthLibPluginSet gThroughSet = {gThroughVariants, SYNTHLIB_THROUGH_VARIANTS};                            \
   static const tSynthLibPluginSet * plugin_variants(void) {                                                               \
       return &gThroughSet;                                                                                                \
   }                                                                                                                       \
   SYNTHLIB_PLUGIN_REGISTER(plugin_variants, logName)

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_THROUGH_H__
