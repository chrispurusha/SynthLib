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
// Notes: Docs/code-notes/soundFiles.c.md - "// notes §k" refers there.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sys/stat.h>

#include "soundFiles.h"

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define make_folder(path)      _mkdir(path)
#define move_over(from, to)    (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0)
#else
#define make_folder(path)      mkdir((path), 0755)
#define move_over(from, to)    (rename(from, to) == 0)
#endif

#define MAX_FILE_BYTES    (16 * 1024 * 1024)
#define MIDI_HEADER       (14)

typedef struct {
    tSoundMessage add;
    uint8_t *     sounds;
    int           count;
    int           capacity;
} tFound;

static void add_message(tFound * found, const uint8_t * m, size_t len) {
    found->count = found->add(m, len, found->sounds, found->count, found->capacity);
}

static void from_syx(const uint8_t * d, size_t n, tFound * found) {
    for (size_t i = 0; i < n; i++) {
        if (d[i] != 0xF0) {
            continue;
        }
        const uint8_t * end = memchr(&d[i], 0xF7, n - i);

        if (end == NULL) {
            return;
        }
        add_message(found, &d[i], (size_t)(end - &d[i]) + 1);
        i = (size_t)(end - d);
    }
}

static bool vlq(const uint8_t * d, size_t n, size_t * i, uint32_t * value) {
    *value = 0;

    for (int k = 0; (k < 4) && (*i < n); k++) {
        uint8_t b = d[(*i)++];

        *value = (*value << 7) | (b & 0x7Fu);

        if ((b & 0x80u) == 0) {
            return true;
        }
    }

    return false;
}

// notes §2: every SysEx event of a track; an F7 event continues the message before it
static void from_track(const uint8_t * d, size_t j, size_t end, uint8_t * pending, size_t longest, tFound * found) {
    size_t  have   = 0;
    bool    open   = false;
    uint8_t status = 0;

    while (j < end) {
        uint32_t delta, size;

        if (!vlq(d, end, &j, &delta) || (j >= end)) {
            return;
        }
        uint8_t  b = d[j];

        if (b == 0xFF) {
            j += 2;

            if (!vlq(d, end, &j, &size)) {
                return;
            }
            j += size;
        } else if ((b == 0xF0) || (b == 0xF7)) {
            j++;

            if (!vlq(d, end, &j, &size) || (j + size > end)) {
                return;
            }

            if (b == 0xF0) {
                pending[0] = 0xF0;
                have       = 1;
                open       = true;
            }

            if (open && (have + size > longest + 1)) {
                open = false;   // longer than any of the instrument's messages
            } else if (open) {
                memcpy(pending + have, &d[j], size);
                have += size;
            }
            j += size;

            if (open && (pending[have - 1] == 0xF7)) {
                add_message(found, pending, have);
                open = false;
            }
        } else {
            if ((b & 0x80u) != 0) {
                status = b;
                j++;
            }
            j += (((status & 0xF0u) == 0xC0u) || ((status & 0xF0u) == 0xD0u)) ? 1 : 2;
        }
    }
}

static void from_mid(const uint8_t * d, size_t n, size_t longest, tFound * found) {
    uint8_t * pending = malloc(longest + 1);
    size_t    i       = MIDI_HEADER;

    while ((pending != NULL) && (i + 8 <= n) && (found->count < found->capacity)) {
        uint32_t length = ((uint32_t)d[i + 4] << 24) | ((uint32_t)d[i + 5] << 16) | ((uint32_t)d[i + 6] << 8) | d[i + 7];
        size_t   start  = i + 8;
        size_t   end    = (start + length <= n) ? (start + length) : n;

        if (memcmp(&d[i], "MTrk", 4) == 0) {
            from_track(d, start, end, pending, longest, found);
        }
        i = end;
    }
    free(pending);
}

static uint8_t * whole_file(const char * path, size_t * n) {
    FILE *    f    = fopen(path, "rb");
    uint8_t * d    = NULL;
    long      size = 0;

    if (f == NULL) {
        return NULL;
    }

    if ((fseek(f, 0, SEEK_END) == 0) && ((size = ftell(f)) > 0) && (size <= MAX_FILE_BYTES) && (fseek(f, 0, SEEK_SET) == 0)) {
        d = malloc((size_t)size);
    }

    if ((d != NULL) && (fread(d, 1, (size_t)size, f) != (size_t)size)) {
        free(d);
        d = NULL;
    }
    fclose(f);
    *n = (size_t)size;
    return d;
}

int sound_file_read(const char * path, size_t longest, tSoundMessage add, tSoundFormat other, uint8_t * sounds, int capacity) {
    tFound    found = {.add = add, .sounds = sounds, .capacity = capacity};
    size_t    n     = 0;
    uint8_t * d     = whole_file(path, &n);
    int       count;

    if (d == NULL) {
        return 0;
    }
    count = (other != NULL) ? other(d, n, sounds, capacity) : -1;

    if (count < 0) {
        if ((n >= MIDI_HEADER) && (memcmp(d, "MThd", 4) == 0)) {
            from_mid(d, n, longest, &found);
        } else {
            from_syx(d, n, &found);
        }
        count = found.count;
    }
    free(d);
    return count;
}

bool sound_file_write(const char * path, const uint8_t * data, size_t n) {
    FILE * f = fopen(path, "wb");
    bool   ok;

    if (f == NULL) {
        return false;
    }
    ok = fwrite(data, 1, n, f) == n;
    return (fclose(f) == 0) && ok;
}

// the folders above the file first, as mkdir -p
void sound_file_make_folders(const char * path) {
    char folder[1024];

    snprintf(folder, sizeof(folder), "%s", path);

    for (char * p = folder; *p != '\0'; p++) {
        if ((p > folder) && ((*p == '/') || (*p == '\\'))) {
            char was = *p;

            *p = '\0';
            (void)make_folder(folder);
            *p = was;
        }
    }
}

// notes §4: through a temporary, so a failed write never leaves half a file
bool sound_file_replace(const char * path, const uint8_t * data, size_t n) {
    char temp[1100];

    if (path[0] == '\0') {
        return false;
    }
    snprintf(temp, sizeof(temp), "%s.tmp", path);

    if (!sound_file_write(temp, data, n)) {
        (void)remove(temp);
        return false;
    }
    return move_over(temp, path);
}
