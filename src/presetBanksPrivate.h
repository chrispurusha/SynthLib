/*
 * SynthLib - common library for synthesizer editor applications.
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
// The store's insides, shared by presetBanks.c and presetBanksMenu.c only (presetBanks.c notes §7).

#ifndef __SYNTHLIB_PRESET_BANKS_PRIVATE_H__
#define __SYNTHLIB_PRESET_BANKS_PRIVATE_H__

#include <stdatomic.h>
#include <time.h>

#include "presetBanks.h"

#define LABEL_LENGTH    (32)

struct tPresetBanks {
    tPresetBanksDesc   desc;
    uint8_t *          presets;  // maxBanks x bankSize sounds; only the banks in use are filled
    char *             names;    // nameLength + 1 each
    uint8_t *          found;    // a read's own, so a half-read file is never seen
    uint8_t *          incoming; // what an Add or Import will store, once confirmed
    int                incomingCount;
    _Atomic int        banks;
    _Atomic uint32_t * generation;   // notes §2: each preset's, odd while it is being written
    _Atomic uint8_t *  extra;        // notes §9: 0 stands for 1
    bool               read;
    struct timespec    modified;     // 0 with no file
    struct timespec    extraModified;
    const char *       (*startFolder)(void);
    void               (*changed)(int bank, int to);
    int                removeBank;
    // the Banks flyout
    tMenuItem *        menu;
    tMenuItem *        deeds;
    char *             labels;
};

size_t preset_banks_sound_size(const tPresetBanks * pb);
uint8_t * preset_banks_slot(const tPresetBanks * pb, uint8_t * base, int index);
int preset_banks_banks_for(const tPresetBanks * pb, int count);
void preset_banks_fill_gaps(const tPresetBanks * pb, uint8_t * sounds, int count);

#endif // __SYNTHLIB_PRESET_BANKS_PRIVATE_H__
