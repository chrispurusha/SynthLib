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

#ifndef __SYNTHLIB_HARDWARE_NOTES_H__
#define __SYNTHLIB_HARDWARE_NOTES_H__

// Notes: Docs/code-notes/synthlibHardwareNotes.md

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include "hardwareLink.h"
#include "synthlibPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_HARDWARE_NOTES_MAX    (384)

// An instance's notes, bend, wheel, pedals and pressure on their way to its linked instrument. All zero to begin with.
typedef struct {
    atomic_int      to;            // the channel to play on, from 1; 0 plays nothing
    int             playing;       // the audio thread's: the channel it was playing on
    bool            offline;
    double          rate;
    tHardwarePlayer player;
    int             count;
    struct {
        uint32_t offset;
        uint8_t  message[3];
    }          waiting[SYNTHLIB_HARDWARE_NOTES_MAX];
    atomic_int set[SYNTHLIB_MIDI_CONTROLS];           // a control's new value, plus one, from any thread
    int        last[SYNTHLIB_MIDI_CONTROLS];          // what each control was last sent as, plus one
    int        looked;
} tSynthLibHardwareNotes;

// Main thread, every idle tick: on only while this instance has the instrument and its port is there. channel from 0
void synthlib_hardware_notes_tick(tSynthLibHardwareNotes * n, bool on, int channel);

// Any thread: some instance here is playing its instrument, so notes from that instrument must not come back in
bool synthlib_hardware_notes_playing(void);

void synthlib_hardware_notes_prepare(tSynthLibHardwareNotes * n, const tSynthLibSetup * setup);

// Audio thread, from the plug-in's own callbacks, in any order before the block's audio
void synthlib_hardware_notes_key(tSynthLibHardwareNotes * n, uint8_t note, float velocity, uint32_t offset);        // velocity 0 lets it go
void synthlib_hardware_notes_pressure(tSynthLibHardwareNotes * n, uint8_t note, float pressure, uint32_t offset);
void synthlib_hardware_notes_points(tSynthLibHardwareNotes * n, const tSynthLibParam * param, const tSynthLibParamPoint * points, uint32_t count);
void synthlib_hardware_notes_block(tSynthLibHardwareNotes * n, uint32_t frames);                                    // sends them

// Any thread: a parameter set, sent with the next block if a MIDI control drives it
void synthlib_hardware_notes_control(tSynthLibHardwareNotes * n, const tSynthLibParam * param, double normalized);

// No block running: lets every key and pedal go
void synthlib_hardware_notes_stop(tSynthLibHardwareNotes * n);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_HARDWARE_NOTES_H__
