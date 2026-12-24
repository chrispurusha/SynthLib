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
#include "soundFiles.h"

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

    pb->desc       = *desc;
    pb->presets    = calloc(capacity, desc->singleLength);
    pb->names      = calloc(capacity, desc->nameLength + 1u);
    pb->found      = calloc(capacity, desc->singleLength);
    pb->incoming   = calloc(capacity, desc->singleLength);
    pb->menu       = calloc(desc->maxBanks + 1u, sizeof(tMenuItem));
    pb->deeds      = calloc((size_t)desc->maxBanks * 6u, sizeof(tMenuItem));
    pb->labels     = calloc(desc->maxBanks, LABEL_LENGTH);
    pb->generation = calloc(capacity, sizeof(*pb->generation));
    pb->extra      = calloc(capacity, sizeof(*pb->extra));
    pb->banks      = (int)desc->minBanks;
    return pb;
}

const tPresetBanksDesc * preset_banks_desc(const tPresetBanks * pb) {
    return &pb->desc;
}

void preset_banks_set_hooks(tPresetBanks * pb, const char * (*startFolder)(void), void (*changed)(int bank, int to)) {
    pb->startFolder = startFolder;
    pb->changed     = changed;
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

// notes §4: a sound's first byte is never 0, so a slot that starts with one is empty
void preset_banks_fill_gaps(const tPresetBanks * pb, uint8_t * sounds, int count) {
    for (int i = 0; i < count; i++) {
        if (preset_banks_slot(pb, sounds, i)[0] == 0) {
            pb->desc.initSingle(preset_banks_slot(pb, sounds, i));
        }
    }
}

// a preset changed: the audio thread may be copying it
static void put(tPresetBanks * pb, int index, const uint8_t * sound) {
    uint8_t * slot = preset_banks_slot(pb, pb->presets, index);

    if (memcmp(slot, sound, preset_banks_sound_size(pb)) != 0) {
        atomic_fetch_add(&pb->generation[index], 1);
        atomic_thread_fence(memory_order_release);
        memcpy(slot, sound, preset_banks_sound_size(pb));
        atomic_fetch_add(&pb->generation[index], 1);
        pb->desc.name(slot, pb->names + ((size_t)index * (pb->desc.nameLength + 1u)));
    }
}

// the first count sounds of next become the presets, with Init to the end of their bank, each addressed to its place
static void publish(tPresetBanks * pb, uint8_t * next, int count) {
    int banks = preset_banks_banks_for(pb, count);
    int slots = banks * (int)pb->desc.bankSize;

    for (int i = 0; i < slots; i++) {
        if (i >= count) {
            pb->desc.initSingle(preset_banks_slot(pb, next, i));
        }
        pb->desc.address(preset_banks_slot(pb, next, i), i + 1);
        put(pb, i, preset_banks_slot(pb, next, i));
    }

    atomic_store(&pb->banks, banks);
}

// a missing file is time 0, so one removed is seen as a change too
static struct timespec modified(const char * path) {
    struct timespec t = {0, 0};
    struct stat     st;

    if (stat(path, &st) == 0) {
#if defined (_WIN32)
        t.tv_sec = st.st_mtime;
#elif defined (__APPLE__)
        t        = st.st_mtimespec;
#else
        t        = st.st_mtim;
#endif
    }
    return t;
}

static bool same_time(struct timespec a, struct timespec b) {
    return (a.tv_sec == b.tv_sec) && (a.tv_nsec == b.tv_nsec);
}

static bool write_presets(tPresetBanks * pb);

static int read_presets(tPresetBanks * pb) {
    int       capacity = preset_banks_capacity(pb);
    uint8_t * scratch  = pb->incoming;
    int       count;

    if (!pb->desc.placedFile) {
        return pb->desc.readFile(pb->desc.path(), pb->found, capacity);
    }
    // pb->incoming may hold an Add that waits for its confirm, but a placed file's store has no room for one
    count = pb->desc.readFile(pb->desc.path(), scratch, capacity);
    memset(pb->found, 0, (size_t)capacity * preset_banks_sound_size(pb));
    count = (count > 0) ? pb->desc.arrange(scratch, count, pb->found, capacity, false) : 0;
    preset_banks_fill_gaps(pb, pb->found, count);
    return count;
}

// ---- a number beside each preset - notes §9 ---------------------------------------------------------------

static bool set_extra(tPresetBanks * pb, int index, int value) {
    uint8_t kept = (uint8_t)(((value > 1) && (value <= pb->desc.extraMax)) ? value : 0);

    return atomic_exchange(&pb->extra[index], kept) != kept;
}

static bool write_extra(tPresetBanks * pb) {
    int    count = preset_banks_count(pb), n = 0;
    size_t room = (size_t)count * 16u;
    char * text = malloc(room);
    bool   ok   = false;

    for (int i = 0; (text != NULL) && (i < count); i++) {
        n += snprintf(text + n, room - (size_t)n, "%03d %d\n", i + 1, preset_banks_extra(pb, i + 1));
    }

    if (text != NULL) {
        sound_file_make_folders(pb->desc.extraPath());
        ok = sound_file_replace(pb->desc.extraPath(), (const uint8_t *)text, (size_t)n);
    }
    free(text);
    pb->extraModified = modified(pb->desc.extraPath());
    return ok;
}

// a preset with no line is 1; read whole before any is set, for the audio thread
static void read_extra(tPresetBanks * pb) {
    FILE *    f     = fopen(pb->desc.extraPath(), "r");
    uint8_t * found = calloc((size_t)preset_banks_capacity(pb), 1);
    int       number, value;

    while ((f != NULL) && (found != NULL) && (fscanf(f, "%d %d", &number, &value) == 2)) {
        if ((number >= 1) && (number <= preset_banks_count(pb)) && (value >= 1) && (value <= pb->desc.extraMax)) {
            found[number - 1] = (uint8_t)value;
        }
    }

    for (int i = 0; (found != NULL) && (i < preset_banks_count(pb)); i++) {
        (void)set_extra(pb, i, found[i]);
    }

    free(found);
    pb->extraModified = modified(pb->desc.extraPath());

    if (f != NULL) {
        fclose(f);
    } else if (pb->desc.createMissing && (pb->extraModified.tv_sec == 0)) {
        (void)write_extra(pb);
    }
}

int preset_banks_extra(const tPresetBanks * pb, int number) {
    int value = ((number >= 1) && (number <= preset_banks_count(pb))) ? atomic_load(&pb->extra[number - 1]) : 0;

    return (value > 1) ? value : 1;
}

bool preset_banks_refresh(tPresetBanks * pb) {
    struct timespec now   = modified(pb->desc.path());
    bool            fresh = !pb->read || !same_time(now, pb->modified);

    if (fresh) {
        pb->read     = true;
        pb->modified = now;
        publish(pb, pb->found, read_presets(pb));

        if (pb->desc.createMissing && (now.tv_sec == 0)) {
            (void)write_presets(pb);
        }
    }

    if ((pb->desc.extraPath != NULL) && (fresh || !same_time(modified(pb->desc.extraPath()), pb->extraModified))) {
        read_extra(pb);
    }
    return fresh;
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

bool preset_banks_copy(const tPresetBanks * pb, int number, uint8_t * out) {
    uint32_t before, after;

    if ((number < 1) || (number > preset_banks_count(pb))) {
        return false;
    }
    before = atomic_load_explicit(&pb->generation[number - 1], memory_order_acquire);

    if ((before & 1u) != 0) {
        return false;
    }
    memcpy(out, preset_banks_slot(pb, pb->presets, number - 1), preset_banks_sound_size(pb));
    atomic_thread_fence(memory_order_acquire);
    after  = atomic_load_explicit(&pb->generation[number - 1], memory_order_relaxed);
    return (before == after) && (out[0] != 0);   // 0: the store has not been read yet
}

static size_t file_size(const tPresetBanks * pb) {
    return (size_t)preset_banks_count(pb) * preset_banks_sound_size(pb);
}

static bool write_presets(tPresetBanks * pb) {
    bool ok;

    sound_file_make_folders(pb->desc.path());
    ok           = sound_file_replace(pb->desc.path(), pb->presets, file_size(pb));
    pb->modified = modified(pb->desc.path());
    return ok;
}

bool preset_banks_store(tPresetBanks * pb, int number, const uint8_t * single) {
    uint8_t * slot = pb->found;     // free between reads, on the main thread

    (void)preset_banks_refresh(pb); // another instance's store is kept

    if ((number < 1) || (number > preset_banks_count(pb))) {
        return false;
    }
    memcpy(slot, single, preset_banks_sound_size(pb));
    pb->desc.address(slot, number);
    put(pb, number - 1, slot);
    return write_presets(pb);
}

bool preset_banks_store_run(tPresetBanks * pb, int number, const uint8_t * singles, int count) {
    uint8_t * slot = pb->found;
    int       have;

    (void)preset_banks_refresh(pb);
    have = preset_banks_count(pb);

    if ((number < 1) || (count < 1) || ((number + count - 1) > preset_banks_capacity(pb))) {
        return false;
    }

    if ((number + count - 1) > have) {
        int banks = preset_banks_banks_for(pb, number + count - 1);

        for (int i = have; i < (banks * (int)pb->desc.bankSize); i++) {
            pb->desc.initSingle(slot);
            pb->desc.address(slot, i + 1);
            put(pb, i, slot);
        }

        atomic_store(&pb->banks, banks);
    }

    for (int i = 0; i < count; i++) {
        memcpy(slot, singles + ((size_t)i * preset_banks_sound_size(pb)), preset_banks_sound_size(pb));
        pb->desc.address(slot, number + i);
        put(pb, number - 1 + i, slot);
    }

    return write_presets(pb);
}

bool preset_banks_store_extra(tPresetBanks * pb, int number, const uint8_t * single, int extra) {
    bool ok = preset_banks_store(pb, number, single);

    if ((number >= 1) && (number <= preset_banks_count(pb)) && set_extra(pb, number - 1, extra)) {
        ok = write_extra(pb) && ok;
    }
    return ok;
}

// notes §9: sounds from elsewhere carry no number of their own, so each goes back to 1
bool preset_banks_store_all(tPresetBanks * pb, const uint8_t * singles, int count) {
    bool changed = false, ok;

    count    = (count > preset_banks_capacity(pb)) ? preset_banks_capacity(pb) : ((count < 0) ? 0 : count);
    memmove(pb->found, singles, (size_t)count * preset_banks_sound_size(pb));
    publish(pb, pb->found, count);
    pb->read = true;
    ok       = write_presets(pb);

    for (int i = 0; (pb->desc.extraPath != NULL) && (i < preset_banks_count(pb)); i++) {
        changed = set_extra(pb, i, 1) || changed;
    }

    return (!changed || write_extra(pb)) && ok;
}

bool preset_banks_write_file(tPresetBanks * pb, const char * path) {
    (void)preset_banks_refresh(pb);
    return sound_file_write(path, pb->presets, file_size(pb));
}

// notes §8: what every system can hold in a file name
static void file_name_safe(char * name) {
    size_t n = strlen(name);

    while ((n > 0) && ((name[n - 1] == ' ') || (name[n - 1] == '.'))) {
        name[--n] = '\0';
    }

    for (char * p = name; *p != '\0'; p++) {
        if ((*p < ' ') || (*p > '~') || (strchr("/\\:*?\"<>|", *p) != NULL)) {
            *p = '-';
        }
    }
}

int preset_banks_write_folder(tPresetBanks * pb, const char * folder) {
    int written = 0;

    (void)preset_banks_refresh(pb);

    for (int number = 1; number <= preset_banks_count(pb); number++) {
        char label[32] = "", name[128], path[2048];

        if (pb->desc.label != NULL) {
            pb->desc.label(number, label, sizeof(label));
        }

        if (pb->desc.maxBanks > 1) {
            snprintf(name, sizeof(name), "%05d %s%s%s", number, label, (label[0] != '\0') ? " " : "", preset_banks_name(pb, number));
        } else {
            snprintf(name, sizeof(name), "%03d %s", number, preset_banks_name(pb, number));
        }
        file_name_safe(name);
        snprintf(path, sizeof(path), "%s/%s.syx", folder, name);
        written += sound_file_write(path, preset_banks_single(pb, number), preset_banks_sound_size(pb)) ? 1 : 0;
    }

    return written;
}

// ---- moving and removing - notes §3 -----------------------------------------------------------------------

// bank goes to place to, the others keeping their order; to 0, it is left out
static bool reorder(tPresetBanks * pb, int bank, int to, int banks) {
    size_t size = (size_t)pb->desc.bankSize * preset_banks_sound_size(pb);

    for (int place = 0, from = 0; place < banks; place++) {
        int old = bank - 1;

        if (place != to - 1) {
            from += (from == bank - 1) ? 1 : 0;
            old   = from++;
        }
        memcpy(pb->found + ((size_t)place * size), pb->presets + ((size_t)old * size), size);
    }

    publish(pb, pb->found, banks * (int)pb->desc.bankSize);
    return write_presets(pb);
}

bool preset_banks_move(tPresetBanks * pb, int bank, int to) {
    (void)preset_banks_refresh(pb);

    if ((bank < 1) || (bank > pb->banks) || (to < 1) || (to > pb->banks)) {
        return false;
    }
    return (bank == to) || reorder(pb, bank, to, pb->banks);
}

bool preset_banks_remove(tPresetBanks * pb, int bank) {
    (void)preset_banks_refresh(pb);

    if ((bank < 1) || (bank > pb->banks)) {
        return false;
    }
    return reorder(pb, bank, 0, pb->banks - 1);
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
            int number = (pb->desc.fileNumber != NULL) ? pb->desc.fileNumber(path) : 0;
            int read   = pb->desc.readFile(path, preset_banks_slot(pb, out, count), capacity - count);

            if ((number > 0) && (read > 0)) {
                pb->desc.address(preset_banks_slot(pb, out, count), number);
            }
            count += read;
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

int preset_banks_import(const tPresetBanks * pb, const char * path, bool folder, uint8_t * out) {
    int own   = (int)(pb->desc.minBanks * pb->desc.bankSize);
    int count = folder ? read_folder(pb, path, pb->found, own) : pb->desc.readFile(path, pb->found, own);

    if (count <= 0) {
        return 0;
    }
    memset(out, 0, (size_t)own * preset_banks_sound_size(pb));

    if (pb->desc.arrange != NULL) {
        (void)pb->desc.arrange(pb->found, count, out, own, false);
    } else {
        memcpy(out, pb->found, (size_t)count * preset_banks_sound_size(pb));
    }
    preset_banks_fill_gaps(pb, out, own);

    for (int i = 0; i < own; i++) {
        pb->desc.address(preset_banks_slot(pb, out, i), i + 1);
    }

    return count;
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
