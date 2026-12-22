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
// Notes: Docs/code-notes/synthlibMidiTimedAlsa.c.md - "// notes §k" refers there.

#if defined (__linux__)

#include <alsa/asoundlib.h>

#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

#include "synthlibMidiAlsa.h"
#include "synthlibMidiTimedAlsa.h"
#include "synthlibDefs.h"

#define ADDRESS_PRESENT    (0x10000u)
#define QUEUE_HZ           (4000u)    // notes §2: the kernel's own is 1000
#define CALIBRATE_MS       (1000)

static pthread_mutex_t                    gOpenLock   = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t                    gListenLock = PTHREAD_MUTEX_INITIALIZER;
static snd_seq_t *                        gSeq        = NULL;
static int                                gOutPort    = -1;
static int                                gInPort     = -1;
static int                                gQueue      = -1;
static int                                gWake       = -1;      // eventfd: work to do, or time to go
static pthread_t                          gThread;
static uint32_t                           gHeard      = 0;       // the source subscribed to; under gListenLock
static _Atomic uint64_t                   gQueueZero  = 0;       // notes §2: the host time of the queue's time 0
static _Atomic bool                       gOpen       = false;
static _Atomic bool                       gQuit       = false;
static _Atomic(tSynthLibMidiTimedReceive) gReceive    = NULL;
static _Atomic(void (*)(void))            gWork       = NULL;
static void                               (*gChanged)(void) = NULL;

static uint64_t now_nanos(void) {
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return ((uint64_t)t.tv_sec * 1000000000ull) + (uint64_t)t.tv_nsec;
}

static void wake(void) {
    uint64_t one = 1;

    (void)!write(gWake, &one, sizeof(one));
}

// notes §2: the queue's clock against the host's, from the quickest of a few readings
static bool calibrate(void) {
    snd_seq_queue_status_t * status = NULL;
    uint64_t                 best   = UINT64_MAX;
    uint64_t                 zero   = 0;

    snd_seq_queue_status_alloca(&status);

    for (int i = 0; i < 5; i++) {
        uint64_t before = now_nanos();

        if (snd_seq_get_queue_status(gSeq, gQueue, status) < 0) {
            continue;
        }
        uint64_t                    after = now_nanos();
        const snd_seq_real_time_t * at    = snd_seq_queue_status_get_real_time(status);

        if ((after - before) < best) {
            best = after - before;
            zero = before + (best / 2u) - (((uint64_t)at->tv_sec * 1000000000ull) + (uint64_t)at->tv_nsec);
        }
    }

    if (best == UINT64_MAX) {
        return false;
    }
    atomic_store(&gQueueZero, zero);
    return true;
}

// notes §3
static uint64_t arrival(const snd_seq_event_t * ev) {
    if ((ev->flags & SND_SEQ_TIME_STAMP_MASK) != SND_SEQ_TIME_STAMP_REAL) {
        return now_nanos();
    }
    return atomic_load(&gQueueZero) + ((uint64_t)ev->time.time.tv_sec * 1000000000ull) + (uint64_t)ev->time.time.tv_nsec;
}

static uint8_t realtime_status(int type) {
    switch (type) {
        case SND_SEQ_EVENT_CLOCK:    return 0xF8;
        case SND_SEQ_EVENT_START:    return 0xFA;
        case SND_SEQ_EVENT_CONTINUE: return 0xFB;
        case SND_SEQ_EVENT_STOP:     return 0xFC;
        case SND_SEQ_EVENT_SENSING:  return 0xFE;
        case SND_SEQ_EVENT_RESET:    return 0xFF;
        default:                     return 0;
    }
}

static void event_in(const snd_seq_event_t * ev) {
    if (ev->source.client == SND_SEQ_CLIENT_SYSTEM) {
        switch (ev->type) {
            case SND_SEQ_EVENT_PORT_START:
            case SND_SEQ_EVENT_PORT_EXIT:
            case SND_SEQ_EVENT_PORT_CHANGE:
                if (gChanged != NULL) {
                    gChanged();
                }
                break;

            default:
                break;
        }
        return;
    }
    tSynthLibMidiTimedReceive receive = atomic_load(&gReceive);
    uint8_t                   status  = realtime_status(ev->type);

    if ((receive != NULL) && (status != 0)) {
        receive(status, arrival(ev));
    }
}

