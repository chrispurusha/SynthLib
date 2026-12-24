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

#ifndef __SYNTHLIB_LIBRARIAN_MODEL_H__
#define __SYNTHLIB_LIBRARIAN_MODEL_H__

#include "synthlibLibrarian.h"

#ifdef __cplusplus
extern "C" {
#endif

// The librarian's own two halves: what it holds and does (synthlibLibrarian.c), and its window (synthlibLibrarianDraw.c)

#define LIBRARIAN_PRESET_MAX    (4096)      // the longest preset, in bytes

typedef enum {
    eLibrarianIdle,
    eLibrarianReading,
    eLibrarianChecking,           // notes §4: reading what a write would replace
    eLibrarianAsking,
    eLibrarianWriting,
    eLibrarianVerifying,
} tLibrarianStep;

typedef struct {
    bool known;                   // read from the instrument, or put there by the user
    bool silent;                  // it did not answer
    bool changed;                 // differs from what the instrument has
    char label[16];
    char name[64];
    int  twin;                    // the first preset holding the same sound, 0 none
} tLibrarianPlace;

bool librarian_init(const tSynthLibLibrarianDesc * desc, const tSynthLibPluginDesc * plugin, void * inst);
const tSynthLibLibrarianDesc * librarian_desc(void);
int librarian_places(void);
void librarian_place(int at, tLibrarianPlace * out);
int librarian_changes(void);
bool librarian_writable(int at);

int librarian_presets(void);                                       // those that can be stored over; more may follow them
int librarian_presets_shown(void);
int librarian_presets_capacity(void);
void librarian_preset(int number, char * label, size_t labelLen, char * name, size_t nameLen);

// Edits, all to the copy; places from 0, presets from 1. notes §3
void librarian_to_instrument(int preset, int at, int count);
void librarian_swap(int from, int to, int count);
void librarian_rename(int at, const char * name);
void librarian_undo(int from, int count);
bool librarian_open_file(const char * path);
bool librarian_save_file(const char * path, int from, int count);  // the places known there
bool librarian_to_presets(int at, int preset, int count);          // straight into the presets; whoever calls it has asked
bool librarian_rename_preset(int number, const char * name);

bool librarian_get(int at, uint8_t * preset);                                            // in the presets' form; false when not known
void librarian_get_preset(int number, uint8_t * preset);
int librarian_differences(const uint8_t * a, const uint8_t * b, char * out, size_t len); // notes §6

// The instrument. notes §4
void librarian_read(int from, int count);
void librarian_write(void);
void librarian_stop(void);
void librarian_tick(void);
tLibrarianStep librarian_step(void);
void librarian_remaining(char * out, size_t len);                  // "12 of 128, 2 minutes left"
double librarian_progress(void);                                   // 0-1, below 0 when nothing runs
const char * librarian_message(bool * bad);

// The window's platform half
void synthlib_librarian_ask_name(const char * title, const char * name, uint32_t length, void (*done)(const char * name));
void synthlib_librarian_ask_open(void ( *done )(const char * path));
void synthlib_librarian_ask_save(const char * suggestion, void (*done)(const char * path));
void synthlib_librarian_quit(void);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_LIBRARIAN_MODEL_H__
