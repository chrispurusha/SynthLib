/*
 * SynthLib - what the host plays to a plug-in, played on its linked instrument too.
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

// Notes: Docs/code-notes/synthlibHardwareNotes.md

#include <math.h>
#include <string.h>

#include "synthlibHardwareNotes.h"

#define LOOK_TICKS       (30)           // the port, once a second
#define KEYS_RESERVED    (128)          // room only a key let go may use
#define BEND_CENTRE      (8192)
#define FIRST            (-1)           // ahead of the block's own

static atomic_bool gPlaying;

// In the order of their time: hosts may bring controls and notes apart
static void add(tSynthLibHardwareNotes * n, uint8_t status, int a, int b, int32_t offset) {
    bool letGo = (status == 0x80);
    int  at    = n->count;

    if (n->count < (letGo ? SYNTHLIB_HARDWARE_NOTES_MAX : (SYNTHLIB_HARDWARE_NOTES_MAX - KEYS_RESERVED))) {
        for ( ; (at > 0) && (n->waiting[at - 1].offset > offset); at--) {
            n->waiting[at] = n->waiting[at - 1];
        }

        n->waiting[at].offset     = offset;
        n->waiting[at].message[0] = status;
        n->waiting[at].message[1] = (uint8_t)(a & 0x7F);
        n->waiting[at].message[2] = (uint8_t)(b & 0x7F);
        n->count++;
    }
}

// notes §3
static void release(tSynthLibHardwareNotes * n) {
    uint8_t channel = (uint8_t)(n->playing - 1);

    if (n->playing > 0) {
        hardware_player_quiet(&n->player);

        if (n->last[SYNTHLIB_MIDI_SUSTAIN] > 1) {
            hardware_player_send(&n->player, (const uint8_t[3]){(uint8_t)(0xB0 | channel), SYNTHLIB_MIDI_SUSTAIN, 0}, 0.0);
        }

        if ((n->last[SYNTHLIB_MIDI_PITCH_BEND] > 0) && (n->last[SYNTHLIB_MIDI_PITCH_BEND] != (BEND_CENTRE + 1))) {
            hardware_player_send(&n->player, (const uint8_t[3]){(uint8_t)(0xE0 | channel), 0, BEND_CENTRE >> 7}, 0.0);
        }
    }
    memset(n->last, 0, sizeof(n->last));
    n->playing = 0;
}

// Audio thread: whether to play, after letting go of what a switch or channel now gone was holding
static bool playing(tSynthLibHardwareNotes * n) {
    int to = n->offline ? 0 : atomic_load(&n->to);

    if (to != n->playing) {
        release(n);
        n->count   = 0;
        n->playing = to;
    }
    return to > 0;
}

void synthlib_hardware_notes_tick(tSynthLibHardwareNotes * n, bool on, int channel) {
    if (!on) {
        n->looked = 0;

        if (atomic_exchange(&n->to, 0) != 0) {
            atomic_store(&gPlaying, false);     // another that is playing says so again at its next tick
        }
        return;
    }

    if ((n->looked++ % LOOK_TICKS) == 0) {
        hardware_link_play_find();
    }
    atomic_store(&n->to, (channel & 0x0F) + 1);
    atomic_store(&gPlaying, true);
}

bool synthlib_hardware_notes_playing(void) {
    return atomic_load(&gPlaying);
}

void synthlib_hardware_notes_prepare(tSynthLibHardwareNotes * n, const tSynthLibSetup * setup) {
    n->offline = setup->offline;
    n->rate    = setup->sampleRate;
}

void synthlib_hardware_notes_key(tSynthLibHardwareNotes * n, uint8_t note, float velocity, uint32_t offset) {
    if (playing(n)) {
        int v = (int)lroundf(velocity * 127.0f);

        if (velocity > 0.0f) {
            add(n, 0x90, note, (v < 1) ? 1 : (v > 127) ? 127 : v, (int32_t)offset);
        } else {
            add(n, 0x80, note, 64, (int32_t)offset);
        }
    }
}

// notes §2
void synthlib_hardware_notes_pressure(tSynthLibHardwareNotes * n, uint8_t note, float pressure, uint32_t offset) {
    if (playing(n) && ((n->player.held[(note & 0x7F) / 32] & (1u << (note % 32))) != 0)) {
        add(n, 0xD0, (int)lroundf(fminf(fmaxf(pressure, 0.0f), 1.0f) * 127.0f), 0, (int32_t)offset);
    }
}

static int control_value(int control, double normalized) {
    return (int)lround(fmin(fmax(normalized, 0.0), 1.0) * ((control == SYNTHLIB_MIDI_PITCH_BEND) ? 16383.0 : 127.0));
}

static void add_control(tSynthLibHardwareNotes * n, int control, int value, int32_t offset) {
    if (n->last[control] == (value + 1)) {
        return;
    }
    n->last[control] = value + 1;

    if (control == SYNTHLIB_MIDI_PITCH_BEND) {
        add(n, 0xE0, value & 0x7F, value >> 7, offset);
    } else if (control == SYNTHLIB_MIDI_AFTERTOUCH) {
        add(n, 0xD0, value, 0, offset);
    } else {
        add(n, 0xB0, control, value, offset);
    }
}

void synthlib_hardware_notes_control(tSynthLibHardwareNotes * n, const tSynthLibParam * param, double normalized) {
    int control = param->midiControl;

    if ((control >= 0) && (control < SYNTHLIB_MIDI_CONTROLS) && (atomic_load(&n->to) > 0)) {
        atomic_store(&n->set[control], control_value(control, normalized) + 1);
    }
}

void synthlib_hardware_notes_points(tSynthLibHardwareNotes * n, const tSynthLibParam * param, const tSynthLibParamPoint * points, uint32_t count) {
    int control = param->midiControl;

    for (uint32_t i = 0; (i < count) && (control >= 0) && (control < SYNTHLIB_MIDI_CONTROLS) && playing(n); i++) {
        add_control(n, control, control_value(control, points[i].value), (int32_t)points[i].sampleOffset);
    }
}

void synthlib_hardware_notes_block(tSynthLibHardwareNotes * n, uint32_t frames) {
    double rate = (n->rate > 0.0) ? n->rate : 48000.0;

    if (playing(n)) {
        hardware_player_block(&n->player, frames, rate);

        for (int control = 0; control < SYNTHLIB_MIDI_CONTROLS; control++) {
            int value = atomic_exchange(&n->set[control], 0);

            if (value > 0) {
                add_control(n, control, value - 1, FIRST);      // a parameter set goes ahead of the notes it is played with
            }
        }

        for (int k = 0; k < n->count; k++) {
            uint8_t * m = n->waiting[k].message;

            m[0] = (uint8_t)(m[0] | (n->playing - 1));
            hardware_player_send(&n->player, m, fmax(n->waiting[k].offset, 0.0) / rate);
        }
    }
    n->count = 0;
}

void synthlib_hardware_notes_stop(tSynthLibHardwareNotes * n) {
    release(n);
    n->count = 0;
}
