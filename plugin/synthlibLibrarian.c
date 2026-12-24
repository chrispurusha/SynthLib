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
// Notes: Docs/code-notes/synthlibLibrarian.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "soundFiles.h"
#include "synthlibLibrarianModel.h"
#include "synthlibPluginFiles.h"
#include "synthlibUpdate.h"

#define LAST_READ      "Instrument.syx"       // notes §5
#define NAMES_ASKED    (10)
#define FILE_MAX       (16 * 1024 * 1024)

static const tSynthLibLibrarianDesc * gDesc;
static const tHardwareStoreDesc *     gStore;
static const tSynthLibPluginDesc *    gPlugin;
static void *                         gInst;
static int                            gCount;
static uint8_t *                      gSounds;       // the copy that is edited
static uint8_t *                      gHave;         // what the instrument has, as last read
static uint8_t *                      gFresh;        // what a read brings
static bool *                         gKnown;        // gSounds holds something there
static uint8_t *                      gState;        // tHardwarePlace of gHave
static uint8_t *                      gFreshState;
static bool *                         gTargets;
static uint64_t *                     gHash;         // of gSounds in the presets' form, 0 not worked out
static uint64_t *                     gPresetHash;
static int                            gHashed;       // presets hashed
static tLibrarianStep                 gStep;
static char                           gMessage[1400];
static bool                           gBad;
static char                           gBackup[1024];
static int                            gCutShort;     // notes §4: the write was stopped or failed

static uint8_t * sound_at(uint8_t * all, int at) {
    return all + ((size_t)at * gStore->length);
}

static void say(bool bad, const char * message) {
    snprintf(gMessage, sizeof(gMessage), "%s", message);
    gBad = bad;
}

// ---- the presets - notes §2 -----------------------------------------------------------------------------------

static uint32_t preset_length(void) {
    return preset_banks_desc(gDesc->banks())->singleLength;
}

int librarian_presets(void) {
    return preset_banks_count(gDesc->banks());
}

int librarian_presets_shown(void) {
    return (gDesc->presetCount != NULL) ? gDesc->presetCount() : librarian_presets();
}

int librarian_presets_capacity(void) {
    return preset_banks_capacity(gDesc->banks());
}

void librarian_get_preset(int number, uint8_t * preset) {
    if (gDesc->preset != NULL) {
        gDesc->preset(number, preset);
    } else {
        memcpy(preset, preset_banks_single(gDesc->banks(), number), preset_length());
    }
}

void librarian_preset(int number, char * label, size_t labelLen, char * name, size_t nameLen) {
    const tPresetBanksDesc * d = preset_banks_desc(gDesc->banks());
    uint8_t                  preset[LIBRARIAN_PRESET_MAX];
    char                     text[128];

    if (d->label != NULL) {
        d->label(number, label, labelLen);
    } else {
        snprintf(label, labelLen, "%d", number);
    }
    librarian_get_preset(number, preset);
    d->name(preset, text);
    snprintf(name, nameLen, "%s", text);
}

static void to_preset(const uint8_t * sound, uint8_t * preset) {
    if (gStore->toPreset != NULL) {
        gStore->toPreset(sound, preset);
    } else {
        memcpy(preset, sound, gStore->length);
    }
}

// FNV-1a of a sound without what is not the sound; never 0
static uint64_t hash_preset(const uint8_t * preset) {
    uint8_t  bare[LIBRARIAN_PRESET_MAX];
    uint64_t h = 1469598103934665603u;

    memcpy(bare, preset, preset_length());

    if (gDesc->stripPreset != NULL) {
        gDesc->stripPreset(bare);
    } else {
        gStore->strip(bare);
    }

    for (uint32_t i = 0; i < preset_length(); i++) {
        h = (h ^ bare[i]) * 1099511628211u;
    }

    return (h == 0) ? 1 : h;
}

static void hash_presets(void) {
    uint8_t    preset[LIBRARIAN_PRESET_MAX];
    int        count = librarian_presets_shown();
    uint64_t * more  = realloc(gPresetHash, (size_t)count * sizeof(uint64_t));

    if (more == NULL) {
        return;
    }
    gPresetHash = more;
    gHashed     = count;

    for (int i = 0; i < count; i++) {
        librarian_get_preset(i + 1, preset);
        gPresetHash[i] = hash_preset(preset);
    }
}

