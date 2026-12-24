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
// Notes: Docs/code-notes/hardwareStore.md - "// notes §k" refers there.

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "hardwareStore.h"

#define TRIES        (3)
#define SETTLE_S     (1.5)      // after the last write, before anything else is asked of it
#define PARTS_MAX    (8)
#define LET_GO_S     (0.15)     // notes §5
#define GIVE_UP_S    (1.0)

static const tHardwareStoreDesc * gStore;
static tHardwareStoreState        gState;
static int                        gLock     = -1;
static bool *                     gWanted;
static uint8_t *                  gOut;
static uint8_t *                  gPlaces;
static const uint8_t *            gIn;
static int                        gAt;              // the place asked for or written, or its bank's first
static int                        gPart;
static int                        gTries;
static double                     gAskedAt, gNextAt;
static int                        gTotal, gCount;
static bool                       gBegun;
static double                     gBeginAt;
static tHardwareResult            gWhy;

// The MIDI thread's, behind gTakeLock
static pthread_mutex_t            gTakeLock = PTHREAD_MUTEX_INITIALIZER;
static uint8_t *                  gParts;           // a bit for each part that has come
static bool                       gTaking;
static int                        gAnswers;
static double                     gHeardAt;

static uint8_t all_parts(void) {
    return (uint8_t)((1u << gStore->parts) - 1u);
}

static void take_message(const uint8_t * m, size_t length) {
    uint8_t sound[HARDWARE_SOUND_MAX];
    int     part = 0;

    pthread_mutex_lock(&gTakeLock);

    if (gTaking) {
        int at = gStore->take(m, length, NULL, &part);

        if ((at >= 0) && (at < gStore->sounds) && (part >= 0) && (part < gStore->parts)) {
            uint8_t * to = gOut + ((size_t)at * gStore->length);

            memcpy(sound, to, gStore->length);
            (void)gStore->take(m, length, sound, &part);
            memcpy(to, sound, gStore->length);
            gHeardAt = hardware_link_seconds();

            if (gParts[at] != all_parts()) {
                gParts[at] |= (uint8_t)(1u << part);

                if (gParts[at] == all_parts()) {
                    gPlaces[at] = eHardwarePlaceRead;
                    gAnswers++;
                }
            }
        }
    }
    pthread_mutex_unlock(&gTakeLock);
}

static void next_read(void);

static bool have(int at) {
    pthread_mutex_lock(&gTakeLock);
    bool is = (gParts[at] == all_parts());
    pthread_mutex_unlock(&gTakeLock);
    return is;
}

static bool start(const tHardwareStoreDesc * d, const bool * wanted, tHardwareStoreState doing) {
    hardware_store_stop();
    gWhy     = eHardwareSent;

    if ((d->length > HARDWARE_SOUND_MAX) || (d->parts > PARTS_MAX)) {
        gWhy = eHardwareBadSlot;
        return false;
    }
    gStore   = d;
    gWanted  = malloc((size_t)d->sounds * sizeof(bool));
    gParts   = calloc((size_t)d->sounds, 1);

    if ((gWanted == NULL) || (gParts == NULL)) {
        hardware_store_stop();
        gWhy = eHardwareNoMidi;
        return false;
    }
    memcpy(gWanted, wanted, (size_t)d->sounds * sizeof(bool));
    gTotal   = 0;
    gCount   = 0;
    gAt      = -1;
    gPart    = 0;
    gTries   = 0;

    for (int i = 0; i < d->sounds; i++) {
        gTotal += gWanted[i] ? 1 : 0;
    }

    gState   = doing;
    gBegun   = false;
    gBeginAt = hardware_link_seconds() + LET_GO_S;
    hardware_link_pause(true);
    return true;
}

static void fail(tHardwareResult why) {
    gWhy   = why;
    gState = eHardwareStoreFailed;
}

