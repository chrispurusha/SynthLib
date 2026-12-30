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
// Notes: Docs/code-notes/hardwareLink.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardwareLink.h"
#include "soundFiles.h"

// notes §7: an editor-less build has no link either
#if defined (__APPLE__) && !defined (SYNTHLIB_NO_EDITOR)
#define HARDWARE_LINK_COREMIDI    (1)
#include <fcntl.h>
#include <strings.h>
#include <sys/file.h>
#include <time.h>
#include <unistd.h>
#include <CoreMIDI/CoreMIDI.h>
#include <mach/mach_time.h>
#endif

#define NAME_LENGTH        (256)
#define READ_LIMIT         (4 * 1024 * 1024)
#define IDENTIFY_WAIT_S    (2.0)

typedef void (*tListener)(const uint8_t * m, size_t length);
typedef void (*tChannelListener)(const uint8_t m[3]);
typedef void (*tControllerListener)(uint8_t channel, uint8_t number, uint8_t value);

static const tHardwareLinkDesc * gDesc;
static char                      gChosen[NAME_LENGTH];

static _Atomic bool              gReading, gIdentifying;
static _Atomic(tListener)       gListener;
static _Atomic(tControllerListener) gControllers;
static _Atomic(tChannelListener)    gChannel;
static _Atomic double            gHeard;

// The read - notes §4
static uint8_t *                 gRead;
static _Atomic size_t            gReadLength;
static _Atomic int               gReadCount, gReadNext;
static _Atomic double            gReadAsked;
static _Atomic bool              gReadOver;
static double                    gReadStarted;
static uint8_t                   gReadDevice;

static _Atomic int               gIdentified = -1;
static double                    gIdentifyStarted;

void hardware_link_init(const tHardwareLinkDesc * desc) {
    gDesc = desc;
}

void hardware_link_set_port(const char * name) {
    snprintf(gChosen, sizeof(gChosen), "%s", name);
}

const char * hardware_link_chosen_port(void) {
    return gChosen;
}

const char * hardware_link_port(void) {
    return (gChosen[0] != '\0') ? gChosen : gDesc->defaultPort;
}

static void received(const uint8_t * m, size_t length);

#ifdef HARDWARE_LINK_COREMIDI

static MIDIClientRef   gClient;
static MIDIPortRef     gOut, gIn;
static MIDIEndpointRef gSource;

double hardware_link_seconds(void) {
    return (double)clock_gettime_nsec_np(CLOCK_MONOTONIC) * 1e-9;
}

static bool endpoint_name(MIDIEndpointRef endpoint, char * out, size_t len) {
    CFStringRef name = NULL;

    if ((MIDIObjectGetStringProperty(endpoint, kMIDIPropertyDisplayName, &name) != noErr) || (name == NULL)) {
        return false;
    }
    bool        ok   = CFStringGetCString(name, out, (CFIndex)len, kCFStringEncodingUTF8);

    CFRelease(name);
    return ok;
}

// notes §1: the port of exactly this name, else, where the plug-in allows it, the first that contains it
static int find_port(const char * port, bool input) {
    int count = (int)(input ? MIDIGetNumberOfSources() : MIDIGetNumberOfDestinations());

    for (int part = 0; (port[0] != '\0') && (part <= (gDesc->partOfName ? 1 : 0)); part++) {
        for (int i = 0; i < count; i++) {
            char text[NAME_LENGTH];

            if (  endpoint_name(input ? MIDIGetSource((ItemCount)i) : MIDIGetDestination((ItemCount)i), text, sizeof(text))
               && ((part == 0) ? (strcmp(text, port) == 0) : (strcasestr(text, port) != NULL))) {
                return i;
            }
        }
    }

    return -1;
}

int hardware_link_port_count(void) {
    return (int)MIDIGetNumberOfDestinations();
}

bool hardware_link_port_name(int index, char * out, size_t len) {
    return endpoint_name(MIDIGetDestination((ItemCount)index), out, len);
}

int hardware_link_port_index(void) {
    return find_port(hardware_link_port(), false);
}