// ---- the copy -------------------------------------------------------------------------------------------------

int librarian_places(void) {
    return gCount;
}

const tSynthLibLibrarianDesc * librarian_desc(void) {
    return gDesc;
}

bool librarian_writable(int at) {
    return (gStore->writable == NULL) || gStore->writable(at);
}

static bool changed(int at) {
    return gKnown[at] && ((gState[at] != eHardwarePlaceRead) || !hardware_store_same(gStore, sound_at(gSounds, at), sound_at(gHave, at)));
}

int librarian_changes(void) {
    int n = 0;

    for (int i = 0; i < gCount; i++) {
        n += changed(i) ? 1 : 0;
    }

    return n;
}

void librarian_place(int at, tLibrarianPlace * out) {
    memset(out, 0, sizeof(*out));
    out->known   = gKnown[at];
    out->silent  = (gState[at] == eHardwarePlaceSilent);
    out->changed = changed(at);
    gStore->label(at + 1, out->label, sizeof(out->label));

    if (!gKnown[at]) {
        return;
    }
    gStore->name(sound_at(gSounds, at), out->name);

    if (gHash[at] == 0) {
        uint8_t preset[LIBRARIAN_PRESET_MAX];

        to_preset(sound_at(gSounds, at), preset);
        gHash[at] = hash_preset(preset);
    }

    for (int i = 0; (i < gHashed) && (out->twin == 0); i++) {
        out->twin = (gPresetHash[i] == gHash[at]) ? (i + 1) : 0;
    }
}

static void put(int at, const uint8_t * sound) {
    memmove(sound_at(gSounds, at), sound, gStore->length);
    gKnown[at] = true;
    gHash[at]  = 0;
}

bool librarian_get(int at, uint8_t * preset) {
    if (gKnown[at]) {
        to_preset(sound_at(gSounds, at), preset);
    }
    return gKnown[at];
}

// notes §3
void librarian_to_instrument(int preset, int at, int count) {
    int put_there = 0, refused = 0, unread = 0;

    if (gStep != eLibrarianIdle) {
        return;
    }

    for (int i = 0; (i < count) && ((at + i) < gCount) && ((preset + i) <= librarian_presets_shown()); i++) {
        uint8_t from[LIBRARIAN_PRESET_MAX], sound[HARDWARE_SOUND_MAX];

        if (!librarian_writable(at + i)) {
            refused++;
            continue;
        }
        librarian_get_preset(preset + i, from);
        memcpy(sound, sound_at(gSounds, at + i), gStore->length);

        if (gStore->fromPreset == NULL) {
            memcpy(sound, from, gStore->length);
        } else if (!gStore->fromPreset(from, sound, gKnown[at + i])) {
            unread++;
            continue;
        }
        put(at + i, sound);
        put_there++;
    }

    if (refused > 0) {
        say(true, "Those places cannot be written on this instrument.");
    } else if (unread > 0) {
        say(true, "Read those places first: the instrument keeps settings there that a preset does not hold.");
    } else {
        snprintf(gMessage, sizeof(gMessage), "%d copied. Nothing is in the %s until you press Write.", put_there, gStore->instrument);
        gBad = false;
    }
}

void librarian_swap(int from, int to, int count) {
    if ((gStep != eLibrarianIdle) || (from == to) || (abs(from - to) < count) || ((from + count) > gCount) || ((to + count) > gCount) || (to < 0)) {
        return;
    }

    for (int i = 0; i < count; i++) {
        if (!gKnown[from + i] || !gKnown[to + i] || !librarian_writable(from + i) || !librarian_writable(to + i)) {
            say(true, "Two places change over only when both have been read and can be written.");
            return;
        }
    }

    for (int i = 0; i < count; i++) {
        uint8_t held[HARDWARE_SOUND_MAX];

        memcpy(held, sound_at(gSounds, to + i), gStore->length);
        put(to + i, sound_at(gSounds, from + i));
        put(from + i, held);
    }

    snprintf(gMessage, sizeof(gMessage), "Changed over. Nothing is in the %s until you press Write.", gStore->instrument);
    gBad = false;
}

void librarian_rename(int at, const char * name) {
    if ((gStep == eLibrarianIdle) && gKnown[at] && librarian_writable(at)) {
        gStore->rename(sound_at(gSounds, at), name);
        gHash[at] = 0;
    }
}