// notes §5: an instance's Link has had time to let the instrument go; true once it is ours
static bool begin(void) {
    double now = hardware_link_seconds();

    if (gBegun) {
        return true;
    }

    if (now < gBeginAt) {
        return false;
    }

    if (!hardware_link_claim_paused(&gLock)) {
        if (now > (gBeginAt + GIVE_UP_S)) {
            fail(eHardwareBusy);
        }
        return false;
    }
    gBegun = true;

    if (hardware_link_port_index() < 0) {
        fail(eHardwareNotFound);
        return false;
    }

    if (gState == eHardwareStoreReading) {
        pthread_mutex_lock(&gTakeLock);
        gAnswers = 0;
        gHeardAt = 0.0;
        gTaking  = true;
        pthread_mutex_unlock(&gTakeLock);

        tHardwareResult r = hardware_link_listen(take_message);

        if (r != eHardwareSent) {
            fail(r);
            return false;
        }
        next_read();
        return false;
    }
    gNextAt = 0.0;
    return true;
}

// ---- reading - notes §1 ---------------------------------------------------------------------------------------

static int bank_missing(int first, bool wantedOnly) {
    int missing = 0;

    for (int i = first; (i < (first + gStore->bankSize)) && (i < gStore->sounds); i++) {
        missing += ((gWanted[i] || !wantedOnly) && !have(i)) ? 1 : 0;
    }

    return missing;
}

// Whole banks when one can be asked for and most of it is wanted, or when a sound alone cannot be
static bool by_bank(int first) {
    int wanted = 0;

    if ((gStore->requestBank == NULL) || (gStore->request == NULL)) {
        return gStore->request == NULL;
    }

    for (int i = first; (i < (first + gStore->bankSize)) && (i < gStore->sounds); i++) {
        wanted += gWanted[i] ? 1 : 0;
    }

    return wanted == gStore->bankSize;
}

static void ask_or_fail(void) {
    uint8_t  m[HARDWARE_SOUND_MAX];
    uint8_t  device = (gStore->device != NULL) ? gStore->device() : 0;
    int      bank   = gAt / gStore->bankSize;
    uint32_t length = by_bank(bank * gStore->bankSize) ? gStore->requestBank(bank, device, m) : gStore->request(gAt, device, m);

    gAskedAt = hardware_link_seconds();

    if (hardware_link_send(m, length) != eHardwareSent) {
        fail(eHardwareNotFound);
    }
}

static void next_read(void) {
    int bank = (gAt < 0) ? -1 : (gAt / gStore->bankSize);
    int from = ((bank >= 0) && by_bank(bank * gStore->bankSize)) ? ((bank + 1) * gStore->bankSize) : (gAt + 1);

    while ((from < gStore->sounds) && !(gWanted[from] && !have(from))) {
        from++;
    }

    if (from >= gStore->sounds) {
        gState = eHardwareStoreDone;
        return;
    }
    gAt    = from;
    gTries = 1;
    ask_or_fail();
}

static void silent_place(int at) {
    if (gWanted[at] && !have(at)) {
        gPlaces[at] = eHardwarePlaceSilent;
        gCount++;
    }
}

static void read_tick(void) {
    int    first = (gAt / gStore->bankSize) * gStore->bankSize;
    bool   bank  = by_bank(first);
    bool   come  = bank ? (bank_missing(first, false) == 0) : have(gAt);   // all of a bank: the instrument is still sending it
    double heard;

    pthread_mutex_lock(&gTakeLock);
    heard = gHeardAt;
    pthread_mutex_unlock(&gTakeLock);

    if (come) {
        next_read();
        return;
    }

    // a bank is given its quiet from the last sound of it that came; asking again in the middle would cut it short
    if ((hardware_link_seconds() - ((bank && (heard > gAskedAt)) ? heard : gAskedAt)) < (bank ? (4.0 + gStore->reply) : gStore->reply)) {
        return;
    }

    if (bank && (bank_missing(first, true) == 0)) {
        next_read();
        return;
    }

    // an instrument that answers nothing for an empty place would take three times as long to pass over each
    if (gTries < ((bank || (hardware_store_answers() == 0)) ? TRIES : 2)) {
        gTries++;
        ask_or_fail();
        return;
    }

    if (bank) {
        for (int i = first; (i < (first + gStore->bankSize)) && (i < gStore->sounds); i++) {
            silent_place(i);
        }
    } else {
        silent_place(gAt);
    }

    if ((hardware_store_answers() == 0) && (bank || (gCount >= 8))) {
        fail(eHardwareNoReply);   // nothing is there, rather than eight empty places
        return;
    }
    next_read();
}

