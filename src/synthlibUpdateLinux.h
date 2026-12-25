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
// Notes: Docs/code-notes/synthlibUpdate.md, §12

#ifndef __SYNTHLIB_UPDATE_LINUX_H__
#define __SYNTHLIB_UPDATE_LINUX_H__

#if defined (__linux__)

#include <stddef.h>

// GET an https URL on the calling thread; free() what it returns, NULL when it could not be had. to above 0 asks for the
// bytes from..to only, and NULL then also means that the server would not send a part.
char * synthlib_linux_fetch(const char * url, const char * userAgent, long from, long to, size_t * length);

// Runs a program and waits for it: its exit code, or -1 when it could not start. in: its standard input, or NULL. out: its
// standard output, up to size - 1 bytes and ended with a 0, or NULL.
int synthlib_linux_run(const char *const * argv, const void * in, size_t inLength, char * out, size_t size);

// Gives a finished dialog its answer, on the thread that calls: synthlib_update_tick() does it
void synthlib_linux_dialogs_tick(void);

#endif // __linux__

#endif // __SYNTHLIB_UPDATE_LINUX_H__