void librarian_undo(int from, int count) {
    for (int i = from; (gStep == eLibrarianIdle) && (i < (from + count)) && (i < gCount); i++) {
        gKnown[i] = (gState[i] == eHardwarePlaceRead);

        if (gKnown[i]) {
            put(i, sound_at(gHave, i));
        }
    }
}

bool librarian_to_presets(int at, int preset, int count) {
    uint8_t * all = malloc((size_t)count * preset_length());
    bool      ok  = (all != NULL);

    for (int i = 0; ok && (i < count); i++) {
        ok = librarian_get(at + i, all + ((size_t)i * preset_length()));
    }

    ok = ok && preset_banks_store_run(gDesc->banks(), preset, all, count);
    free(all);
    hash_presets();

    if (ok) {
        snprintf(gMessage, sizeof(gMessage), "%d copied to the presets on this computer.", count);
        gBad = false;
    } else {
        say(true, "Not copied: a place has not been read, or the presets file could not be written.");
    }
    return ok;
}

bool librarian_rename_preset(int number, const char * name) {
    uint8_t preset[LIBRARIAN_PRESET_MAX];

    if (number > librarian_presets()) {
        return false;
    }
    librarian_get_preset(number, preset);
    ((gDesc->renamePreset != NULL) ? gDesc->renamePreset : gStore->rename)(preset, name);

    bool    ok = preset_banks_store(gDesc->banks(), number, preset);

    hash_presets();
    return ok;
}

// ---- files - notes §5 -----------------------------------------------------------------------------------------

static bool write_file(const char * path, uint8_t * sounds, const bool * which) {
    uint8_t m[HARDWARE_SOUND_MAX];
    uint8_t device = (gStore->device != NULL) ? gStore->device() : 0;
    char    part[1100];

    (void)sound_file_make_folders(path);
    snprintf(part, sizeof(part), "%s.part", path);

    FILE *  file   = fopen(part, "wb");
    bool    ok     = (file != NULL);

    for (int i = 0; ok && (i < gCount); i++) {
        for (int p = 0; ok && which[i] && (p < gStore->parts); p++) {
            uint32_t length = gStore->write(i, sound_at(sounds, i), p, device, m);

            ok = (length > 0) && (fwrite(m, 1, length, file) == length);
        }
    }

    ok = (file != NULL) && (fclose(file) == 0) && ok;
    return ok && (rename(part, path) == 0);
}

// The sounds a file has, each at the place it says; how many
static int read_file(const char * path, uint8_t * sounds, bool * found) {
    FILE *    file  = fopen(path, "rb");
    uint8_t * bytes = malloc(FILE_MAX);
    uint8_t * parts = calloc((size_t)gCount, 1);
    size_t    n     = ((file != NULL) && (bytes != NULL)) ? fread(bytes, 1, FILE_MAX, file) : 0;
    int       count = 0;

    memset(found, 0, (size_t)gCount * sizeof(bool));

    for (size_t from = 0; (parts != NULL) && (from < n);) {
        size_t to = from;

        while ((from < n) && (bytes[from] != 0xF0)) {
            from++;
        }

        for (to = from; (to < n) && (bytes[to] != 0xF7); to++) {
        }

        if (to < n) {
            int part = 0;
            int at   = gStore->take(&bytes[from], to + 1 - from, NULL, &part);

            if ((at >= 0) && (at < gCount) && !found[at]) {
                (void)gStore->take(&bytes[from], to + 1 - from, sound_at(sounds, at), &part);
                parts[at] |= (uint8_t)(1u << part);
                found[at]  = (parts[at] == ((1u << gStore->parts) - 1u));
                count     += found[at] ? 1 : 0;
            }
        }
        from = to + 1;
    }

    if (file != NULL) {
        fclose(file);
    }
    free(bytes);
    free(parts);
    return count;
}

