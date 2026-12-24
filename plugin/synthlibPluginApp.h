/*
 * SynthLib - shared code for Chris Purusha's applications and plug-ins.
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
// Notes: Docs/code-notes/synthlibPluginApp.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_PLUGIN_APP_H__
#define __SYNTHLIB_PLUGIN_APP_H__

#include "synthlibLibrarian.h"

#ifdef __cplusplus
extern "C" {
#endif

// The whole of a stand-alone application around the plug-in linked with it: its main() is a call of this. librarian: NULL
// for an instrument with no storage to look after. macOS
int synthlib_app_main(const tSynthLibLibrarianDesc * librarian);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_PLUGIN_APP_H__
