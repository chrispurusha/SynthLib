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

#ifndef __SYNTHLIB_FONT_LINUX_H__
#define __SYNTHLIB_FONT_LINUX_H__

#if defined (__linux__)

#ifdef __cplusplus
extern "C" {
#endif

// The interface font on Linux: Arial if it is installed, else Liberation Sans, which has Arial's metrics, else
// DejaVu Sans. Never NULL; the first path if none is there, for the loader to report.
const char * synthlib_linux_font_path(void);

#ifdef __cplusplus
}
#endif

#endif // __linux__

#endif // __SYNTHLIB_FONT_LINUX_H__
