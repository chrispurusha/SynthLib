/*
 * SynthLib - audio files: a WAV or AIFF read to floats, and a sound taken to another rate.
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
// Notes: Docs/code-notes/audioFile.c.md - "// notes §k" refers there.

#ifndef SYNTHLIB_AUDIO_FILE_H
#define SYNTHLIB_AUDIO_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {   // mono
    float *  data;
    uint32_t frames;
    double   rate;
} tAudioFile;

bool audio_file_is_one(const char * name);                                                                             // by its extension
bool audio_file_load(const char * path, double maxSeconds, tAudioFile * out, char * error, size_t errorLength);        // notes §1; false: why, in error
void audio_file_free(tAudioFile * file);
float * audio_resample(const float * in, uint32_t frames, double fromRate, double toRate, uint32_t * outFrames);       // notes §2: malloc'd; NULL out of memory

#endif
