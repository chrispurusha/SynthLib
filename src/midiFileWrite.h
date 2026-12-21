/*
 * SynthLib - a Standard MIDI File of one track, written for a pattern dragged out as a clip.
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
// Notes: Docs/code-notes/midiFileWrite.c.md - "// notes §k" refers there.

#ifndef MIDI_FILE_WRITE_H
#define MIDI_FILE_WRITE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MFW_PPQ    (96)   // ticks a beat

typedef struct {
    uint32_t tick;
    uint8_t  status, data1, data2;   // a channel message: note on or off, or a controller
} tMfwEvent;

// notes §1: sorted here (stable; at one tick offs, then controllers, then ons), the clip ends at endTick
bool mfw_write(const char * path, tMfwEvent * events, size_t count, double tempo, uint32_t endTick, const char * name);
// notes §2: $TMPDIR/<folder>/<name>.mid, made safe for a file name, into out
bool mfw_temp_path(const char * folder, const char * name, char * out, size_t len);

#endif // MIDI_FILE_WRITE_H
