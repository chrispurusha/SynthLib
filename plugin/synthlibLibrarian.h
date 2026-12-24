/*
 * SynthLib - shared code for Chris Purusha's applications and plug-ins.
 *
 * Copyright (C) 2026 Chris Turner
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
// Notes: Docs/code-notes/synthlibLibrarian.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_LIBRARIAN_H__
#define __SYNTHLIB_LIBRARIAN_H__

#include <stdbool.h>
#include <stdint.h>

#include "hardwareStore.h"
#include "presetBanks.h"
#include "synthlibPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

// A stand-alone application's librarian: the sounds in the instrument beside the presets on the computer. A product gives
// one of these from a source only its application is built from.
typedef struct {
    const tHardwareStoreDesc * store;
    tPresetBanks * (*banks)(void);
    // notes §2: optional, for a plug-in that shows presets of its own beside the store's; numbers from 1
    int (*presetCount)(void);
    void (*preset)(int number, uint8_t * out);
    void (*renamePreset)(uint8_t * preset, const char * name);      // NULL: the store's own rename does
    void (*stripPreset)(uint8_t * preset);                          // NULL: the store's strip does
    // notes §6: for Compare
    const tSynthLibParam * params;
    uint32_t               paramCount;
    void (*decode)(const uint8_t * preset, double * normalized);    // into paramCount values, already the defaults
} tSynthLibLibrarianDesc;

#define SYNTHLIB_LIBRARIAN_W    (980.0)
#define SYNTHLIB_LIBRARIAN_H    (680.0)

// An NSView *, retained; one per process
void * synthlib_librarian_view_create(const tSynthLibLibrarianDesc * desc, const tSynthLibPluginDesc * plugin, void * inst);
bool synthlib_librarian_may_close(void);                            // false: it asks, or is busy, and quits by itself on a yes

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_LIBRARIAN_H__