int hardware_link_input_index(void) {
    return find_port((gDesc->inputPort != NULL) ? gDesc->inputPort : hardware_link_port(), true);
}

// notes §2
static bool lock_instrument(int * lock) {
    char   path[1100];

    if (*lock >= 0) {
        return true;
    }
    snprintf(path, sizeof(path) - 32, "%s", gDesc->presetsPath());
    char * slash = strrchr(path, '/');

    if (slash == NULL) {
        return false;
    }
    snprintf(slash + 1, 32, "hardware.lock");
    sound_file_make_folders(path);
    *lock = open(path, O_RDWR | O_CREAT, 0644);

    if ((*lock >= 0) && (flock(*lock, LOCK_EX | LOCK_NB) == 0)) {
        return true;
    }

    if (*lock >= 0) {
        close(*lock);
    }
    *lock = -1;
    return false;
}

void hardware_link_release(int * lock) {
    if (*lock >= 0) {
        close(*lock);      // the lock goes with the descriptor
        *lock = -1;
    }
}

static bool client_ready(void) {
    if (gClient == 0) {
        CFStringRef name = CFStringCreateWithCString(NULL, gDesc->client, kCFStringEncodingUTF8);

        if (MIDIClientCreate(name, NULL, NULL, &gClient) != noErr) {
            gClient = 0;
        }
        CFRelease(name);
    }

    if ((gClient != 0) && (gOut == 0) && (MIDIOutputPortCreate(gClient, CFSTR("Out"), &gOut) != noErr)) {
        gOut = 0;
    }
    return gOut != 0;
}

static MIDITimeStamp ticks_in(double seconds);

tHardwareResult hardware_link_send_in(const uint8_t * data, uint32_t length, double seconds) {
    if (!client_ready()) {
        return eHardwareNoMidi;
    }
    int              port   = hardware_link_port_index();

    if (port < 0) {
        return eHardwareNotFound;
    }
    Byte             buffer[HARDWARE_SOUND_MAX + 256];
    MIDIPacketList * list   = (MIDIPacketList *)buffer;
    MIDIPacket *     packet = MIDIPacketListAdd(list, sizeof(buffer), MIDIPacketListInit(list), ticks_in(seconds), length, data);

    return ((packet != NULL) && (MIDISend(gOut, MIDIGetDestination((ItemCount)port), list) == noErr)) ? eHardwareSent : eHardwareNoMidi;
}

tHardwareResult hardware_link_send(const uint8_t * data, uint32_t length) {
    return hardware_link_send_in(data, length, 0.0);
}

// notes §12
static void take_channel(uint8_t b) {
    static uint8_t   m[3];
    static int       n, whole;
    tChannelListener listener = atomic_load(&gChannel);

    if (b >= 0x80) {
        m[0]  = b;
        m[2]  = 0;
        n     = (b < 0xF0) ? 1 : 0;
        whole = ((b & 0xE0) == 0xC0) ? 2 : 3;     // program and pressure have one value
    } else if (n > 0) {
        m[n++] = b;
    }

    if ((n > 0) && (n == whole)) {
        n = 1;     // running status

        if (listener != NULL) {
            listener(m);
        }
    }
}

// notes §8
static void take_controller(uint8_t b) {
    static uint8_t      m[3];
    static int          n;
    tControllerListener listener = atomic_load(&gControllers);

    if (b >= 0x80) {
        m[0] = b;
        n    = ((b & 0xF0) == 0xB0) ? 1 : 0;
    } else if (n > 0) {
        m[n++] = b;
    }

    if (n == 3) {
        n = 1;     // running status

        if (listener != NULL) {
            listener(m[0] & 0x0F, m[1], m[2]);
        }
    }
}