bool librarian_open_file(const char * path) {
    bool * found = malloc((size_t)gCount * sizeof(bool));
    int    count = 0, refused = 0;

    if ((gStep == eLibrarianIdle) && (found != NULL)) {
        count = read_file(path, gFresh, found);

        for (int i = 0; i < gCount; i++) {
            if (found[i] && librarian_writable(i)) {
                put(i, sound_at(gFresh, i));
            } else if (found[i]) {
                refused++;
            }
        }
    }
    free(found);

    if (count == 0) {
        snprintf(gMessage, sizeof(gMessage), "That file has no sounds with a place in the %s. To use sounds without one, add them to the presets.", gStore->instrument);
        gBad = true;
        return false;
    }
    snprintf(gMessage, sizeof(gMessage), "%d sounds opened, each at its own place%s. Nothing is in the %s until you press Write.", count - refused,
             (refused > 0) ? ", without those in banks that cannot be written" : "", gStore->instrument);
    gBad = false;
    return true;
}

bool librarian_save_file(const char * path, int from, int count) {
    bool * which = calloc((size_t)gCount, sizeof(bool));
    int    n     = 0;
    bool   ok    = false;

    for (int i = from; (which != NULL) && (i < (from + count)) && (i < gCount); i++) {
        which[i] = gKnown[i];
        n       += gKnown[i] ? 1 : 0;
    }

    ok   = (which != NULL) && (n > 0) && write_file(path, gSounds, which);
    free(which);
    snprintf(gMessage, sizeof(gMessage), ok ? "%d sounds saved." : "Nothing was saved.", n);
    gBad = !ok;
    return ok;
}

static const char * own_file(const char * name, char * out, size_t len) {
    return synthlib_plugin_settings_path(gPlugin->name, name, out, len);
}

// notes §5: what the last read found, so that the next start need not read it all again
static void keep_last_read(void) {
    bool * which = calloc((size_t)gCount, sizeof(bool));
    char   path[1024];

    for (int i = 0; (which != NULL) && (i < gCount); i++) {
        which[i] = (gState[i] == eHardwarePlaceRead);
    }

    if (which != NULL) {
        (void)write_file(own_file(LAST_READ, path, sizeof(path)), gHave, which);
    }
    free(which);
}

static void take_last_read(void) {
    char        path[1024], when[64] = "";
    struct stat st;
    bool *      found = malloc((size_t)gCount * sizeof(bool));

    if ((found != NULL) && (stat(own_file(LAST_READ, path, sizeof(path)), &st) == 0) && (read_file(path, gHave, found) > 0)) {
        for (int i = 0; i < gCount; i++) {
            if (found[i]) {
                gState[i] = eHardwarePlaceRead;
                put(i, sound_at(gHave, i));
            }
        }

        strftime(when, sizeof(when), "%d %B %Y at %H:%M", localtime(&st.st_mtime));
        snprintf(gMessage, sizeof(gMessage), "As last read, on %s.", when);
    }
    free(found);
}

// ---- the instrument - notes §4 --------------------------------------------------------------------------------

static const char * why(void) {
    static char text[500];

    switch (hardware_store_why()) {
        case eHardwareNotFound:
            snprintf(text, sizeof(text), "Its MIDI port is not there. Choose the port in the %s menu of the main window.", gStore->instrument);
            break;

        case eHardwareBusy:
            snprintf(text, sizeof(text), "Another copy of %s is using it. Switch Link off there.", gPlugin->name);
            break;

        case eHardwareNoReply:
            snprintf(text, sizeof(text), "The %s did not answer. %s", gStore->instrument, gStore->advice);
            break;

        case eHardwareBadSlot:
            snprintf(text, sizeof(text), "One of the places cannot be written.");
            break;

        default:
            snprintf(text, sizeof(text), "The system's MIDI refused it.");
            break;
    }
    return text;
}

static void finish(bool bad, const char * message) {
    hardware_store_stop();
    gStep = eLibrarianIdle;
    say(bad, message);
}

static bool start_read(tLibrarianStep step) {
    memset(gFreshState, eHardwarePlaceUnknown, (size_t)gCount);

    if (!hardware_store_read(gStore, gTargets, gFresh, gFreshState)) {
        finish(true, why());
        return false;
    }
    gStep = step;
    return true;
}

void librarian_read(int from, int count) {
    if (gStep != eLibrarianIdle) {
        return;
    }

    for (int i = 0; i < gCount; i++) {
        gTargets[i] = (i >= from) && (i < (from + count));
    }

    if (start_read(eLibrarianReading)) {
        snprintf(gMessage, sizeof(gMessage), "Reading the %s...", gStore->instrument);
        gBad = false;
    }
}

