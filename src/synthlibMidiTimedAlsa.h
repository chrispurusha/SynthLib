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

// Linux: MIDI stamped with the time it belongs at, for a plug-in that keeps time - what CoreMIDI's MIDISend() and its
// packets' time stamps give on the Mac. Times are <CoreAudio/HostTime.h>'s (platform/linux). The ports themselves are
// synthlibMidiPortsAlsa.c's.

#ifndef __SYNTHLIB_MIDI_TIMED_ALSA_H__
#define __SYNTHLIB_MIDI_TIMED_ALSA_H__

#if defined (__linux__)

#include <stdbool.h>
#include <stdint.h>

#include "synthlibMidiPorts.h"

#ifdef __cplusplus
extern "C" {
#endif

// Once per library; true again if it is open already. `changed` is called on this file's thread when a port comes or goes.
bool synthlib_midi_timed_open(const char * clientName, void (*changed)(void));

// Where an endpoint is now, for synthlib_midi_timed_send(); 0 if it is not plugged in. Takes locks: not for the audio thread.
uint32_t synthlib_midi_timed_address(MIDIEndpointRef endpoint);

// One message of up to three bytes, SysEx excepted, at hostTime; 0, or a time gone by, is now. notes §2: any thread.
bool synthlib_midi_timed_send(uint32_t address, const uint8_t * data, uint32_t length, uint64_t hostTime);

// Hears one source and nothing else, or none (address 0). `receive` runs on this file's thread, with each System
// Real-Time byte and the time it arrived. notes §3
typedef void (*tSynthLibMidiTimedReceive)(uint8_t status, uint64_t hostTime);
bool synthlib_midi_timed_listen(uint32_t address, tSynthLibMidiTimedReceive receive);

// Runs `work` on this file's thread, soon. Safe from the audio thread; calls not yet run become one. notes §4
void synthlib_midi_timed_defer(void (*work)(void));

#ifdef __cplusplus
}
#endif

#endif // __linux__

#endif // __SYNTHLIB_MIDI_TIMED_ALSA_H__
