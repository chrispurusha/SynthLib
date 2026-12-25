/*
 * SynthLib - files a plug-in finds beside its own library.
 *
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
// Notes: Docs/code-notes/synthlibPluginFiles.md - "// notes §k" refers there.

#ifndef SYNTHLIB_PLUGIN_FILES_H
#define SYNTHLIB_PLUGIN_FILES_H

#include <stdbool.h>
#include <stddef.h>

// notes §1: the folder 'up' levels above the library holding 'symbol' (1 = the library's own folder)
bool synthlib_plugin_library_dir(const void * symbol, int up, char * out, size_t len);

// notes §2: <that folder>/<folder>/<name>.syx (any case) if the user put one there; the folder and a read-me are made
// on the first call when missing, so the user finds where to put it
bool synthlib_plugin_user_bank(const void * symbol, int up, const char * folder, const char * name, char * out, size_t len);

// the same folder, any file in it by its whole name (any case); nothing is made
bool synthlib_plugin_user_file(const void * symbol, int up, const char * folder, const char * file, char * out, size_t len);

// notes §3: a product's own file in the user's settings; out
const char * synthlib_plugin_settings_path(const char * product, const char * file, char * out, size_t len);
// notes §3: where a product's file of presets is on this system; driveFolder: the user's banks on an MPC drive (§2); out,
// "" if nowhere
const char * synthlib_plugin_presets_path(const char * driveFolder, const char * product, const char * file, char * out, size_t len);

#endif
