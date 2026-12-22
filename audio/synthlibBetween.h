/*
 * SynthLib - reading a sound between its samples.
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
// Notes: Docs/code-notes/synthlibBetween.c.md

#ifndef __SYNTHLIB_BETWEEN_H__
#define __SYNTHLIB_BETWEEN_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_BETWEEN_TAPS    (32)

void synthlib_between_prepare(void);   // before the first read, which may be the audio thread's

// A kernel that keeps this much of the band, for a sound read faster than it was made; into old if there is one
float * synthlib_between_kernel(float * old, double band);

// Silence outside the sound. kernel NULL: the shared one, which copies where pos is whole
void synthlib_between_read(const float * kernel, const float * left, const float * right, int64_t frames, double pos, float * l, float * r);

// The same of a ring of mask + 1 samples, a power of two
void synthlib_between_ring(const float * kernel, const float * left, const float * right, int64_t mask, double pos, float * l, float * r);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_BETWEEN_H__