static void midi_input(const MIDIPacketList * list, void * port, void * source) {
    static uint8_t     m[HARDWARE_MESSAGE_MAX];
    static size_t      n;
    static bool        inside;
    const MIDIPacket * packet = &list->packet[0];

    (void)port;
    (void)source;

    for (UInt32 i = 0; i < list->numPackets; i++) {
        for (UInt16 k = 0; k < packet->length; k++) {
            uint8_t b = packet->data[k];

            if (b >= 0xF8) {
                continue;      // real time, which may come inside a message
            }
            take_controller(b);
            take_channel(b);

            if (b == 0xF0) {
                n      = 0;
                inside = true;
            }
            inside = inside && ((b < 0x80) || (b == 0xF0) || (b == 0xF7)) && (n < sizeof(m));

            if (!inside) {
                continue;
            }
            m[n++] = b;
            atomic_store(&gHeard, hardware_link_seconds());

            if (b == 0xF7) {
                inside = false;
                received(m, n);
            }
        }

        packet = MIDIPacketNext(packet);
    }
}

// One connection, which a read, an identify and a listener share
static tHardwareResult connect_input(void) {
    if (!client_ready()) {
        return eHardwareNoMidi;
    }

    if ((gIn == 0) && (MIDIInputPortCreate(gClient, CFSTR("In"), midi_input, NULL, &gIn) != noErr)) {
        gIn = 0;
        return eHardwareNoMidi;
    }
    int             port   = hardware_link_input_index();
    MIDIEndpointRef source = (port >= 0) ? MIDIGetSource((ItemCount)port) : 0;

    if (source == 0) {
        return eHardwareNotFound;
    }

    if (source == gSource) {
        return eHardwareSent;
    }

    if (gSource != 0) {
        MIDIPortDisconnectSource(gIn, gSource);
    }
    gSource = (MIDIPortConnectSource(gIn, source, NULL) == noErr) ? source : 0;
    return (gSource != 0) ? eHardwareSent : eHardwareNoMidi;
}

static void disconnect_if_idle(void) {
    if ((gSource != 0) && !atomic_load(&gReading) && !atomic_load(&gIdentifying) && (atomic_load(&gListener) == NULL) && (atomic_load(&gControllers) == NULL) && (atomic_load(&gChannel) == NULL)) {
        MIDIPortDisconnectSource(gIn, gSource);
        gSource = 0;
    }
}

// ---- notes to the instrument - notes §9 -----------------------------------------------------------------------

#define PLAY_LEAD_S      (0.003)    // ahead of the block, so that its first message is still to come
#define PLAY_ADRIFT_S    (0.030)    // further from the clock than this and it starts again from it
#define PLAY_FOLLOW      (0.05)

static _Atomic MIDIEndpointRef gPlayTo;
static double                  gTicksASecond;

static void find_ticks(void) {
    if (gTicksASecond == 0.0) {
        mach_timebase_info_data_t base;

        mach_timebase_info(&base);
        gTicksASecond = 1e9 * (double)base.denom / (double)base.numer;
    }
}

static MIDITimeStamp ticks_in(double seconds) {     // 0: at once
    if (seconds <= 0.0) {
        return 0;
    }
    find_ticks();
    return mach_absolute_time() + (MIDITimeStamp)(seconds * gTicksASecond);
}

static double host_seconds(void) {
    return (double)mach_absolute_time() / gTicksASecond;
}

void hardware_link_play_find(void) {
    int port = client_ready() ? hardware_link_port_index() : -1;

    find_ticks();
    atomic_store(&gPlayTo, (port >= 0) ? MIDIGetDestination((ItemCount)port) : 0);
}

static void play_at(const uint8_t m[3], double when) {
    MIDIEndpointRef to     = atomic_load(&gPlayTo);
    MIDIPacketList  list;
    MIDIPacket *    packet = MIDIPacketListInit(&list);
    size_t          length = ((m[0] & 0xE0) == 0xC0) ? 2 : 3;     // program and pressure have one value

    if (to != 0) {
        packet = MIDIPacketListAdd(&list, sizeof(list), packet, (when > 0.0) ? (MIDITimeStamp)(when * gTicksASecond) : 0, length, m);

        if (packet != NULL) {
            (void)MIDISend(gOut, to, &list);
        }
    }
}

