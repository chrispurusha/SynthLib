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
// Notes: Docs/code-notes/presetBanks.c.md - "// notes §k" refers there.

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "presetBanks.h"
#include "presetBanksPrivate.h"

#ifdef _WIN32
#include <direct.h>
#define make_folder(path)    _mkdir(path)
#else
#define make_folder(path)    mkdir((path), 0755)
#endif

#define MAX_FOLDER_FILES    (4096)

size_t preset_banks_sound_size(const tPresetBanks * pb) {
    return pb->desc.singleLength;
}

uint8_t * preset_banks_slot(const tPresetBanks * pb, uint8_t * base, int index) {
    return base + ((size_t)index * preset_banks_sound_size(pb));
}

tPresetBanks * preset_banks_create(const tPresetBanksDesc * desc) {
    tPresetBanks * pb       = calloc(1, sizeof(*pb));
    size_t         capacity = (size_t)desc->maxBanks * desc->bankSize;

    pb->desc     = *desc;
    pb->presets  = calloc(capacity, desc->singleLength);
    pb->names    = calloc(capacity, desc->nameLength + 1u);
    pb->found    = calloc(capacity, desc->singleLength);
    pb->incoming = calloc(capacity, desc->singleLength);
    pb->menu     = calloc(desc->maxBanks + 1u, sizeof(tMenuItem));
    pb->deeds    = calloc((size_t)desc->maxBanks * 6u, sizeof(tMenuItem));
    pb->labels   = calloc(desc->maxBanks, LABEL_LENGTH);
    pb->banks    = (int)desc->minBanks;
    return pb;
}

const tPresetBanksDesc * preset_banks_desc(const tPresetBanks * pb) {
    return &pb->desc;
}

// ---- the store - notes §2 ---------------------------------------------------------------------------------

int preset_banks_banks(const tPresetBanks * pb) {
    return pb->banks;
}

int preset_banks_count(const tPresetBanks * pb) {
    return pb->banks * (int)pb->desc.bankSize;
}

int preset_banks_capacity(const tPresetBanks * pb) {
    return (int)(pb->desc.maxBanks * pb->desc.bankSize);
}

// whole banks for count sounds, never fewer than the instrument's
int preset_banks_banks_for(const tPresetBanks * pb, int count) {
    int size  = (int)pb->desc.bankSize;
    int banks = (count + size - 1) / size;

    return (banks < (int)pb->desc.minBanks) ? (int)pb->desc.minBanks : ((banks > (int)pb->desc.maxBanks) ? (int)pb->desc.maxBanks : banks);
}

// slots past what was found are Init, up to the end of its bank, and each is addressed to its own place
static void fill_and_address(const tPresetBanks * pb, uint8_t * singles, int found) {
    int slots = preset_banks_banks_for(pb, found) * (int)pb->desc.bankSize;

    for (int i = 0; i < slots; i++) {
        if (i >= found) {
            pb->desc.initSingle(preset_banks_slot(pb, singles, i));
        }
        pb->desc.address(preset_banks_slot(pb, singles, i), i + 1);
    }
}

static void name_all(tPresetBanks * pb) {
    for (int i = 0; i < preset_banks_count(pb); i++) {
        pb->desc.name(preset_banks_slot(pb, pb->presets, i), pb->names + ((size_t)i * (pb->desc.nameLength + 1u)));
    }
}

static time_t file_modified(const tPresetBanks * pb) {
    struct stat st;

    return (stat(pb->desc.path(), &st) == 0) ? st.st_mtime : 0;
}

static void read_presets(tPresetBanks * pb) {
    int count = pb->desc.readFile(pb->desc.path(), pb->found, preset_banks_capacity(pb));
    int banks = preset_banks_banks_for(pb, count);

    fill_and_address(pb, pb->found, count);
    memcpy(pb->presets, pb->found, (size_t)banks * pb->desc.bankSize * preset_banks_sound_size(pb));
    pb->banks = banks;
    name_all(pb);
}

bool preset_banks_refresh(tPresetBanks * pb) {
    time_t modified = file_modified(pb);

    if (pb->read && (modified == pb->modified)) {
        return false;
    }
    pb->read     = true;
    pb->modified = modified;
    read_presets(pb);
    return true;
}

