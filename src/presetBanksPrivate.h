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

#include <time.h>

#include "presetBanks.h"

#define LABEL_LENGTH    (32)

struct tPresetBanks {
    tPresetBanksDesc desc;
    uint8_t *        presets;    // maxBanks x bankSize sounds; only the banks in use are filled
    char *           names;      // nameLength + 1 each
    uint8_t *        found;      // a read's own, so a half-read file is never seen
    uint8_t *        incoming;   // what an Add or Import will store, once confirmed
    int              incomingCount;
    int              banks;
    bool             read;
    time_t           modified;
    int              removeBank;
    // the Banks flyout
    tMenuItem *      menu;
    tMenuItem *      deeds;
    char *           labels;
};

size_t preset_banks_sound_size(const tPresetBanks * pb);
uint8_t * preset_banks_slot(const tPresetBanks * pb, uint8_t * base, int index);
int preset_banks_banks_for(const tPresetBanks * pb, int count);

#endif // __SYNTHLIB_PRESET_BANKS_PRIVATE_H__