// What came, into what the instrument is known to have; an edit the user has not written stays an edit
static void take_fresh(void) {
    bool answered = memchr(gFreshState, eHardwarePlaceRead, (size_t)gCount) != NULL;

    for (int i = 0; i < gCount; i++) {
        // with no answer at all the instrument is more likely off than empty: what was read before stays
        if ((gFreshState[i] == eHardwarePlaceUnknown) || (!answered && (gState[i] == eHardwarePlaceRead))) {
            continue;
        }
        bool edited = changed(i);

        gState[i] = gFreshState[i];

        if (gFreshState[i] == eHardwarePlaceRead) {
            memcpy(sound_at(gHave, i), sound_at(gFresh, i), gStore->length);

            if (!edited) {
                put(i, sound_at(gHave, i));
            }
        } else if (!edited) {
            gKnown[i] = false;
        }
    }

    if (answered) {
        keep_last_read();
    }
}

static void read_done(void) {
    int  answers = 0, of = 0;

    hardware_store_stop();
    take_fresh();

    for (int i = 0; i < gCount; i++) {
        of      += gTargets[i] ? 1 : 0;
        answers += (gTargets[i] && (gFreshState[i] == eHardwarePlaceRead)) ? 1 : 0;
    }

    char message[300];

    snprintf(message, sizeof(message), (answers < of) ? "%d of %d read; the rest did not answer, so they are empty or were missed."
             : "%d read.", answers, of);
    finish(answers == 0, message);
}

void librarian_write(void) {
    int n = 0;

    if (gStep != eLibrarianIdle) {
        return;
    }

    for (int i = 0; i < gCount; i++) {
        gTargets[i] = changed(i);
        n          += gTargets[i] ? 1 : 0;
    }

    if ((n > 0) && start_read(eLibrarianChecking)) {
        say(false, "Reading what will be replaced...");
    }
}

static void begin_writing(void) {
    gCutShort = 0;

    if (!hardware_store_write(gStore, gTargets, gSounds)) {
        finish(true, why());
        return;
    }
    gStep     = eLibrarianWriting;
    snprintf(gMessage, sizeof(gMessage), "Writing to the %s. Leave it on, and do not play it...", gStore->instrument);
    gBad      = false;
}

static void write_answered(int choice) {
    if (gStep != eLibrarianAsking) {
        return;
    }

    if (choice == 0) {
        begin_writing();
    } else {
        finish(false, "Nothing was written.");
    }
}

static bool save_backup(void) {
    bool * which = calloc((size_t)gCount, sizeof(bool));
    char   name[200], when[64];
    time_t now   = time(NULL);
    bool   ok;

    strftime(when, sizeof(when), "%Y-%m-%d %H.%M.%S", localtime(&now));
    snprintf(name, sizeof(name), "Backups/%s %s.syx", gStore->instrument, when);
    own_file(name, gBackup, sizeof(gBackup));

    for (int i = 0; (which != NULL) && (i < gCount); i++) {
        which[i] = gTargets[i] && (gFreshState[i] == eHardwarePlaceRead);
    }

    ok = (which != NULL) && write_file(gBackup, gFresh, which);
    free(which);
    return ok;
}

static size_t add_text(char * out, size_t at, size_t len, const char * text) {
    int n = (at < len) ? snprintf(out + at, len - at, "%s", text) : 0;

    return at + (size_t)((n > 0) ? n : 0);
}

