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

// Notes: Docs/code-notes/synthlibMidiAlsa.h.md - "// notes §k" refers there.

// Linux: the MIDI ports on the ALSA sequencer (synthlibMidiAlsa.c, synthlibMidiPortsAlsa.c), which stand in
// for synthlibMidi.c and synthlibMidiPorts.c there. What an application needs beyond synthlibMidi.h to put
// them in CoreMIDI's place: its platform/linux/coreMidiLinux.h builds CoreMIDI's few names on these.

#ifndef __SYNTHLIB_MIDI_ALSA_H__
#define __SYNTHLIB_MIDI_ALSA_H__

#include <stdbool.h>
#include <stdint.h>

#include "synthlibMidiPorts.h"   // MIDIEndpointRef off Apple

#ifdef __cplusplus
extern "C" {
#endif

// notes §1
uint32_t synthlib_midi_alsa_count(bool inputs);
MIDIEndpointRef synthlib_midi_alsa_endpoint(bool inputs, uint32_t index);

// Resolves an endpoint to the sequencer address carrying it now; false if it is not plugged in. `paced`
// is set for a port of a sound card's MIDI interface, which takes bytes no faster than the wire.
bool synthlib_midi_alsa_address(MIDIEndpointRef endpoint, bool * input, int * client, int * port, bool * paced);

// notes §2
MIDIEndpointRef synthlib_midi_alsa_dest_for_source(MIDIEndpointRef src);

// notes §3
typedef void (*tSynthLibMidiAlsaReceive)(MIDIEndpointRef src, const uint8_t * data, uint32_t length);
void synthlib_midi_alsa_open_inputs(tSynthLibMidiAlsaReceive receive);

// notes §4
bool synthlib_midi_alsa_ports_changed(void);

// Between the two files: whether the sequencer has announced a port or client coming or going since the
// last call. synthlibMidiAlsa.c hears the announcements; synthlib_midi_alsa_ports_changed() asks.
bool synthlib_midi_alsa_announced(void);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_MIDI_ALSA_H__