static void * service(void * unused) {
    struct pollfd fds[2]     = {{0}};
    uint64_t      calibrated = now_nanos();

    (void)unused;
    snd_seq_poll_descriptors(gSeq, &fds[0], 1, POLLIN);
    fds[1].fd     = gWake;
    fds[1].events = POLLIN;

    while (atomic_load(&gQuit) == false) {
        int ready = poll(fds, 2, CALIBRATE_MS);

        if (ready < 0) {
            continue;    // a signal
        }

        if ((now_nanos() - calibrated) >= (CALIBRATE_MS * 1000000ull)) {
            (void)calibrate();
            calibrated = now_nanos();
        }

        if (ready == 0) {
            continue;
        }

        if ((fds[1].revents & POLLIN) != 0) {
            uint64_t count = 0;

            (void)!read(gWake, &count, sizeof(count));
            void     (*work)(void) = atomic_exchange(&gWork, NULL);

            if ((work != NULL) && (atomic_load(&gQuit) == false)) {
                work();
            }
        }
        snd_seq_event_t * ev = NULL;

        while (snd_seq_event_input(gSeq, &ev) >= 0) {
            if (ev != NULL) {
                event_in(ev);
            }
        }
    }

    return NULL;
}

static bool make_ports(const char * clientName) {
    snd_seq_port_info_t * in = NULL;

    snd_seq_port_info_alloca(&in);
    snd_seq_set_client_name(gSeq, clientName);
    gQueue   = snd_seq_alloc_queue(gSeq);
    gOutPort = snd_seq_create_simple_port(gSeq, "Out", SND_SEQ_PORT_CAP_READ, SND_SEQ_PORT_TYPE_APPLICATION);

    snd_seq_port_info_set_name(in, "In");
    snd_seq_port_info_set_capability(in, SND_SEQ_PORT_CAP_WRITE);
    snd_seq_port_info_set_type(in, SND_SEQ_PORT_TYPE_APPLICATION);
    snd_seq_port_info_set_midi_channels(in, 16);
    snd_seq_port_info_set_timestamping(in, 1);
    snd_seq_port_info_set_timestamp_real(in, 1);
    snd_seq_port_info_set_timestamp_queue(in, gQueue);

    if ((gQueue < 0) || (gOutPort < 0) || (snd_seq_create_port(gSeq, in) < 0)) {
        return false;
    }
    gInPort  = snd_seq_port_info_get_port(in);
    (void)snd_seq_connect_from(gSeq, gInPort, SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE);

    snd_seq_queue_timer_t * timer = NULL;

    snd_seq_queue_timer_alloca(&timer);

    if (snd_seq_get_queue_timer(gSeq, gQueue, timer) >= 0) {
        snd_seq_queue_timer_set_resolution(timer, QUEUE_HZ);
        (void)snd_seq_set_queue_timer(gSeq, gQueue, timer);
    }
    return (snd_seq_start_queue(gSeq, gQueue, NULL) >= 0) && (snd_seq_drain_output(gSeq) >= 0) && calibrate();
}

bool synthlib_midi_timed_open(const char * clientName, void (*changed)(void)) {
    pthread_mutex_lock(&gOpenLock);

    if (atomic_load(&gOpen) == false) {
        if (snd_seq_open(&gSeq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0) {
            LOG_ERROR("ALSA sequencer: cannot open\n");
            gSeq = NULL;
        } else {
            gChanged = changed;
            gWake    = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);

            if ((gWake >= 0) && make_ports(clientName) && (pthread_create(&gThread, NULL, service, NULL) == 0)) {
                atomic_store(&gOpen, true);
            } else {
                LOG_ERROR("ALSA sequencer: cannot make the ports, the queue or the thread\n");
                snd_seq_close(gSeq);
                gSeq = NULL;

                if (gWake >= 0) {
                    close(gWake);
                }
            }
        }
    }
    bool open = atomic_load(&gOpen);

    pthread_mutex_unlock(&gOpenLock);
    return open;
}

// notes §5: the thread runs this library's code, so it ends before the library is unloaded
__attribute__((destructor)) static void close_timed(void) {
    if (atomic_exchange(&gOpen, false) == false) {
        return;
    }
    atomic_store(&gQuit, true);
    wake();
    pthread_join(gThread, NULL);
    snd_seq_close(gSeq);
    close(gWake);
}

uint32_t synthlib_midi_timed_address(MIDIEndpointRef endpoint) {
    bool input  = false;
    bool paced  = false;
    int  client = 0;
    int  port   = 0;

    if ((endpoint == 0) || !synthlib_midi_alsa_address(endpoint, &input, &client, &port, &paced)) {
        return 0;
    }
    return ADDRESS_PRESENT | ((uint32_t)client << 8) | (uint32_t)port;
}

