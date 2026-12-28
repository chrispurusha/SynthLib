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
// Notes: Docs/code-notes/synthlibMidi.c.md - "// notes §k" refers there.

#if defined (__APPLE__)    // synthlibMidiWin.c and synthlibMidiAlsa.c elsewhere

// See synthlibMidi.h for what this is and which of the two apps' versions it inherited from.

#ifdef __cplusplus
extern "C" {
#endif

#include <stdio.h>
#include <pthread.h>

#include "synthlibMidi.h"
#include "synthlibDefs.h"

static MIDIPortRef     gOutPort   = 0;
static pthread_mutex_t gSendMutex = PTHREAD_MUTEX_INITIALIZER;

// notes §1
#define PACKET_BYTES    (32 * 1024)    // a packet's length is 16 bits: a longer message goes as several
static uint8_t         gPacketBuf[PACKET_BYTES + sizeof(MIDIPacketList)];

void synthlib_midi_set_out_port(MIDIPortRef port) {
    gOutPort = port;
}

bool synthlib_midi_send_to(const uint8_t * data, uint32_t length, MIDIEndpointRef dest) {
    if ((gOutPort == 0) || (dest == 0) || (data == NULL) || (length == 0)) {
        return false;
    }

    if (length > SYNTHLIB_MIDI_MAX_MESSAGE) {
        LOG_ERROR("MIDI message of %u bytes exceeds the %u byte maximum, not sent\n",
                  (unsigned)length, (unsigned)SYNTHLIB_MIDI_MAX_MESSAGE);
        return false;
    }
    pthread_mutex_lock(&gSendMutex);

    MIDIPacketList * pktList = (MIDIPacketList *)gPacketBuf;
    bool             ok      = true;

    for (uint32_t at = 0; ok && (at < length); at += PACKET_BYTES) {
        uint32_t     part = ((length - at) < PACKET_BYTES) ? (length - at) : PACKET_BYTES;
        MIDIPacket * pkt  = MIDIPacketListAdd(pktList, sizeof(gPacketBuf), MIDIPacketListInit(pktList), 0, part, data + at);
        OSStatus     err  = (pkt != NULL) ? MIDISend(gOutPort, dest, pktList) : kMIDIUnknownError;

        if (err != noErr) {
            LOG_ERROR("MIDISend error %d\n", (int)err);
            ok = false;
        }
    }

    pthread_mutex_unlock(&gSendMutex);

    return ok;
}

#ifdef __cplusplus
}
#endif

#endif // __APPLE__