bool hardware_store_read(const tHardwareStoreDesc * d, const bool * wanted, uint8_t * sounds, uint8_t * places) {
    if (!start(d, wanted, eHardwareStoreReading)) {
        return false;
    }
    gOut    = sounds;
    gPlaces = places;
    return true;
}

// ---- writing - notes §2 ---------------------------------------------------------------------------------------

static void write_tick(void) {
    uint8_t  m[HARDWARE_SOUND_MAX];

    if (hardware_link_seconds() < gNextAt) {
        return;
    }

    if ((gAt < 0) || (++gPart >= gStore->parts)) {
        gCount += (gAt >= 0) ? 1 : 0;
        gPart   = 0;

        do {
            gAt++;
        } while ((gAt < gStore->sounds) && !gWanted[gAt]);

        if (gAt >= gStore->sounds) {
            gState = eHardwareStoreDone;
            return;
        }
    }
    uint32_t length = gStore->write(gAt, gIn + ((size_t)gAt * gStore->length), gPart, (gStore->device != NULL) ? gStore->device() : 0, m);
    bool     last   = (gCount == (gTotal - 1)) && (gPart == (gStore->parts - 1));

    if ((length == 0) || (hardware_link_send(m, length) != eHardwareSent)) {
        fail(eHardwareNotFound);
        return;
    }
    gNextAt = hardware_link_seconds() + gStore->gap + (last ? SETTLE_S : 0.0);
}

bool hardware_store_write(const tHardwareStoreDesc * d, const bool * wanted, const uint8_t * sounds) {
    for (int i = 0; i < d->sounds; i++) {
        if (wanted[i] && (d->writable != NULL) && !d->writable(i)) {
            hardware_store_stop();
            gWhy = eHardwareBadSlot;   // and nothing is sent
            return false;
        }
    }

    gIn = sounds;
    return start(d, wanted, eHardwareStoreWriting);
}

// ---------------------------------------------------------------------------------------------------------------

tHardwareStoreState hardware_store_tick(void) {
    if (((gState == eHardwareStoreReading) || (gState == eHardwareStoreWriting)) && begin()) {
        if (gState == eHardwareStoreReading) {
            read_tick();
        } else {
            write_tick();
        }
    }
    return gState;
}

tHardwareResult hardware_store_why(void) {
    return gWhy;
}

int hardware_store_answers(void) {
    pthread_mutex_lock(&gTakeLock);
    int answers = gAnswers;
    pthread_mutex_unlock(&gTakeLock);
    return answers;
}

int hardware_store_count(int * of) {
    int count = gCount;

    if (gTaking) {   // a bank brings sounds that were not asked for with it
        for (int i = 0; i < gStore->sounds; i++) {
            count += (gWanted[i] && have(i)) ? 1 : 0;
        }
    }
    *of = gTotal;
    return count;
}

void hardware_store_stop(void) {
    if (gTaking) {
        (void)hardware_link_listen(NULL);
    }
    pthread_mutex_lock(&gTakeLock);
    gTaking = false;
    free(gParts);
    gParts  = NULL;
    pthread_mutex_unlock(&gTakeLock);
    free(gWanted);
    gWanted = NULL;
    gState  = eHardwareStoreIdle;

    hardware_link_release(&gLock);
    hardware_link_pause(false);
}

// notes §3
bool hardware_store_same(const tHardwareStoreDesc * d, const uint8_t * a, const uint8_t * b) {
    uint8_t x[HARDWARE_SOUND_MAX], y[HARDWARE_SOUND_MAX];

    memcpy(x, a, d->length);
    memcpy(y, b, d->length);
    d->strip(x);
    d->strip(y);
    return memcmp(x, y, d->length) == 0;
}