// notes §4: what is there now has come; keep it, and ask
static void ask_to_write(void) {
    char   title[128], line[256], message[2400] = "";
    size_t at = 0;
    int    n = 0, silent = 0, read = 0;

    hardware_store_stop();
    take_fresh();

    for (int i = 0; i < gCount; i++) {
        gTargets[i] = gTargets[i] && changed(i);     // it may have it already
        n          += gTargets[i] ? 1 : 0;
        silent     += (gTargets[i] && (gFreshState[i] != eHardwarePlaceRead)) ? 1 : 0;
    }

    read  = n - silent;

    if (n == 0) {
        finish(false, "The instrument has these sounds already; nothing was written.");
        return;
    }

    if ((read > 0) && !save_backup()) {
        finish(true, "What is there now could not be saved to a file, so nothing was written.");
        return;
    }
    gStep = eLibrarianAsking;
    snprintf(title, sizeof(title), "Write %d %s to the %s?", n, (n == 1) ? "sound" : "sounds", gStore->instrument);

    for (int i = 0, shown = 0; i < gCount; i++) {
        char was[64] = "", is[64], label[16];

        if (!gTargets[i] || (shown++ >= NAMES_ASKED)) {
            continue;
        }
        gStore->label(i + 1, label, sizeof(label));
        gStore->name(sound_at(gSounds, i), is);

        if (gFreshState[i] == eHardwarePlaceRead) {
            gStore->name(sound_at(gFresh, i), was);
            snprintf(line, sizeof(line), "%s: \"%s\" replaces \"%s\"\n", label, is, was);
        } else {
            snprintf(line, sizeof(line), "%s: \"%s\"; that place did not answer\n", label, is);
        }
        at = add_text(message, at, sizeof(message), line);
    }

    if (n > NAMES_ASKED) {
        snprintf(line, sizeof(line), "and %d more.\n", n - NAMES_ASKED);
        at = add_text(message, at, sizeof(message), line);
    }

    if (silent > 0) {
        snprintf(line, sizeof(line), "\n%d did not answer when read: empty, or the instrument is not listening. There is no backup of %s.\n",
                 silent, (silent == 1) ? "it" : "them");
        at = add_text(message, at, sizeof(message), line);
    }

    if (read > 0) {
        at = add_text(message, at, sizeof(message), "\nWhat is there now has been saved in the Backups folder; Open File brings it back.");
    }
    synthlib_update_native_dialog(title, message, "Write", "Cancel", NULL, write_answered);
}

static void verify(void) {
    hardware_store_stop();

    if (start_read(eLibrarianVerifying)) {
        say(false, "Reading back what was written...");
    }
}

static void verified(void) {
    char message[700];
    int  n = 0, good = 0;

    hardware_store_stop();

    for (int i = 0; i < gCount; i++) {
        n    += gTargets[i] ? 1 : 0;
        good += (gTargets[i] && (gFreshState[i] == eHardwarePlaceRead) && hardware_store_same(gStore, sound_at(gFresh, i), sound_at(gSounds, i))) ? 1 : 0;
    }

    take_fresh();

    if (good == n) {
        snprintf(message, sizeof(message), "%d written, and read back the same.", n);
    } else if (gCutShort != 0) {
        snprintf(message, sizeof(message), "Stopped: %d of %d are written. The rest are still marked as changes.", good, n);
    } else {
        snprintf(message, sizeof(message), "%d of %d are written; the rest did not read back the same and are still marked as changes. %s", good, n, gStore->advice);
    }
    finish(good != n, message);
}

// A write is never just dropped: what it did is read back
void librarian_stop(void) {
    if (gStep == eLibrarianWriting) {
        gCutShort = 1;
        verify();
    } else if (gStep == eLibrarianVerifying) {
        finish(true, "Stopped before what was written had been read back. Read those places again.");
    } else if (gStep == eLibrarianReading) {
        hardware_store_stop();
        take_fresh();
        finish(false, "Stopped. What had come is kept.");
    } else if (gStep == eLibrarianChecking) {
        finish(false, "Stopped. Nothing was written.");
    }
}

void librarian_tick(void) {
    if (preset_banks_refresh(gDesc->banks()) || (gHashed != librarian_presets_shown())) {
        hash_presets();
    }

    if ((gStep == eLibrarianIdle) || (gStep == eLibrarianAsking)) {
        return;
    }
    tHardwareStoreState state = hardware_store_tick();

    if (state == eHardwareStoreFailed) {
        if (gStep == eLibrarianWriting) {
            gCutShort = 1;
            verify();
        } else if (gStep == eLibrarianVerifying) {
            char message[700];

            snprintf(message, sizeof(message), "What was written could not be read back. %s", why());
            finish(true, message);
        } else {
            if (gStep == eLibrarianReading) {
                hardware_store_stop();
                take_fresh();
            }
            finish(true, why());
        }
        return;
    }

    if (state != eHardwareStoreDone) {
        return;
    }

    switch (gStep) {
        case eLibrarianReading:
            read_done();
            break;

        case eLibrarianChecking:
            ask_to_write();
            break;

        case eLibrarianWriting:
            verify();
            break;

        default:
            verified();
            break;
    }
}

tLibrarianStep librarian_step(void) {
    return gStep;
}

