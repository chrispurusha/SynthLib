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

// Linux's stand-in for <CoreAudio/HostTime.h>: a host clock of nanoseconds on CLOCK_MONOTONIC. A Linux build puts
// SynthLib/platform/linux on its include path; nothing else sees this folder. Docs/code-notes/synthlibMidiTimedAlsa.c.md §1.

#ifndef __SYNTHLIB_LINUX_HOST_TIME_H__
#define __SYNTHLIB_LINUX_HOST_TIME_H__

#include <stdint.h>
#include <time.h>

static inline uint64_t AudioGetCurrentHostTime(void) {
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return ((uint64_t)t.tv_sec * 1000000000ull) + (uint64_t)t.tv_nsec;
}

static inline uint64_t AudioConvertHostTimeToNanos(uint64_t hostTime) {
    return hostTime;
}

static inline uint64_t AudioConvertNanosToHostTime(uint64_t nanos) {
    return nanos;
}

#endif // __SYNTHLIB_LINUX_HOST_TIME_H__