const uint8_t * preset_banks_single(const tPresetBanks * pb, int number) {
    return preset_banks_slot(pb, pb->presets, ((number >= 1) && (number <= preset_banks_count(pb))) ? (number - 1) : 0);
}

const char * preset_banks_name(const tPresetBanks * pb, int number) {
    if ((number < 1) || (number > preset_banks_count(pb))) {
        return "";
    }
    return pb->names + ((size_t)(number - 1) * (pb->desc.nameLength + 1u));
}

static bool write_all(const tPresetBanks * pb, const char * path) {
    FILE * f = fopen(path, "wb");
    size_t n = (size_t)preset_banks_count(pb);
    bool   ok;

    if (f == NULL) {
        return false;
    }
    ok = fwrite(pb->presets, preset_banks_sound_size(pb), n, f) == n;
    return (fclose(f) == 0) && ok;
}

// the folders above the file first, as mkdir -p
static void make_folders(const char * path) {
    char folder[1024];

    snprintf(folder, sizeof(folder), "%s", path);

    for (char * p = folder + 1; *p != '\0'; p++) {
        if ((*p == '/') || (*p == '\\')) {
            char was = *p;

            *p = '\0';
            make_folder(folder);
            *p = was;
        }
    }
}

static bool write_presets(tPresetBanks * pb) {
    bool ok;

    make_folders(pb->desc.path());
    ok           = write_all(pb, pb->desc.path());
    pb->modified = file_modified(pb);
    name_all(pb);
    return ok;
}

bool preset_banks_store(tPresetBanks * pb, int number, const uint8_t * single) {
    (void)preset_banks_refresh(pb);   // another instance's store is kept

    if ((number < 1) || (number > preset_banks_count(pb))) {
        return false;
    }
    memcpy(preset_banks_slot(pb, pb->presets, number - 1), single, preset_banks_sound_size(pb));
    pb->desc.address(preset_banks_slot(pb, pb->presets, number - 1), number);
    return write_presets(pb);
}

bool preset_banks_store_all(tPresetBanks * pb, const uint8_t * singles, int count) {
    count     = (count > preset_banks_capacity(pb)) ? preset_banks_capacity(pb) : ((count < 0) ? 0 : count);
    memmove(pb->presets, singles, (size_t)count * preset_banks_sound_size(pb));
    fill_and_address(pb, pb->presets, count);
    pb->banks = preset_banks_banks_for(pb, count);
    pb->read  = true;
    return write_presets(pb);
}

bool preset_banks_write_file(tPresetBanks * pb, const char * path) {
    (void)preset_banks_refresh(pb);
    return write_all(pb, path);
}

// ---- moving and removing - notes §3 -----------------------------------------------------------------------

bool preset_banks_move(tPresetBanks * pb, int bank, int to) {
    size_t    size = (size_t)pb->desc.bankSize * preset_banks_sound_size(pb);
    uint8_t * held;

    (void)preset_banks_refresh(pb);

    if ((bank < 1) || (bank > pb->banks) || (to < 1) || (to > pb->banks)) {
        return false;
    }

    if (bank == to) {
        return true;
    }
    held = pb->found;   // free between reads, on the main thread
    memcpy(held, pb->presets + ((size_t)(bank - 1) * size), size);

    if (to < bank) {
        memmove(pb->presets + ((size_t)to * size), pb->presets + ((size_t)(to - 1) * size), (size_t)(bank - to) * size);
    } else {
        memmove(pb->presets + ((size_t)(bank - 1) * size), pb->presets + ((size_t)bank * size), (size_t)(to - bank) * size);
    }
    memcpy(pb->presets + ((size_t)(to - 1) * size), held, size);
    fill_and_address(pb, pb->presets, preset_banks_count(pb));
    return write_presets(pb);
}