static void play_next(tHardwarePlayer * p, const uint8_t m[3], double when) {      // never ahead of what went before: notes §9
    p->last = (when > p->last) ? when : p->last;
    play_at(m, p->last);
}

void hardware_player_block(tHardwarePlayer * p, uint32_t frames, double rate) {
    if (atomic_load(&gPlayTo) == 0) {
        return;
    }
    double now = host_seconds(), next = p->at + p->length;

    p->at     = (fabs(now - next) > PLAY_ADRIFT_S) ? now : (next + (PLAY_FOLLOW * (now - next)));
    p->length = frames / rate;
}

void hardware_player_send(tHardwarePlayer * p, const uint8_t m[3], double secondsIn) {
    uint8_t status = m[0] & 0xF0, key = m[1] & 0x7F;

    if (atomic_load(&gPlayTo) == 0) {
        return;
    }

    if ((status == 0x90) && (m[2] > 0)) {
        p->held[key / 32] |= 1u << (key % 32);
        p->channel         = m[0] & 0x0F;
    } else if ((status == 0x80) || (status == 0x90)) {
        p->held[key / 32] &= ~(1u << (key % 32));
    }
    play_next(p, m, p->at + secondsIn + PLAY_LEAD_S);
}

void hardware_player_quiet(tHardwarePlayer * p) {
    for (uint8_t key = 0; key < 128; key++) {
        if ((p->held[key / 32] & (1u << (key % 32))) != 0) {
            play_next(p, (const uint8_t[3]){(uint8_t)(0x80 | p->channel), key, 64}, p->at + p->length + PLAY_LEAD_S);
        }
    }

    memset(p->held, 0, sizeof(p->held));
}

#else

void hardware_link_play_find(void) {
}

void hardware_player_block(tHardwarePlayer * p, uint32_t frames, double rate) {
    (void)p;
    (void)frames;
    (void)rate;
}

void hardware_player_send(tHardwarePlayer * p, const uint8_t m[3], double secondsIn) {
    (void)p;
    (void)m;
    (void)secondsIn;
}

void hardware_player_quiet(tHardwarePlayer * p) {
    (void)p;
}

// notes §7: nothing is sent, so the claim always succeeds - two instances cannot fight over the instrument
double hardware_link_seconds(void) {
    return 0.0;
}

int hardware_link_port_count(void) {
    return 0;
}

bool hardware_link_port_name(int index, char * out, size_t len) {
    (void)index;

    if (len > 0) {
        out[0] = '\0';
    }
    return false;
}

int hardware_link_port_index(void) {
    return -1;
}

int hardware_link_input_index(void) {
    return -1;
}

static bool lock_instrument(int * lock) {
    *lock = 0;
    return true;
}

void hardware_link_release(int * lock) {
    *lock = -1;
}

tHardwareResult hardware_link_send_in(const uint8_t * data, uint32_t length, double seconds) {
    (void)data;
    (void)length;
    (void)seconds;
    return eHardwareNoMidi;
}

tHardwareResult hardware_link_send(const uint8_t * data, uint32_t length) {
    (void)data;
    (void)length;
    (void)received;
    return eHardwareNoMidi;
}

static tHardwareResult connect_input(void) {
    return eHardwareNoMidi;
}

static void disconnect_if_idle(void) {
}

#endif

// ---- one owner - notes §2, §11 ----------------------------------------------------------------------------------

static bool gPaused;

void hardware_link_pause(bool paused) {
    gPaused = paused;
}

bool hardware_link_claim(int * lock) {
    if (gPaused) {
        hardware_link_release(lock);
        return false;
    }
    return lock_instrument(lock);
}

bool hardware_link_claim_paused(int * lock) {
    return lock_instrument(lock);
}

// ---- a sound to the edit buffer - notes §3 --------------------------------------------------------------------

tHardwareClaim hardware_sender_claim(tHardwareSender * s, bool on) {
    if (!on) {
        hardware_link_release(&s->lock);
    }

    if (!on || !hardware_link_claim(&s->lock)) {
        s->sent = false;      // all of the sound once the instrument is free
        s->due  = 0;
        return on ? eHardwareTaken : eHardwareOff;
    }
    return eHardwareHeld;
}

