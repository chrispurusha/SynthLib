/*
 * SynthLib - a plug-in's presets: 128 slots, the factory's first, the user's stored over them in one text file
 * every copy of the plug-in shares.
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
// Notes: Docs/code-notes/synthlibPresets.c.md - "// notes §k" refers there.

#ifndef SYNTHLIB_PRESETS_H
#define SYNTHLIB_PRESETS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "synthlibPlugin.h"

#define SLP_SLOTS      (128)
#define SLP_NAME       (24)
#define SLP_MAX_IDS    (4096)
#define SLP_LISTS      (64) // the most a plug-in may have

enum {   // what a slot holds
    eSlpEmpty,
    eSlpFactory,
    eSlpUser,     // stored by the user, over a factory preset or an empty slot
};

typedef struct {
    const char * name;
    const char * text;   // notes §2: "Title @ step" lines, and the product's own
} tSlpFactory;

typedef struct {                                       // notes §1: one list of presets; the plug-in keeps it static
    const char *           product;                    // the folder in Application Support
    const char *           file;                       // "Kit Presets.txt"
    const char *           noun;                       // "Kit", as the panel names one
    const tSynthLibParam * params;                     // the plug-in's table, indexed by id
    uint32_t               paramCount;
    const uint32_t *       ids;                        // the parameters a preset holds
    uint32_t               idCount;
    const tSlpFactory *    factory;
    uint32_t               factoryCount;
    size_t                 extraSize;                   // the product's own data in a preset (a pattern), 0 none
    void (*extraClear)(void * extra);
    bool (*extraRead)(void * extra, const char * line); // true if the line was its own
    void (*extraWrite)(const void * extra, FILE * f);
} tSlpDesc;

typedef struct {
    int    kind;
    char   name[SLP_NAME + 1];
    double values[SLP_MAX_IDS];   // normalized, in the order of ids
} tSlpPreset;

void slp_join(const tSlpDesc * d);   // an instance's start and end: the first reads the file, the last writes it
void slp_leave(const tSlpDesc * d);

// slot 0..SLP_SLOTS-1; extra NULL or extraSize bytes. Returns the kind, or -1 when the lock is busy and wait is
// false (the audio thread: try again next block)
int slp_get(const tSlpDesc * d, int slot, bool wait, tSlpPreset * out, void * extra);
void slp_store(const tSlpDesc * d, int slot, const char * name, const double * values, const void * extra);
// notes §6: the slot that holds exactly these values (by parameter id) and this data, first if it does; -1 none. Not on the audio thread
int slp_find(const tSlpDesc * d, const double * now, const void * extra, int first);
// notes §4: a program change, on the audio thread. Each parameter that differs goes to set and to the host; false
// while the lock is busy, to try again next block
bool slp_recall(const tSlpDesc * d, int slot, void * inst, void (*set)(void * inst, uint32_t id, double normalized), const double * now);
void slp_forget(const tSlpDesc * d, int slot);   // the user's gone: the factory's again, or empty
// notes §5: the first factory preset as an instance opens - its values into params' defaults (a copy of the
// plug-in's table, never d->params), its own data into extra; either may be NULL
bool slp_opening(const tSlpDesc * d, tSynthLibParam * params, void * extra);   // false: no first preset to open on

#endif // SYNTHLIB_PRESETS_H
