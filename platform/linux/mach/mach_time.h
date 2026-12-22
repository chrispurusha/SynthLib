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

// Linux's stand-in for <mach/mach_time.h>: the same clock as CoreAudio/HostTime.h beside it, as on the Mac.

#ifndef __SYNTHLIB_LINUX_MACH_TIME_H__
#define __SYNTHLIB_LINUX_MACH_TIME_H__

#include <CoreAudio/HostTime.h>

static inline uint64_t mach_absolute_time(void) {
    return AudioGetCurrentHostTime();
}

#endif // __SYNTHLIB_LINUX_MACH_TIME_H__