double librarian_progress(void) {
    int of = 0, n;

    if ((gStep == eLibrarianIdle) || (gStep == eLibrarianAsking)) {
        return -1.0;
    }
    n = hardware_store_count(&of);
    return (of > 0) ? ((double)n / of) : 0.0;
}

void librarian_remaining(char * out, size_t len) {
    static tLibrarianStep step;
    static double         began;
    static int            first;
    int                   of = 0, n = hardware_store_count(&of);
    double                left;

    if (step != gStep) {
        step  = gStep;
        began = hardware_link_seconds();
        first = n;
    }
    left = (n > (first + 4)) ? ((hardware_link_seconds() - began) * (of - n) / (n - first)) : 0.0;

    if (left >= 90.0) {
        snprintf(out, len, "%d of %d, %d minutes left", n, of, (int)ceil(left / 60.0));
    } else {
        snprintf(out, len, "%d of %d", n, of);
    }
}

const char * librarian_message(bool * bad) {
    *bad = gBad;
    return gMessage;
}

// ---- compare - notes §6 ---------------------------------------------------------------------------------------

static void param_text(uint32_t index, double value, char * out, size_t len) {
    const tSynthLibParam * p = &gDesc->params[index];

    if ((gPlugin->cb.paramText == NULL) || !gPlugin->cb.paramText(gPlugin, gInst, p->id, value, out, len)) {
        snprintf(out, len, "%g", round((p->plainMin + (value * (p->plainMax - p->plainMin))) * 100.0) / 100.0);
    }
}

int librarian_differences(const uint8_t * a, const uint8_t * b, char * out, size_t len) {
    double * va = calloc(gDesc->paramCount, sizeof(double));
    double * vb = calloc(gDesc->paramCount, sizeof(double));
    int      n  = 0;
    size_t   at = 0;

    out[0] = '\0';

    if ((va == NULL) || (vb == NULL)) {
        free(va);
        free(vb);
        return 0;
    }

    for (uint32_t i = 0; i < gDesc->paramCount; i++) {
        va[i] = vb[i] = gDesc->params[i].defaultNormalized;
    }

    gDesc->decode(a, va);
    gDesc->decode(b, vb);

    for (uint32_t i = 0; i < gDesc->paramCount; i++) {
        char ta[64], tb[64], line[256];

        param_text(i, va[i], ta, sizeof(ta));
        param_text(i, vb[i], tb, sizeof(tb));

        if ((fabs(va[i] - vb[i]) < 1e-9) || (strcmp(ta, tb) == 0)) {
            continue;
        }

        if (n++ < 14) {
            snprintf(line, sizeof(line), "%s: %s / %s\n", gDesc->params[i].title, ta, tb);
            at = add_text(out, at, len, line);
        }
    }

    if (n > 14) {
        char line[64];

        snprintf(line, sizeof(line), "and %d more.", n - 14);
        (void)add_text(out, at, len, line);
    }
    free(va);
    free(vb);
    return n;
}

// ---------------------------------------------------------------------------------------------------------------

bool librarian_init(const tSynthLibLibrarianDesc * desc, const tSynthLibPluginDesc * plugin, void * inst) {
    size_t all;

    if (gDesc != NULL) {
        return true;
    }
    gStore      = desc->store;
    gPlugin     = plugin;
    gInst       = inst;
    gCount      = gStore->sounds;
    all         = (size_t)gCount * gStore->length;

    if (preset_banks_desc(desc->banks())->singleLength > LIBRARIAN_PRESET_MAX) {
        return false;
    }
    gSounds     = calloc(all, 1);
    gHave       = calloc(all, 1);
    gFresh      = calloc(all, 1);
    gKnown      = calloc((size_t)gCount, sizeof(bool));
    gTargets    = calloc((size_t)gCount, sizeof(bool));
    gState      = calloc((size_t)gCount, 1);
    gFreshState = calloc((size_t)gCount, 1);
    gHash       = calloc((size_t)gCount, sizeof(uint64_t));

    if (!gSounds || !gHave || !gFresh || !gKnown || !gTargets || !gState || !gFreshState || !gHash) {
        return false;
    }
    gDesc       = desc;
    snprintf(gMessage, sizeof(gMessage), "Read a bank to see what the %s holds.", gStore->instrument);
    take_last_read();
    hash_presets();
    return true;
}
