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

#ifndef __SYNTHLIB_HARDWARE_LINK_H__
#define __SYNTHLIB_HARDWARE_LINK_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A plug-in's link to the instrument it reproduces, over MIDI. The plug-in gives the messages; the ports, the claim,
// the pacing and the reading are here. On a system with no MIDI layer for it yet every send answers eHardwareNoMidi.

typedef enum {
    eHardwareSent,
    eHardwareNotFound,         // the port is not there
    eHardwareNoMidi,           // the system refused the client, the port or the send
    eHardwareBusy,             // notes §2: another instance has the instrument
    eHardwareBadSlot,          // the plug-in refuses to write there
    eHardwareNoReply,          // asked, and nothing came back
} tHardwareResult;

typedef enum {
    eHardwareReadIdle,
    eHardwareReadWaiting,      // asked, nothing yet
    eHardwareReadReceiving,
    eHardwareReadDone,
    eHardwareReadTimedOut,     // nothing came
} tHardwareReadState;

typedef enum {
    eHardwareMessageKeep,      // part of what is read
    eHardwareMessageSound,     // kept, and completes a sound: one more read, and the next is asked for
    eHardwareMessageDrop,
    eHardwareMessageEnd,       // dropped, and everything wanted has come
} tHardwareMessage;

#define HARDWARE_SOUND_MAX      (1024)    // the longest sound and the longest message sent
#define HARDWARE_MESSAGE_MAX    (8192)    // the longest message received

typedef struct {
    const char * client;                  // the name the system's MIDI lists show
    const char * (*presetsPath)(void);    // notes §2: the lock goes beside this file
    // notes §1: the ports
    const char * defaultPort;             // the one used while none is chosen; "" none
    const char * inputPort;               // NULL: the input of the same name as the output
    bool         partOfName;              // a port matches when its name contains this one, in any case
    // notes §3: a sound to the instrument's edit buffer. NULL when the plug-in sends its own way
    uint32_t (*soundMessage)(const uint8_t * sound, int part, uint8_t device, uint8_t * out);
    uint32_t     soundLength;
    int          soundMessages;
    double       settle;                  // seconds after each message
    double       interval;                // and at least this between two sounds
    // notes §4: every sound the instrument holds. NULL when it cannot be read this way
    uint32_t (*request)(int index, uint8_t device, uint8_t * out);
    tHardwareMessage (*judge)(const uint8_t * m, size_t length);
    int      sounds;                      // asked for one at a time; 0 when one request brings them all
    double   firstWait, quiet;            // seconds for the first to come, and of silence that end it
    double   skip;                        // seconds after which an unanswered request is passed over; 0 never
    // notes §5: what follows F0 7E <id> 06 02 in the instrument's identity reply
    uint8_t  identity[4];
    uint32_t identityLength;
} tHardwareLinkDesc;

void hardware_link_init(const tHardwareLinkDesc * desc);    // static storage; once per process, before anything here

// notes §1. Main thread
void hardware_link_set_port(const char * name);             // "" for the default
const char * hardware_link_chosen_port(void);               // "" none chosen
const char * hardware_link_port(void);                      // the chosen one, or the default
int hardware_link_port_count(void);
bool hardware_link_port_name(int index, char * out, size_t len);
int hardware_link_port_index(void);                         // the output in use now, -1 when it is not there
int hardware_link_input_index(void);                        // and the input it answers on

// notes §2: one instance on the machine has the instrument; *lock is -1 when it holds nothing
bool hardware_link_claim(int * lock);
void hardware_link_release(int * lock);
// notes §11: while paused every claim but claim_paused's fails and lets go of what it held, so a transfer of stored sounds
// has the instrument to itself. Main thread
void hardware_link_pause(bool paused);
bool hardware_link_claim_paused(int * lock);

// Any thread
tHardwareResult hardware_link_send(const uint8_t * data, uint32_t length);
tHardwareResult hardware_link_send_in(const uint8_t * data, uint32_t length, double seconds);    // notes §12: that long from now
double hardware_link_seconds(void);

// notes §3: one an instance, all zero but for the lock
typedef struct {
    int     lock;
    bool    sent;                         // the instrument has `last`
    int     due;                          // messages of it still to go, or settling
    double  sentAt;
    uint8_t last[HARDWARE_SOUND_MAX];
} tHardwareSender;

#define HARDWARE_SENDER_INIT    {.lock = -1}

typedef enum {
    eHardwareOff,
    eHardwareTaken,                       // another instance has it
    eHardwareHeld,
} tHardwareClaim;

tHardwareClaim hardware_sender_claim(tHardwareSender * s, bool on);
bool hardware_sender_ready(tHardwareSender * s, uint8_t device);                                             // false while a sound is still going
bool hardware_sender_differs(const tHardwareSender * s, const uint8_t * sound);
void hardware_sender_has(tHardwareSender * s, const uint8_t * sound);                                        // it reached the instrument another way
bool hardware_sender_send(tHardwareSender * s, const uint8_t * sound, uint8_t device, tHardwareResult * r);  // true when one was due

// notes §4. Main thread
tHardwareResult hardware_link_read_start(uint8_t device);
tHardwareReadState hardware_link_read_state(void);          // and moves it on: call it often
int hardware_link_read_count(void);
bool hardware_link_read_save(const char * path);
void hardware_link_read_stop(void);

// notes §5. Main thread
tHardwareResult hardware_link_identify_start(void);
int hardware_link_identified(void);                         // the id once it has come (then -1 again), -1 meanwhile

// notes §6: every whole message from the instrument, on the MIDI thread; NULL stops
tHardwareResult hardware_link_listen(void ( *message )(const uint8_t * m, size_t length));
double hardware_link_heard(void);                           // when the last came, 0 none since the last start

// notes §8: every controller from the instrument, on the MIDI thread; NULL stops
tHardwareResult hardware_link_listen_controllers(void ( *controller )(uint8_t channel, uint8_t number, uint8_t value));

// notes §12: every channel message from the instrument, three bytes each, on the MIDI thread; NULL stops
tHardwareResult hardware_link_listen_channel(void ( *message )(const uint8_t m[3]));

// notes §9: notes to the instrument, at their place in the block. One an instance, all zero to begin with
typedef struct {
    double   at;                          // when this block sounds, host seconds
    double   length;
    double   last;                        // when the last message goes
    uint32_t held[4];                     // the keys down
    uint8_t  channel;                     // they were sent on
} tHardwarePlayer;

void hardware_link_play_find(void);                                                         // main thread, now and then: the port may come and go
void hardware_player_block(tHardwarePlayer * p, uint32_t frames, double rate);              // audio thread, before the block's messages
void hardware_player_send(tHardwarePlayer * p, const uint8_t m[3], double secondsIn);       // audio thread: note on, off, controller or bend
void hardware_player_quiet(tHardwarePlayer * p);                                            // any thread, with no block running: lets every key go

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_HARDWARE_LINK_H__
