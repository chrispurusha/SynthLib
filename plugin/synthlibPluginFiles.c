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

#if defined (__linux__)
#define _GNU_SOURCE    // dladdr
#endif

#include "synthlibPluginFiles.h"

#if defined (_WIN32)

bool synthlib_plugin_library_dir(const void * symbol, int up, char * out, size_t len) {
    (void)symbol; (void)up; (void)out; (void)len;
    return false;
}

bool synthlib_plugin_user_bank(const void * symbol, int up, const char * folder, const char * name, char * out, size_t len) {
    (void)symbol; (void)up; (void)folder; (void)name; (void)out; (void)len;
    return false;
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

bool synthlib_plugin_user_bank(const void * symbol, int up, const char * folder, const char * name, char * out, size_t len) {
    char            dir[1024], want[256];
    DIR *           d;
    struct dirent * e;
    bool            found = false;

    if (!synthlib_plugin_library_dir(symbol, up, dir, sizeof(dir))) {
        return false;
    }
    strncat(dir, "/", sizeof(dir) - strlen(dir) - 1);
    strncat(dir, folder, sizeof(dir) - strlen(dir) - 1);
    make_folder(dir, name);
    snprintf(want, sizeof(want), "%s.syx", name);

    if ((d = opendir(dir)) == NULL) {
        return false;
    }

    while (!found && ((e = readdir(d)) != NULL)) {   // notes §2: any case - the drive may be case-sensitive
        if (strcasecmp(e->d_name, want) == 0) {
            snprintf(out, len, "%s/%s", dir, e->d_name);
            found = true;
        }
    }
    closedir(d);
    return found;
}
#endif
