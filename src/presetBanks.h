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
// Notes: Docs/code-notes/presetBanks.c.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_PRESET_BANKS_H__
#define __SYNTHLIB_PRESET_BANKS_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "synthlibTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

// notes §1: what a plug-in's presets are; every number is 1-based, a preset's from the first of bank 1
typedef struct {
    const char * title;                                                  // "TiAlike", in messages
    uint32_t     singleLength;                                           // one sound, a whole SysEx message
    uint32_t     nameLength;                                             // without the terminator
    uint32_t     bankSize;                                               // sounds a bank
    uint32_t     minBanks;                                               // the instrument's own; always there
    uint32_t     maxBanks;                                               // one per Bank Select value at most
    bool         numberedBanks;                                          // "1:", "2:" rather than A, B ... Z, AA
    const char * (*path)(void);                                          // the presets file
    void (*initSingle)(uint8_t * out);                                   // an Init sound
    void (*address)(uint8_t * single, int number);                       // to its preset number
    void (*name)(const uint8_t * single, char * out);                    // nameLength + 1
    int (*readFile)(const char * path, uint8_t * singles, int capacity); // every sound in a file, in file order
    // notes §4: optional; lays found sounds out from the first of out, each bank file at its own bank or, fromFirstBank,
    // the lowest bank found at out's first; the slots it used, gaps (left zero) included
    int (*arrange)(const uint8_t * found, int count, uint8_t * out, int capacity, bool fromFirstBank);
    void (*label)(int number, char * out, size_t len);                   // notes §8: optional; a preset's own label, "A001"
    int (*fileNumber)(const char * path);                                // notes §4: optional; the preset a file's name says it is
    bool placedFile;                                                     // notes §2: the presets file is laid out by arrange too
    bool createMissing;                                                  // notes §2: with no file, one of Init sounds is made
    const char * (*extraPath)(void);                                     // notes §9: optional; a number beside each preset
    int  extraMax;
} tPresetBanksDesc;

typedef struct tPresetBanks tPresetBanks;

tPresetBanks * preset_banks_create(const tPresetBanksDesc * desc);    // once per process; the store lives as long
const tPresetBanksDesc * preset_banks_desc(const tPresetBanks * pb);

// notes §5: the editor's - where Add opens, and a bank moved to to (0: removed; -1, -1: all of them changed)
void preset_banks_set_hooks(tPresetBanks * pb, const char * (*startFolder)(void), void (*changed)(int bank, int to));

// notes §2: the store
bool preset_banks_refresh(tPresetBanks * pb);                                                    // re-read if the file changed; true if so
int preset_banks_banks(const tPresetBanks * pb);                                                 // as last refreshed
int preset_banks_count(const tPresetBanks * pb);                                                 // banks x bankSize
int preset_banks_capacity(const tPresetBanks * pb);                                              // maxBanks x bankSize
const uint8_t * preset_banks_single(const tPresetBanks * pb, int number);                        // out of range: the first
const char * preset_banks_name(const tPresetBanks * pb, int number);
bool preset_banks_copy(const tPresetBanks * pb, int number, uint8_t * out);                      // any thread; false: none, or being written
int preset_banks_extra(const tPresetBanks * pb, int number);                                     // notes §9: any thread; 1 unless stored with more
bool preset_banks_store(tPresetBanks * pb, int number, const uint8_t * single);
bool preset_banks_store_run(tPresetBanks * pb, int number, const uint8_t * singles, int count);  // from number on, adding the banks it needs; written once
bool preset_banks_store_extra(tPresetBanks * pb, int number, const uint8_t * single, int extra); // notes §9
bool preset_banks_store_all(tPresetBanks * pb, const uint8_t * singles, int count);              // count sounds from the first
bool preset_banks_move(tPresetBanks * pb, int bank, int to);                                     // notes §3
bool preset_banks_remove(tPresetBanks * pb, int bank);                                           // notes §3
bool preset_banks_write_file(tPresetBanks * pb, const char * path);                              // every bank, as one file
int preset_banks_write_folder(tPresetBanks * pb, const char * folder);                           // notes §8: a file each; how many
// notes §4: sounds from a file, or every .syx and .mid in a folder in name order, laid out from out's first slot
int preset_banks_read(const tPresetBanks * pb, const char * path, bool folder, uint8_t * out, int capacity, bool fromFirstBank);
// notes §4: the instrument's own banks (minBanks x bankSize sounds in out) as a file or folder has them, the rest Init;
// how many sounds it had
int preset_banks_import(const tPresetBanks * pb, const char * path, bool folder, uint8_t * out);

// notes §6: names
void preset_banks_letters(int bank, char * out, size_t len);                             // 1 "A" .. 26 "Z", 27 "AA" ...
void preset_banks_bank_label(const tPresetBanks * pb, int bank, char * out, size_t len); // "A" or "1"
int preset_banks_follow(int number, int bankSize, int bank, int to);                     // notes §5: where a preset number went

// notes §7: the menus and their confirms; main thread
void preset_banks_add(tPresetBanks * pb, bool folder);                                            // after the last bank
void preset_banks_export_folder(tPresetBanks * pb);                                               // notes §8
tMenuItem * preset_banks_menu(tPresetBanks * pb, tRgb colour, tRgb disabled, uint32_t * columns); // the Banks flyout

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_PRESET_BANKS_H__
