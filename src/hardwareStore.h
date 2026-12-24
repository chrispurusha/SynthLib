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

#ifndef __SYNTHLIB_HARDWARE_STORE_H__
#define __SYNTHLIB_HARDWARE_STORE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hardwareLink.h"

#ifdef __cplusplus
extern "C" {
#endif

// The sounds an instrument keeps in its own memory, read and written over hardwareLink. A product describes its
// instrument's messages; the asking, waiting, trying again and pacing are here. Main thread, all of it.

typedef struct {
    const char * instrument;                              // its name, for messages
    int          sounds;                                  // places, counted from 0 here
    int          bankSize;
    uint32_t     length;                                  // one sound as kept here, HARDWARE_SOUND_MAX at most
    int          parts;                                   // messages one sound is made of
    // notes §1: a request for one sound, or for a whole bank; either may be NULL
    uint32_t (*request)(int index, uint8_t device, uint8_t * out);
    uint32_t (*requestBank)(int bank, uint8_t device, uint8_t * out);
    // notes §1: the place a message is for, -1 when it is not a stored sound; its part of the sound into sound
    int (*take)(const uint8_t * m, size_t length, uint8_t * sound, int * part);
    // notes §2: a sound into a place; writable: NULL when every place is
    uint32_t (*write)(int index, const uint8_t * sound, int part, uint8_t device, uint8_t * out);
    bool (*writable)(int index);
    double reply;                                         // seconds a sound may take to come
    double gap;                                           // seconds after each written message
    void (*strip)(uint8_t * sound);                       // notes §3: what differs between two copies of one sound, to zero
    void (*name)(const uint8_t * sound, char * out);      // nameLength + 1
    void (*rename)(uint8_t * sound, const char * name);
    uint32_t nameLength;
    void (*label)(int number, char * out, size_t len);    // a place as the instrument shows it, from 1
    uint8_t (*device)(void);                              // NULL: none
    // notes §4: to and from the form the presets have; NULL when it is the same. fromPreset has the sound now in that
    // place in sound, and returns false if it needs one and there is none
    void (*toPreset)(const uint8_t * sound, uint8_t * preset);
    bool (*fromPreset)(const uint8_t * preset, uint8_t * sound, bool have);
    const char * advice;                                  // what to look at when it does not answer, or keeps nothing
} tHardwareStoreDesc;

typedef enum {
    eHardwareStoreIdle,
    eHardwareStoreReading,
    eHardwareStoreWriting,
    eHardwareStoreDone,
    eHardwareStoreFailed,
} tHardwareStoreState;

typedef enum {
    eHardwarePlaceUnknown,                                // not asked for
    eHardwarePlaceSilent,                                 // asked, no answer: empty, on an instrument that says nothing of one
    eHardwarePlaceRead,
} tHardwarePlace;

// notes §1: every place with wanted set; false when it cannot start, and hardware_store_why() says. sounds is sounds x length, places one for each; both the caller's until it ends
bool hardware_store_read(const tHardwareStoreDesc * d, const bool * wanted, uint8_t * sounds, uint8_t * places);
// notes §2: only writes; whoever calls it backs up before and compares after
bool hardware_store_write(const tHardwareStoreDesc * d, const bool * wanted, const uint8_t * sounds);

tHardwareStoreState hardware_store_tick(void);            // call it often
int hardware_store_count(int * of);                       // sounds so far, and how many there will be
tHardwareResult hardware_store_why(void);                 // it failed
int hardware_store_answers(void);                         // sounds that came in this read
void hardware_store_stop(void);                           // after it ends, or to cancel

bool hardware_store_same(const tHardwareStoreDesc * d, const uint8_t * a, const uint8_t * b);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_HARDWARE_STORE_H__
