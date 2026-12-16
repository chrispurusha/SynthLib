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
// Notes: Docs/code-notes/synthlibTap.c.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_TAP_H__
#define __SYNTHLIB_TAP_H__

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_TAP_LENGTH    (8192)   // samples kept, a power of two

// notes §1: one point in a plug-in's signal, written by the audio thread and read by the panel, no lock
typedef struct {
    float            ring[SYNTHLIB_TAP_LENGTH];   // the mono sum, for the oscilloscope
    _Atomic uint32_t written;                     // samples ever written; the newest is written - 1
    _Atomic float    peakL, peakR;                // the largest since the panel last took them
    _Atomic float    period;                      // notes §2: samples per cycle of the lowest note, 0 for none yet
    _Atomic float    rate;                        // the samples' rate
    _Atomic uint32_t readAt;                      // notes §5: `written` when the panel last read; long ago = nobody watching
    float            scopeLevel;                  // the panel's own: the level the oscilloscope is scaled to (meterView notes §3)
    double           scopeLevelAt;                // when it was last set, in seconds
} tSynthLibTap;

void synthlib_tap_init(tSynthLibTap * tap, double rate);
void synthlib_tap_write(tSynthLibTap * tap, const float * left, const float * right, uint32_t frames);                                           // right may be NULL
void synthlib_tap_write_interleaved(tSynthLibTap * tap, const float * frames, uint32_t count, uint32_t channels, uint32_t left, uint32_t right); // notes §4
void synthlib_tap_note(tSynthLibTap * tap, double hz);                                                                                           // notes §2
void synthlib_tap_take_peaks(tSynthLibTap * tap, float * left, float * right);
bool synthlib_tap_sounding(const tSynthLibTap * tap);                                                                                            // notes §5: sound since the peaks were last taken
uint32_t synthlib_tap_read(const tSynthLibTap * tap, float * out, uint32_t count);                                                               // the newest `count`, oldest first

// notes §3: lowest held note, for synthlib_tap_note() - a plug-in passes every note on and off
typedef struct {
    uint64_t held[2];
} tSynthLibHeldNotes;

int synthlib_held_notes_change(tSynthLibHeldNotes * notes, int note, bool on);   // the lowest held after, or -1

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_TAP_H__
