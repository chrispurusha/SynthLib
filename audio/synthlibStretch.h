/*
 * SynthLib - time stretching that leaves the attacks alone.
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
// Notes: Docs/code-notes/synthlibStretch.c.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_STRETCH_H__
#define __SYNTHLIB_STRETCH_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {                     // what a sound is, which says how long a frame it is stretched in. notes §4
    eSynthLibMaterialAuto,         // judged by the sound itself
    eSynthLibMaterialDrums,
    eSynthLibMaterialSolo,         // one voice or one note at a time
    eSynthLibMaterialTonal,        // chords, basses, pianos
    eSynthLibMaterialPad,          // long and slow, with nothing struck in it
    eSynthLibMaterialCount
} tSynthLibMaterial;

typedef struct {
    const float * left, * right;   // the same pointer for mono, which halves the work. The caller's, for as long as it is used
    int64_t       frames;
    double        rate;
    double        frame;           // seconds, from synthlib_stretch_frames; 0: Auto's in a render, Tonal's as it plays. notes §4
    int           stride;          // samples from one frame to the next, as two sides kept together have 2; 0 is 1. notes §8
    int64_t       loopStart;       // as it plays only: from loopEnd on it is heard from here again, for ever ...
    int64_t       loopEnd;         // ... where this is above it. notes §8
} tSynthLibSound;

// ---- a whole sound at once: notes §7 ---------------------------------------------------------------------------------

// Not the audio thread. The sound from frame from on made to last exactly outFrames at outRate, every frequency times pitch. outRight NULL
// for mono. cancelled, which may be NULL, is asked now and then; true gives up, and false comes back
bool synthlib_stretch_render(const tSynthLibSound * sound, int64_t from, double outRate, double pitch, float * outLeft, float * outRight, uint32_t outFrames, bool (*cancelled)(void * user), void * user);

// ---- as it plays: notes §1 -------------------------------------------------------------------------------------------

typedef struct tSynthLibStretch tSynthLibStretch;

typedef struct {       // a place to go by between two attacks
    double file;       // frames
    double rest;       // of the player's own time, from there to where the end is due
} tSynthLibWayPoint;

// The frame that suits a sound taken as each material, in seconds. Not the audio thread. notes §4
void synthlib_stretch_frames(const float * left, const float * right, int64_t frames, double rate, double frame[eSynthLibMaterialCount]);

// Where its attacks are, in frames, rising: malloc'd, or NULL out of memory. Not the audio thread. notes §6
int32_t * synthlib_stretch_attacks(const float * left, const float * right, int64_t frames, double rate, int * found);

tSynthLibStretch * synthlib_stretch_create(const tSynthLibSound * sound);   // NULL out of memory
void synthlib_stretch_destroy(tSynthLibStretch * s);

// For a sound read faster than it was made (synthlibBetween); the caller's, or NULL for the shared one
void synthlib_stretch_kernel(tSynthLibStretch * s, const float * kernel);

// The rest are for the audio thread.

// Another sound, before the next start: what it was made with says the most sides and the longest frame it has room for. notes §8
void synthlib_stretch_sound(tSynthLibStretch * s, const tSynthLibSound * sound);

// From frame pos of the sound, untouched until past the attack at from. notes §1
void synthlib_stretch_start(tSynthLibStretch * s, double pos, double from);

// To arrive at the frame end after so many frames heard: asked for once, soon after the start
void synthlib_stretch_aim(tSynthLibStretch * s, double end, double length);

// ... by way of these, which stay the caller's; unit: output frames to one of the player's own time, as the tempo is now
void synthlib_stretch_by(tSynthLibStretch * s, const tSynthLibWayPoint * points, int count);
void synthlib_stretch_unit(tSynthLibStretch * s, double unit);

// The next sound, step frames on from the last; left: how many frames of it are still to be heard before end is due
void synthlib_stretch_read(tSynthLibStretch * s, double step, double left, float * l, float * r);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_STRETCH_H__
