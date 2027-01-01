/*
 * SynthLib - a plug-in's presets: 128 slots, the factory's first, the user's stored over them in one text file
 * every copy of the plug-in shares.
 *
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If not, see
 * <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/synthlibPresets.c.md - "// notes §k" refers there.

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "synthlibPresets.h"
#include "synthlibPluginFiles.h"

typedef struct {
    int      kind;
    char     name[SLP_NAME + 1];
    double * values;                // idCount of them
} tSlot;

typedef struct {
    const tSlpDesc * d;
    pthread_mutex_t  lock;
    tSlot            slot[SLP_SLOTS];
    double *         values;    // SLP_SLOTS * idCount
    uint8_t *        extra;     // SLP_SLOTS * extraSize
    uint32_t *       titles;    // notes §7: a hash of the titles, an entry's place in ids plus one
    uint32_t         titleMask;
    int              users;
    atomic_bool      dirty, open;
    time_t           mtime;
    char             path[1024];
} tBank;

static tBank           gBanks[SLP_LISTS];
static pthread_mutex_t gRegistry = PTHREAD_MUTEX_INITIALIZER;
static pthread_t       gWriter;     // notes §3: one for every list
static atomic_bool     gStop;
static int             gOpen;       // the lists in use

static tBank * bank_of(const tSlpDesc * d) {
    for (int i = 0; i < SLP_LISTS; i++) {
        if (gBanks[i].d == d) {
            return &gBanks[i];
        }
    }

    return NULL;
}

static void * extra_of(tBank * b, int slot) {
    return (b->d->extraSize > 0) ? (b->extra + ((size_t)slot * b->d->extraSize)) : NULL;
}

static void dir_of(const tSlpDesc * d, char * dir, size_t size) {   // the product's settings folder
    const char * home = getenv("HOME");

#if defined (SYNTHLIB_DRIVE_PRESETS) && defined (__linux__)   // the MPC: <drive>/<this folder>/<product>, beside "VST2 Plugins"
    char         drive[600];

    if (synthlib_plugin_library_dir((const void *)slp_join, 4, drive, sizeof(drive))) {
        snprintf(dir, size, "%s/" SYNTHLIB_DRIVE_PRESETS "/%s", drive, d->product);
        return;
    }
#endif

#ifdef __APPLE__
    snprintf(dir, size, "%s/Library/Application Support/%s", home ? home : ".", d->product);
#else
    const char * xdg  = getenv("XDG_CONFIG_HOME");

    if (xdg && xdg[0]) {
        snprintf(dir, size, "%s/%s", xdg, d->product);
    } else {
        snprintf(dir, size, "%s/.config/%s", home ? home : ".", d->product);
    }
#endif
}

static void make_path(tBank * b) {
    char dir[900];

    dir_of(b->d, dir, sizeof(dir));

    for (char * c = dir + 1; *c; c++) {   // and every folder above it
        if (*c == '/') {
            *c = 0;
            mkdir(dir, 0755);
            *c = '/';
        }
    }

    mkdir(dir, 0755);
    snprintf(b->path, sizeof(b->path), "%s/%s", dir, b->d->file);
}

static time_t file_mtime(const tBank * b) {
    struct stat st;

    return (stat(b->path, &st) == 0) ? st.st_mtime : 0;
}

static void slot_clear(tBank * b, int s) {   // every parameter at its default
    tSlot * p = &b->slot[s];

    *p = (tSlot){
        .values = &b->values[(size_t)s * b->d->idCount]
    };

    for (uint32_t i = 0; i < b->d->idCount; i++) {
        p->values[i] = b->d->params[b->d->ids[i]].defaultNormalized;
    }

    if (b->d->extraClear != NULL) {
        b->d->extraClear(extra_of(b, s));
    }
}

// notes §2: "Title = plain value" (the file's) or "Title @ step" (the factory's); "name = ..."; else the product's
static uint32_t hash_of(const char * text) {
    uint32_t h = 2166136261u;

    while (*text) {
        h = (h ^ (uint8_t)*text++) * 16777619u;
    }
    return h;
}

static void titles_make(tBank * b) {   // notes §7: without it every line is compared with every title
    uint32_t size = 16;

    while (size < 2 * b->d->idCount) {
        size *= 2;
    }
    b->titles    = calloc(size, sizeof(uint32_t));
    b->titleMask = size - 1;

    for (uint32_t i = 0; (b->titles != NULL) && (i < b->d->idCount); i++) {
        uint32_t at = hash_of(b->d->params[b->d->ids[i]].title) & b->titleMask;

        while (b->titles[at] != 0) {   // in order, so that the first of two alike is found first
            at = (at + 1) & b->titleMask;
        }
        b->titles[at] = i + 1;
    }
}

static uint32_t find_title(const tBank * b, const tSlpDesc * d, const char * title) {   // its place in ids, or idCount
    if ((b != NULL) && (b->titles != NULL)) {
        for (uint32_t at = hash_of(title) & b->titleMask; b->titles[at] != 0; at = (at + 1) & b->titleMask) {
            if (strcmp(title, d->params[d->ids[b->titles[at] - 1]].title) == 0) {
                return b->titles[at] - 1;
            }
        }
    }
    uint32_t i = 0;

    while ((i < d->idCount) && (strcmp(title, d->params[d->ids[i]].title) != 0)) {
        i++;
    }
    return i;
}

static void parse_line(const tBank * b, const tSlpDesc * d, tSlot * p, void * extra, char * line) {   // b: NULL before there is one
    char * eq;
    char   op = 0;
    size_t n  = strlen(line);

    while ((n > 0) && ((line[n - 1] == '\n') || (line[n - 1] == '\r'))) {
        line[--n] = 0;
    }

    if (strncmp(line, "name = ", 7) == 0) {
        snprintf(p->name, sizeof(p->name), "%s", line + 7);
        return;
    }

    if ((extra != NULL) && (d->extraRead != NULL) && d->extraRead(extra, line)) {
        return;
    }
    eq  = strstr(line, " = ");

    if (eq != NULL) {
        op = '=';
    } else if ((eq = strstr(line, " @ ")) != NULL) {
        op = '@';
    } else {
        return;
    }
    *eq = 0;
    double v = atof(eq + 3);

    uint32_t i = find_title(b, d, line);

    if (i < d->idCount) {
        const tSynthLibParam * pr = &d->params[d->ids[i]];
        double span  = pr->plainMax - pr->plainMin;
        double steps = (pr->stepCount > 0) ? (double)pr->stepCount : span;
        double x     = (op == '=') ? ((v - pr->plainMin) / span) : (v / steps);

        p->values[i] = fmin(1.0, fmax(0.0, x));
    }
}

static void read_line(tBank * b, int s, char * line) {
    parse_line(b, b->d, &b->slot[s], extra_of(b, s), line);
}

static void parse_factory(const tBank * b, const tSlpDesc * d, int s, tSlot * p, void * extra) {
    const char * at = d->factory[s].text;
    char         line[256];

    while ((at != NULL) && *at) {
        const char * end = strchr(at, '\n');
        size_t       n   = end ? (size_t)(end - at) : strlen(at);

        if (n >= sizeof(line)) {
            n = sizeof(line) - 1;
        }
        memcpy(line, at, n);
        line[n] = 0;
        parse_line(b, d, p, extra, line);
        at     += end ? (size_t)(end - at) + 1 : strlen(at);
    }
}

static void factory_slot(tBank * b, int s) {
    slot_clear(b, s);

    if (((uint32_t)s >= b->d->factoryCount) || (b->d->factory[s].text == NULL)) {   // no text: a slot left empty
        return;
    }
    b->slot[s].kind = eSlpFactory;
    snprintf(b->slot[s].name, sizeof(b->slot[s].name), "%s", b->d->factory[s].name);
    parse_factory(b, b->d, s, &b->slot[s], extra_of(b, s));
}

static bool user_first(const tSlpDesc * d, tSlot * p, void * extra) {   // notes §5: the file's slot 1, if stored
    char   dir[900], path[1100], line[256];
    bool   in = false, found = false;
    FILE * f;

    dir_of(d, dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/%s", dir, d->file);
    f = fopen(path, "r");

    if (f == NULL) {
        return false;
    }

    while (fgets(line, sizeof(line), f)) {
        int a;

        if (sscanf(line, "slot %d", &a) == 1) {
            if (in) {
                break;
            }
            in    = (a == 1);
            found = found || in;
        } else if (in) {
            parse_line(NULL, d, p, extra, line);
        }
    }
    fclose(f);
    return found;
}

bool slp_opening(const tSlpDesc * d, tSynthLibParam * params, void * extra) { // notes §5
    static double values[SLP_MAX_IDS];                                        // at load and in create: never two at once in one list's plug-in
    tSlot         p = {.values = values};

    for (uint32_t i = 0; i < d->idCount; i++) {
        p.values[i] = NAN;
    }

    if ((extra != NULL) && (d->extraClear != NULL)) {
        d->extraClear(extra);
    }

    if (d->factoryCount > 0) {
        parse_factory(NULL, d, 0, &p, extra);
    } else if (!user_first(d, &p, extra)) {
        return false;
    }

    for (uint32_t i = 0; (params != NULL) && (i < d->idCount); i++) {
        if (!isnan(p.values[i])) {
            params[d->ids[i]].defaultNormalized = p.values[i];
        }
    }

    return true;
}

static void bank_read(tBank * b) {   // the lock held: the factory's, then the file's over them
    FILE * f = fopen(b->path, "r");
    char   line[256];
    int    s = -1;

    for (int i = 0; i < SLP_SLOTS; i++) {
        factory_slot(b, i);
    }

    b->mtime = file_mtime(b);

    if (f == NULL) {
        return;
    }

    while (fgets(line, sizeof(line), f)) {
        int a;

        if ((sscanf(line, "slot %d", &a) == 1) && (a >= 1) && (a <= SLP_SLOTS)) {
            s               = a - 1;
            slot_clear(b, s);
            b->slot[s].kind = eSlpUser;
        } else if (s >= 0) {
            read_line(b, s, line);
        }
    }
    fclose(f);
}

static void bank_write(tBank * b) {   // the lock held: only the user's
    char   tmp[1100];
    FILE * f;

    snprintf(tmp, sizeof(tmp), "%s.tmp", b->path);
    f = fopen(tmp, "w");

    if (f == NULL) {
        return;
    }
    fprintf(f, "# %s presets: a slot each, its parameters as their plain values\n", b->d->product);

    for (int s = 0; s < SLP_SLOTS; s++) {
        const tSlot * p = &b->slot[s];

        if (p->kind != eSlpUser) {
            continue;
        }
        fprintf(f, "\nslot %d\nname = %s\n", s + 1, p->name);

        for (uint32_t i = 0; i < b->d->idCount; i++) {
            const tSynthLibParam * pr = &b->d->params[b->d->ids[i]];

            fprintf(f, "%s = %.6g\n", pr->title, pr->plainMin + (p->values[i] * (pr->plainMax - pr->plainMin)));
        }

        if (b->d->extraWrite != NULL) {
            b->d->extraWrite(extra_of(b, s), f);
        }
    }

    fclose(f);
    rename(tmp, b->path);
    b->mtime = file_mtime(b);
}

static void * bank_writer(void * arg) {   // notes §3: writes a store, reads another process's
    (void)arg;

    while (!atomic_load(&gStop)) {
        usleep(250000);

        for (int i = 0; i < SLP_LISTS; i++) {
            tBank * b = &gBanks[i];

            if (!atomic_load(&b->open)) {
                continue;
            }
            pthread_mutex_lock(&b->lock);

            if (atomic_exchange(&b->dirty, false)) {
                bank_write(b);
            } else if (file_mtime(b) != b->mtime) {
                bank_read(b);
            }
            pthread_mutex_unlock(&b->lock);
        }
    }
    return NULL;
}

void slp_join(const tSlpDesc * d) {
    pthread_mutex_lock(&gRegistry);
    tBank * b = bank_of(d);

    for (int i = 0; (b == NULL) && (i < SLP_LISTS); i++) {
        if (gBanks[i].d == NULL) {
            b    = &gBanks[i];
            memset(b, 0, sizeof(*b));
            b->d = d;
            pthread_mutex_init(&b->lock, NULL);
        }
    }

    if ((b != NULL) && (b->values == NULL)) {
        b->values = calloc((size_t)SLP_SLOTS * d->idCount, sizeof(double));
        b         = (b->values != NULL) ? b : NULL;
    }

    if ((b != NULL) && (b->users++ == 0)) {
        if ((d->extraSize > 0) && (b->extra == NULL)) {
            b->extra = calloc(SLP_SLOTS, d->extraSize);
        }
        make_path(b);
        pthread_mutex_lock(&b->lock);

        if (b->titles == NULL) {
            titles_make(b);
        }
        bank_read(b);
        pthread_mutex_unlock(&b->lock);
        atomic_store(&b->open, true);

        if (gOpen++ == 0) {
            atomic_store(&gStop, false);
            pthread_create(&gWriter, NULL, bank_writer, NULL);
        }
    }
    pthread_mutex_unlock(&gRegistry);
}

void slp_leave(const tSlpDesc * d) {
    pthread_mutex_lock(&gRegistry);
    tBank * b = bank_of(d);

    if ((b != NULL) && (b->users > 0) && (--b->users == 0)) {
        atomic_store(&b->open, false);

        if (--gOpen == 0) {
            atomic_store(&gStop, true);
            pthread_join(gWriter, NULL);
        }
        pthread_mutex_lock(&b->lock);

        if (atomic_exchange(&b->dirty, false)) {
            bank_write(b);
        }
        pthread_mutex_unlock(&b->lock);
    }
    pthread_mutex_unlock(&gRegistry);
}

int slp_get(const tSlpDesc * d, int slot, bool wait, tSlpPreset * out, void * extra) {
    tBank * b    = bank_of(d);

    if ((b == NULL) || (b->users == 0) || (slot < 0) || (slot >= SLP_SLOTS)) {
        return eSlpEmpty;
    }

    if (wait) {
        pthread_mutex_lock(&b->lock);
    } else if (pthread_mutex_trylock(&b->lock) != 0) {
        return -1;
    }

    if (out != NULL) {
        out->kind = b->slot[slot].kind;
        memcpy(out->name, b->slot[slot].name, sizeof(out->name));
        memcpy(out->values, b->slot[slot].values, d->idCount * sizeof(double));
    }

    if ((extra != NULL) && (d->extraSize > 0)) {
        memcpy(extra, extra_of(b, slot), d->extraSize);
    }
    int     kind = b->slot[slot].kind;

    pthread_mutex_unlock(&b->lock);
    return kind;
}

static bool slot_holds(tBank * b, int s, const double * now, const void * extra) {   // the lock held
    const tSlpDesc * d = b->d;

    if (b->slot[s].kind == eSlpEmpty) {
        return false;
    }

    for (uint32_t i = 0; i < d->idCount; i++) {
        if (!(fabs(now[d->ids[i]] - b->slot[s].values[i]) < 1e-5)) {
            return false;
        }
    }

    return (extra == NULL) || (d->extraSize == 0) || (memcmp(extra, extra_of(b, s), d->extraSize) == 0);
}

int slp_find(const tSlpDesc * d, const double * now, const void * extra, int first) {   // notes §6
    tBank * b     = bank_of(d);
    int     found = -1;

    if ((b == NULL) || (b->users == 0)) {
        return -1;
    }
    pthread_mutex_lock(&b->lock);

    if ((first >= 0) && (first < SLP_SLOTS) && slot_holds(b, first, now, extra)) {
        found = first;
    }

    for (int s = 0; (found < 0) && (s < SLP_SLOTS); s++) {
        found = slot_holds(b, s, now, extra) ? s : -1;
    }

    pthread_mutex_unlock(&b->lock);
    return found;
}

void slp_store(const tSlpDesc * d, int slot, const char * name, const double * values, const void * extra) {
    tBank *      b = bank_of(d);

    if ((b == NULL) || (b->values == NULL) || (slot < 0) || (slot >= SLP_SLOTS)) {
        return;
    }
    pthread_mutex_lock(&b->lock);
    tSlot *      p = &b->slot[slot];

    p->kind = eSlpUser;
    snprintf(p->name, sizeof(p->name), "%s", (name && name[0]) ? name : "Untitled");
    memcpy(p->values, values, d->idCount * sizeof(double));

    if ((extra != NULL) && (d->extraSize > 0)) {
        memcpy(extra_of(b, slot), extra, d->extraSize);
    }
    pthread_mutex_unlock(&b->lock);
    atomic_store(&b->dirty, true);
}

void slp_forget(const tSlpDesc * d, int slot) {
    tBank * b = bank_of(d);

    if ((b == NULL) || (b->values == NULL) || (slot < 0) || (slot >= SLP_SLOTS)) {
        return;
    }
    pthread_mutex_lock(&b->lock);
    factory_slot(b, slot);
    pthread_mutex_unlock(&b->lock);
    atomic_store(&b->dirty, true);
}

bool slp_recall(const tSlpDesc * d, int slot, void * inst, void (*set)(void * inst, uint32_t id, double normalized), const double * now) {
    tSlpPreset p;
    int        kind = slp_get(d, slot, false, &p, NULL);

    if (kind < 0) {
        return false;
    }

    for (uint32_t i = 0; (kind != eSlpEmpty) && (i < d->idCount); i++) {
        if (fabs(now[d->ids[i]] - p.values[i]) > 1e-9) {
            set(inst, d->ids[i], p.values[i]);
            synthlib_plugin_param_edited(inst, d->ids[i], p.values[i]);
        }
    }

    return true;
}
