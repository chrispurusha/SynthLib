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

#if defined (__linux__) && !defined (_GNU_SOURCE)
#define _GNU_SOURCE    // dladdr
#endif

#include <stdio.h>
#include <stdlib.h>

#include "synthlibPluginFiles.h"

#if defined (_WIN32)

bool synthlib_plugin_library_dir(const void * symbol, int up, char * out, size_t len) {
    (void)symbol;
    (void)up;
    (void)out;
    (void)len;
    return false;
}

bool synthlib_plugin_user_bank(const void * symbol, int up, const char * folder, const char * name, char * out, size_t len) {
    (void)symbol;
    (void)up;
    (void)folder;
    (void)name;
    (void)out;
    (void)len;
    return false;
}

bool synthlib_plugin_user_file(const void * symbol, int up, const char * folder, const char * file, char * out, size_t len) {
    return synthlib_plugin_user_bank(symbol, up, folder, file, out, len);
}

#else

#include <dirent.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define READ_ME    "Read Me.txt"

bool synthlib_plugin_library_dir(const void * symbol, int up, char * out, size_t len) {
    Dl_info info;

    if ((len == 0) || (dladdr((void *)symbol, &info) == 0) || (info.dli_fname == NULL)) {
        return false;
    }
    snprintf(out, len, "%s", info.dli_fname);

    for (int i = 0; i < up; i++) {
        char * slash = strrchr(out, '/');

        if (slash == NULL) {
            return false;
        }
        *slash = '\0';
    }

    return out[0] != '\0';
}

// notes §2: once a process, and never over what is there - the user may have edited it
static void make_folder(const char * dir, const char * name) {
    static atomic_bool made;
    char               path[1024];
    FILE *             f;

    if (atomic_exchange(&made, true)) {
        return;
    }
    (void)mkdir(dir, 0777);
    snprintf(path, sizeof(path), "%s/" READ_ME, dir);

    if ((access(path, F_OK) == 0) || ((f = fopen(path, "wx")) == NULL)) {
        return;
    }
    fprintf(f, "Put a bank of sounds here for a plug-in, named after it: %s.syx for %s, and so on.\n\n"
            "A bank is a SysEx file of the instrument's sound dumps: the desktop plug-in's own presets file, a bank\n"
            "dumped from the instrument, or one from the web. The plug-in reads it in place of the bank it came with;\n"
            "reload the plug-in, or restart, to see it. Remove the file to go back. Updating a plug-in never touches\n"
            "this folder.\n", name, name);
    fclose(f);
}

static bool find_file(const char * dir, const char * want, char * out, size_t len) {   // notes §2: any case - the drive may be case-sensitive
    DIR *           d     = opendir(dir);
    struct dirent * e;
    bool            found = false;

    if (d == NULL) {
        return false;
    }

    while (!found && ((e = readdir(d)) != NULL)) {
        if (strcasecmp(e->d_name, want) == 0) {
            snprintf(out, len, "%s/%s", dir, e->d_name);
            found = true;
        }
    }
    closedir(d);
    return found;
}

bool synthlib_plugin_user_bank(const void * symbol, int up, const char * folder, const char * name, char * out, size_t len) {
    char dir[1024], want[256];

    if (!synthlib_plugin_library_dir(symbol, up, dir, sizeof(dir))) {
        return false;
    }
    strncat(dir, "/", sizeof(dir) - strlen(dir) - 1);
    strncat(dir, folder, sizeof(dir) - strlen(dir) - 1);
    make_folder(dir, name);
    snprintf(want, sizeof(want), "%s.syx", name);
    return find_file(dir, want, out, len);
}

bool synthlib_plugin_user_file(const void * symbol, int up, const char * folder, const char * file, char * out, size_t len) {
    char dir[1024];

    if (!synthlib_plugin_library_dir(symbol, up, dir, sizeof(dir))) {
        return false;
    }
    strncat(dir, "/", sizeof(dir) - strlen(dir) - 1);
    strncat(dir, folder, sizeof(dir) - strlen(dir) - 1);
    return find_file(dir, file, out, len);
}
#endif

// ---- a product's own files - notes §3 ---------------------------------------------------------------------

#if defined (__linux__) && !defined (SYNTHLIB_NO_EDITOR)   // a Linux desktop, not the MPC
#define SETTINGS    ".config"
#else
#define SETTINGS    "Library/Application Support"
#endif

const char * synthlib_plugin_settings_path(const char * product, const char * file, char * out, size_t len) {
    const char * home = getenv("HOME");

    snprintf(out, len, "%s/" SETTINGS "/%s/%s", (home != NULL) ? home : "", product, file);
    return out;
}

#if defined (__linux__) && defined (SYNTHLIB_NO_EDITOR)

// the MPC: the library is <drive>/VST2 Plugins/<folder>/VST/
const char * synthlib_plugin_presets_path(const char * driveFolder, const char * product, const char * file, char * out, size_t len) {
    const void * here = (const void *)synthlib_plugin_presets_path;
    char         dir[1024];

    if (synthlib_plugin_user_bank(here, 4, driveFolder, product, out, len)) {
        return out;
    }

    if (synthlib_plugin_library_dir(here, 2, dir, sizeof(dir))) {
        snprintf(out, len, "%s/Content/%s", dir, file);
    } else {
        snprintf(out, len, "%s", "");
    }
    return out;
}
#else

const char * synthlib_plugin_presets_path(const char * driveFolder, const char * product, const char * file, char * out, size_t len) {
    (void)driveFolder;
    return synthlib_plugin_settings_path(product, file, out, len);
}
#endif