static tHardwareResult send_part(const uint8_t * sound, int part, uint8_t device) {
    uint8_t m[HARDWARE_SOUND_MAX];

    return hardware_link_send(m, gDesc->soundMessage(sound, part, device, m));
}

bool hardware_sender_ready(tHardwareSender * s, uint8_t device) {
    if (s->due == 0) {
        return true;
    }

    if ((hardware_link_seconds() - s->sentAt) >= (gDesc->settle * (gDesc->soundMessages - s->due + 1))) {
        s->due--;

        if (s->due > 0) {
            (void)send_part(s->last, gDesc->soundMessages - s->due, device);
        }
    }
    return false;
}

bool hardware_sender_differs(const tHardwareSender * s, const uint8_t * sound) {
    return !s->sent || (memcmp(sound, s->last, gDesc->soundLength) != 0);
}

void hardware_sender_has(tHardwareSender * s, const uint8_t * sound) {
    memcpy(s->last, sound, gDesc->soundLength);
}

bool hardware_sender_send(tHardwareSender * s, const uint8_t * sound, uint8_t device, tHardwareResult * r) {
    if (!hardware_sender_differs(s, sound) || ((hardware_link_seconds() - s->sentAt) < gDesc->interval)) {
        return false;
    }
    *r        = send_part(sound, 0, device);
    hardware_sender_has(s, sound);
    s->sentAt = hardware_link_seconds();
    s->sent   = (*r == eHardwareSent);
    s->due    = s->sent ? gDesc->soundMessages : 0;
    return true;
}

// ---- reading the sounds - notes §4 ----------------------------------------------------------------------------

static tHardwareResult ask_for(int index) {
    uint8_t m[64];

    atomic_store(&gReadAsked, hardware_link_seconds());
    return hardware_link_send(m, gDesc->request(index, gReadDevice, m));
}

static void ask_for_next(void) {
    int next = atomic_fetch_add(&gReadNext, 1) + 1;

    if (next >= gDesc->sounds) {
        atomic_store(&gReadOver, true);
    } else {
        (void)ask_for(next);
    }
}

static void read_message(const uint8_t * m, size_t length) {
    tHardwareMessage what = gDesc->judge(m, length);
    size_t           at   = atomic_load(&gReadLength);

    if (what == eHardwareMessageEnd) {
        atomic_store(&gReadOver, true);
    }

    if ((what == eHardwareMessageDrop) || (what == eHardwareMessageEnd) || ((at + length) > READ_LIMIT)) {
        return;
    }
    memcpy(&gRead[at], m, length);
    atomic_store(&gReadLength, at + length);

    if (what == eHardwareMessageSound) {
        atomic_fetch_add(&gReadCount, 1);

        if (gDesc->sounds > 0) {
            ask_for_next();
        }
    }
}

tHardwareResult hardware_link_read_start(uint8_t device) {
    hardware_link_read_stop();

    if ((gRead == NULL) && ((gRead = (uint8_t *)malloc(READ_LIMIT)) == NULL)) {
        return eHardwareNoMidi;
    }
    atomic_store(&gReadLength, 0);
    atomic_store(&gReadCount, 0);
    atomic_store(&gReadNext, 0);
    atomic_store(&gReadOver, false);
    atomic_store(&gHeard, 0.0);
    gReadDevice  = device;

    tHardwareResult r = connect_input();

    if (r != eHardwareSent) {
        return r;
    }
    gReadStarted = hardware_link_seconds();
    atomic_store(&gReading, true);
    return ask_for(0);
}

