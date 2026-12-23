/*
 * SynthLib - the old sound left to ring out under the new one when a preset changes.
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
// Notes: Docs/code-notes/synthlibTails.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_TAILS_H__
#define __SYNTHLIB_TAILS_H__

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

// notes §1: the plug-in keeps two voices or engines; this says when one becomes the tail, and when the tail is over
typedef struct {
    atomic_bool wanted;   // the main thread waits for the audio thread to take the tail
    bool        on;       // a tail plays
    bool        stopping; // notes §2: another waits for its place
    float       gain;
    uint32_t    quiet;    // samples under the floor
} tSynthLibTails;

void synthlib_tails_init(tSynthLibTails * t);

// Main thread, before a preset's values move: returns once the old sound is put aside, or after a timeout
void synthlib_tails_begin(tSynthLibTails * t);

// Audio thread. ready: may a tail be taken now? One still playing starts to fade, so ask again next block
bool synthlib_tails_wanted(tSynthLibTails * t);
bool synthlib_tails_ready(tSynthLibTails * t);
void synthlib_tails_start(tSynthLibTails * t);   // the plug-in has put the old sound aside
void synthlib_tails_none(tSynthLibTails * t);    // nothing sounds: the values may move at once

// Adds a block of the tail to out (a NULL channel is skipped); false once it is over: silent for `silence` seconds, or faded
bool synthlib_tails_add(tSynthLibTails * t, float *const * out, const float *const * tail, uint32_t channels, uint32_t frames,
                        double rate, double silence);

#endif // __SYNTHLIB_TAILS_H__