// notes §2
static bool encode(snd_seq_event_t * ev, const uint8_t * data, uint32_t length) {
    static const uint8_t kLength[8] = {3, 3, 3, 3, 2, 2, 3, 0};
    uint8_t              status     = data[0];
    uint8_t              channel    = status & 0x0F;
    uint8_t              one        = (length > 1) ? data[1] : 0;
    uint8_t              two        = (length > 2) ? data[2] : 0;

    if (status < 0x80) {
        return false;
    }

    if (status >= 0xF0) {
        switch (status) {
            case 0xF2:
                snd_seq_ev_set_fixed(ev);
                ev->type               = SND_SEQ_EVENT_SONGPOS;
                ev->data.control.value = one | (two << 7);
                return length == 3;

            case 0xF8: ev->type = SND_SEQ_EVENT_CLOCK;    break;
            case 0xFA: ev->type = SND_SEQ_EVENT_START;    break;
            case 0xFB: ev->type = SND_SEQ_EVENT_CONTINUE; break;
            case 0xFC: ev->type = SND_SEQ_EVENT_STOP;     break;
            case 0xFE: ev->type = SND_SEQ_EVENT_SENSING;  break;
            case 0xFF: ev->type = SND_SEQ_EVENT_RESET;    break;
            default:   return false;
        }

        snd_seq_ev_set_fixed(ev);
        return length == 1;
    }

    if (length != kLength[(status >> 4) & 7]) {
        return false;
    }

    switch (status & 0xF0) {
        case 0x80: snd_seq_ev_set_noteoff(ev, channel, one, two);                            break;
        case 0x90: snd_seq_ev_set_noteon(ev, channel, one, two);                             break;
        case 0xA0: snd_seq_ev_set_keypress(ev, channel, one, two);                           break;
        case 0xB0: snd_seq_ev_set_controller(ev, channel, one, two);                         break;
        case 0xC0: snd_seq_ev_set_pgmchange(ev, channel, one);                               break;
        case 0xD0: snd_seq_ev_set_chanpress(ev, channel, one);                               break;
        default:   snd_seq_ev_set_pitchbend(ev, channel, (one | (two << 7)) - 8192);         break;
    }

    return true;
}

bool synthlib_midi_timed_send(uint32_t address, const uint8_t * data, uint32_t length, uint64_t hostTime) {
    snd_seq_event_t ev;

    if ((atomic_load(&gOpen) == false) || ((address & ADDRESS_PRESENT) == 0) || (data == NULL) || (length == 0)) {
        return false;
    }
    snd_seq_ev_clear(&ev);

    if (encode(&ev, data, length) == false) {
        return false;
    }
    snd_seq_ev_set_source(&ev, gOutPort);
    snd_seq_ev_set_dest(&ev, (address >> 8) & 0xFF, address & 0xFF);

    if (hostTime > now_nanos()) {
        uint64_t            due = hostTime - atomic_load(&gQueueZero);
        snd_seq_real_time_t at  = {(unsigned int)(due / 1000000000ull), (unsigned int)(due % 1000000000ull)};

        snd_seq_ev_schedule_real(&ev, gQueue, 0, &at);
    } else {
        snd_seq_ev_set_direct(&ev);
    }
    return snd_seq_event_output_direct(gSeq, &ev) >= 0;
}

bool synthlib_midi_timed_listen(uint32_t address, tSynthLibMidiTimedReceive receive) {
    bool ok = true;

    if (atomic_load(&gOpen) == false) {
        return false;
    }
    pthread_mutex_lock(&gListenLock);

    if (gHeard != 0) {
        (void)snd_seq_disconnect_from(gSeq, gInPort, (gHeard >> 8) & 0xFF, gHeard & 0xFF);
        gHeard = 0;
    }
    atomic_store(&gReceive, (address != 0) ? receive : NULL);

    if (address != 0) {
        ok = snd_seq_connect_from(gSeq, gInPort, (address >> 8) & 0xFF, address & 0xFF) >= 0;

        if (ok) {
            gHeard = address;
        }
    }
    pthread_mutex_unlock(&gListenLock);
    return ok;
}

void synthlib_midi_timed_defer(void (*work)(void)) {
    if (atomic_load(&gOpen) == true) {
        atomic_store(&gWork, work);
        wake();
    }
}

#endif // __linux__