tHardwareReadState hardware_link_read_state(void) {
    if (!atomic_load(&gReading)) {
        return eHardwareReadIdle;
    }
    double now    = hardware_link_seconds();
    double silent = now - atomic_load(&gHeard);

    if (!atomic_load(&gReadOver) && (gDesc->skip > 0.0) && ((now - atomic_load(&gReadAsked)) > gDesc->skip) && (silent > gDesc->skip)) {
        ask_for_next();      // an empty location does not answer
    }

    if (atomic_load(&gReadOver)) {
        return eHardwareReadDone;
    }

    if (atomic_load(&gReadCount) == 0) {
        return ((now - gReadStarted) > gDesc->firstWait) ? eHardwareReadTimedOut : eHardwareReadWaiting;
    }
    return ((gDesc->skip <= 0.0) && (silent > gDesc->quiet)) ? eHardwareReadDone : eHardwareReadReceiving;
}

int hardware_link_read_count(void) {
    return atomic_load(&gReadCount);
}

bool hardware_link_read_save(const char * path) {
    return sound_file_write(path, gRead, atomic_load(&gReadLength));
}

void hardware_link_read_stop(void) {
    atomic_store(&gReading, false);
    disconnect_if_idle();
}

// ---- which instrument, and on what id - notes §5 --------------------------------------------------------------

static void identify_message(const uint8_t * m, size_t length) {
    if (  (length > (5 + gDesc->identityLength)) && (m[1] == 0x7E) && (m[3] == 0x06) && (m[4] == 0x02)
       && (memcmp(&m[5], gDesc->identity, gDesc->identityLength) == 0)) {
        atomic_store(&gIdentified, (int)m[2]);
        atomic_store(&gIdentifying, false);
    }
}

tHardwareResult hardware_link_identify_start(void) {
    static const uint8_t kRequest[6] = {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7};   // to every device on the port

    if ((gDesc->identityLength == 0) || atomic_load(&gReading) || (hardware_link_port()[0] == '\0')) {
        return eHardwareNotFound;
    }
    tHardwareResult      r           = connect_input();

    if (r != eHardwareSent) {
        return r;
    }
    atomic_store(&gIdentified, -1);
    gIdentifyStarted = hardware_link_seconds();
    atomic_store(&gIdentifying, true);
    return hardware_link_send(kRequest, sizeof(kRequest));
}

int hardware_link_identified(void) {
    int id = atomic_exchange(&gIdentified, -1);

    if ((id >= 0) || (atomic_load(&gIdentifying) && ((hardware_link_seconds() - gIdentifyStarted) > IDENTIFY_WAIT_S))) {
        atomic_store(&gIdentifying, false);
        disconnect_if_idle();
    }
    return id;
}

// ---- what comes in - notes §6 ---------------------------------------------------------------------------------

static void received(const uint8_t * m, size_t length) {
    tListener listener = atomic_load(&gListener);

    if (atomic_load(&gIdentifying)) {
        identify_message(m, length);
    } else if (atomic_load(&gReading) && !atomic_load(&gReadOver)) {
        read_message(m, length);
    }

    if (listener != NULL) {
        listener(m, length);
    }
}

tHardwareResult hardware_link_listen(void ( *message )(const uint8_t * m, size_t length)) {
    atomic_store(&gListener, message);

    if (message == NULL) {
        disconnect_if_idle();
        return eHardwareSent;
    }
    tHardwareResult r = connect_input();

    if (r != eHardwareSent) {
        atomic_store(&gListener, NULL);
    }
    return r;
}

double hardware_link_heard(void) {
    return atomic_load(&gHeard);
}

tHardwareResult hardware_link_listen_channel(void ( *message )(const uint8_t m[3])) {
    atomic_store(&gChannel, message);

    if (message == NULL) {
        disconnect_if_idle();
        return eHardwareSent;
    }
    tHardwareResult r = connect_input();

    if (r != eHardwareSent) {
        atomic_store(&gChannel, NULL);
    }
    return r;
}

tHardwareResult hardware_link_listen_controllers(void ( *controller )(uint8_t channel, uint8_t number, uint8_t value)) {
    atomic_store(&gControllers, controller);

    if (controller == NULL) {
        disconnect_if_idle();
        return eHardwareSent;
    }
    tHardwareResult r = connect_input();

    if (r != eHardwareSent) {
        atomic_store(&gControllers, NULL);
    }
    return r;
}
