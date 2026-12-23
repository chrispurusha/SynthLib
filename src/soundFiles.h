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
// Notes: Docs/code-notes/soundFiles.c.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_SOUND_FILES_H__
#define __SYNTHLIB_SOUND_FILES_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// notes §1: one whole SysEx message (F0 to F7) from a file; adds what it holds to sounds and answers the new count
typedef int (*tSoundMessage)(const uint8_t * m, size_t len, uint8_t * sounds, int count, int capacity);

// notes §3: a file that is neither .syx nor .mid; how many sounds, or -1 when it is not this format
typedef int (*tSoundFormat)(const uint8_t * d, size_t n, uint8_t * sounds, int capacity);

// Every sound in a .syx or a .mid, in file order; 0 if there are none. longest: the instrument's longest message;
// other: NULL if there is no other format
int sound_file_read(const char * path, size_t longest, tSoundMessage add, tSoundFormat other, uint8_t * sounds, int capacity);

bool sound_file_write(const char * path, const uint8_t * data, size_t n);
bool sound_file_replace(const char * path, const uint8_t * data, size_t n);   // notes §4: whole or not at all
void sound_file_make_folders(const char * path);                              // every folder above the file

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_SOUND_FILES_H__
