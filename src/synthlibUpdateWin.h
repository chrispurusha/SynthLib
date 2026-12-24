/*
 * SynthLib - common library for synthesizer editor applications.
 *
 * Copyright (C) 2026 Chris Turner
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
// Notes: Docs/code-notes/synthlibUpdate.md, §9 and §10

#ifndef __SYNTHLIB_UPDATE_WIN_H__
#define __SYNTHLIB_UPDATE_WIN_H__

#if defined (_WIN32)

#include <stddef.h>

// GET an https URL on the calling thread; free() what it returns, NULL when it could not be had. to above 0 asks for the
// bytes from..to only, and NULL then also means that the server would not send a part.
char * synthlib_win_fetch(const char * url, const char * userAgent, long from, long to, size_t * length);

#endif // _WIN32

#endif // __SYNTHLIB_UPDATE_WIN_H__