bool preset_banks_remove(tPresetBanks * pb, int bank) {
    size_t size = (size_t)pb->desc.bankSize * preset_banks_sound_size(pb);
    int    count;

    (void)preset_banks_refresh(pb);

    if ((bank < 1) || (bank > pb->banks)) {
        return false;
    }
    memmove(pb->presets + ((size_t)(bank - 1) * size), pb->presets + ((size_t)bank * size), (size_t)(pb->banks - bank) * size);
    count     = (pb->banks - 1) * (int)pb->desc.bankSize;
    pb->banks = preset_banks_banks_for(pb, count);
    fill_and_address(pb, pb->presets, count);
    return write_presets(pb);
}

// ---- reading files - notes §4 -----------------------------------------------------------------------------

static bool sound_file_name(const char * name) {
    size_t n = strlen(name);

    return (name[0] != '.') && (n > 4) && ((strcasecmp(name + n - 4, ".syx") == 0) || (strcasecmp(name + n - 4, ".mid") == 0));
}

static int by_name(const void * a, const void * b) {
    return strcasecmp(*(const char *const *)a, *(const char *const *)b);
}

static int read_folder(const tPresetBanks * pb, const char * folder, uint8_t * out, int capacity) {
    const char **   names = calloc(MAX_FOLDER_FILES, sizeof(*names));
    int             files = 0, count = 0;
    DIR *           dir   = opendir(folder);
    struct dirent * e;
    char            path[2048];

    if ((dir == NULL) || (names == NULL)) {
        if (dir != NULL) {
            closedir(dir);
        }
        free(names);
        return 0;
    }

    while (((e = readdir(dir)) != NULL) && (files < MAX_FOLDER_FILES)) {
        if (sound_file_name(e->d_name)) {
            names[files++] = strdup(e->d_name);
        }
    }
    closedir(dir);
    qsort(names, (size_t)files, sizeof(names[0]), by_name);

    for (int i = 0; i < files; i++) {
        if ((names[i] != NULL) && (count < capacity)) {
            snprintf(path, sizeof(path), "%s/%s", folder, names[i]);
            count += pb->desc.readFile(path, preset_banks_slot(pb, out, count), capacity - count);
        }
        free((void *)names[i]);
    }

    free(names);
    return count;
}

int preset_banks_read(const tPresetBanks * pb, const char * path, bool folder, uint8_t * out, int capacity, bool fromFirstBank) {
    int count;

    if (capacity <= 0) {
        return 0;
    }

    if (pb->desc.arrange == NULL) {
        return folder ? read_folder(pb, path, out, capacity) : pb->desc.readFile(path, out, capacity);
    }
    count = folder ? read_folder(pb, path, pb->found, preset_banks_capacity(pb)) : pb->desc.readFile(path, pb->found, preset_banks_capacity(pb));
    return (count > 0) ? pb->desc.arrange(pb->found, count, out, capacity, fromFirstBank) : 0;
}

// ---- names - notes §6 -------------------------------------------------------------------------------------

void preset_banks_letters(int bank, char * out, size_t len) {
    char reversed[8];
    int  n = 0;

    if (len == 0) {
        return;
    }

    for (int b = (bank < 1) ? 1 : bank; (b > 0) && (n < 7); b = (b - 1) / 26) {
        reversed[n++] = (char)('A' + ((b - 1) % 26));
    }

    out[0] = '\0';

    for (int i = 0; (i < n) && ((size_t)i + 1 < len); i++) {
        out[i]     = reversed[n - 1 - i];
        out[i + 1] = '\0';
    }
}

void preset_banks_bank_label(const tPresetBanks * pb, int bank, char * out, size_t len) {
    if (pb->desc.numberedBanks) {
        snprintf(out, len, "%d", bank);
    } else {
        preset_banks_letters(bank, out, len);
    }
}

int preset_banks_follow(int number, int bankSize, int bank, int to) {
    int b = (number > 0) ? (((number - 1) / bankSize) + 1) : 0;
    int p = (number > 0) ? ((number - 1) % bankSize) : 0;

    if (b == 0) {
        return 0;
    }

    if (to == 0) {   // removed
        return (b == bank) ? 0 : ((b > bank) ? (number - bankSize) : number);
    }

    if (b == bank) {
        b = to;
    } else if ((bank < b) && (b <= to)) {
        b--;
    } else if ((to <= b) && (b < bank)) {
        b++;
    }
    return ((b - 1) * bankSize) + p + 1;
}
