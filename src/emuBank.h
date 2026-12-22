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
// Notes: Docs/code-notes/emuBank.c.md - "// notes §k" refers there.

#ifndef __EMU_BANK_H__
#define __EMU_BANK_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EMU_BANK_MAX_PRESETS         (1000) // notes §2: the ones holding zones (an E4B holds up to 1000)
#define EMU_BANK_MAX_ZONES           (4096) // an E4B preset can hold thousands (2368 seen)
#define EMU_BANK_PRESET_NAME_SIZE    (32)

// notes §3: one sample, a float array per channel; data[1] == data[0] when mono
typedef struct {
    float *  data[2];
    uint32_t channels;
    uint32_t frames;
    double   rate;          // the one to play at, its fine tuning included
    bool     looped;
    uint32_t loopStart;
    uint32_t loopEnd;       // exclusive
    uint32_t number;        // its SLnnn
} tEmuSample;

#define EMU_ENV_STAGES    (6)   // notes §5: Attack 1 and 2, Decay 1 and 2, Release 1 and 2

// notes §5: one of a voice's envelopes, as the bank holds it
typedef struct {
    bool  present;
    float time[EMU_ENV_STAGES];    // notes §5: the stage's rate as Emulator X stores it, 0..1 - NOT seconds
    float level[EMU_ENV_STAGES];   // percent
    bool  seconds;                 // notes §9: an SFZ's - time[0] attack, [1] hold, [2] decay, [4] release in seconds, level[2] the sustain
} tEmuEnvelope;

#define EMU_CORDS     (18)       // notes §10
#define EMU_MORPHS    (6)        // notes §14

// notes §10: a voice's filter as the bank stores it - E-mu's own numbers, interpreted by the player
typedef struct {
    bool    present;           // false for a bank format that holds none (Emulator X, SFZ for now)
    uint8_t type;              // E-mu's filter id (0x00 4-pole, 0x01 2-pole, 0x02 6-pole lowpass ...)
    uint8_t freq;              // 0..255
    uint8_t q;                 // 0..127
    uint8_t morph[EMU_MORPHS]; // notes §14: the morphing types' own settings, 0..127
} tEmuFilter;

// notes §10: one of a voice's two LFOs as the bank stores it, E-mu's own numbers
typedef struct {
    bool    present;
    uint8_t rate;        // 0..127
    int8_t  shape;       // E-mu's shape number, -1 random
    uint8_t delay;       // 0..127
    uint8_t variation;   // 0..100 %
    bool    freeRun;     // false: each note starts it again
} tEmuLfo;

// notes §10: a patch cord - a modulation source to a destination by an amount, E-mu's numbering
typedef struct {
    uint8_t source;
    uint8_t destination;
    int8_t  amount;    // -127..127, shown as -100..100 %
} tEmuCord;

// notes §14: a window with its fades - the lowest value, how far the fade in reaches, how far the fade out, the highest
typedef struct {
    uint8_t low, lowFade, highFade, high;
} tEmuWindow;

// notes §14: how an EOS voice starts and is doubled, E-mu's own numbers; all 0 (and the windows unused) for other formats
typedef struct {
    bool       fixedPitch;    // Non-Transpose: every key at the root's pitch
    uint8_t    solo;          // 0..8
    uint16_t   delayMs;
    uint8_t    startOffset;   // 0..127, of the whole sample
    uint8_t    glideRate;     // 0..127
    uint8_t    chorusAmount;  // 0..127
    int8_t     chorusWidth;   // -128..0, 0 the widest
    int8_t     chorusDelay;   // -32..32
    tEmuWindow key[2];        // the voice's, then the zone's
    tEmuWindow velocity[2];
    tEmuWindow fade;          // moved by a cord (AmpXfd)
} tEmuVoiceStart;

// notes §14: a preset's two effects, algorithm 0 the instrument's own master setting, which no bank holds
typedef struct {
    uint8_t algorithmA, decay, damp, bIntoA, sendA[4];     // the sends are the main output's, then the three subs'
    uint8_t algorithmB, feedback, rate, delay, sendB[4];
} tEmuEffects;

// notes §2: a sample mapped to keys and velocities
typedef struct {
    const tEmuSample * sample;   // owned by the bank
    int32_t            rootNote;
    int32_t            keyLow, keyHigh;
    int32_t            velLow, velHigh;
    uint32_t           voice;           // the preset's voice it belongs to, from 0
    double             tune;            // notes §8: semitones added on top of the root key (an E4B zone's and voice's tuning)
    double             volume;          // notes §9: dB, the zone's level (0 = as recorded)
    double             pan;             // -1..1
    bool               oneShot;         // notes §9: plays to its end whatever the key does
    bool               release;         // notes §9: an SFZ's trigger=release - sounds when the key is let go, not when struck
    tEmuEnvelope       amp;             // notes §5: its voice's amplifier envelope
    tEmuFilter         filter;          // notes §10: its voice's filter
    tEmuEnvelope       filterEnv;       // notes §10: levels -100..100 percent
    tEmuEnvelope       auxEnv;          // notes §10: the auxiliary envelope, as the filter's
    uint8_t            lag[2];          // notes §10: the two lag processors' amounts, 0 none
    tEmuCord           cord[EMU_CORDS]; // notes §10
    tEmuLfo            lfo[2];          // notes §10
    tEmuVoiceStart     start;           // notes §14
} tEmuZone;

#define EMU_CONTROLLERS    (16)   // notes §13: MIDI A..P

typedef struct {
    int16_t     controller[EMU_CONTROLLERS]; // notes §13: the preset's initial MIDI A..P, 0..127, -1 none
    uint32_t    zoneCount;
    tEmuZone    zone[EMU_BANK_MAX_ZONES];
    tEmuEffects effects;                    // notes §14
} tEmuPreset;

typedef struct tEmuBank tEmuBank;

tEmuBank * emu_bank_open(const char * path, char * error, size_t errorLength);   // reads the bank, not its samples
void emu_bank_free(tEmuBank * bank);
bool emu_bank_is_bank_file(const char * name);                                   // by extension: .exb, .e4b, .sfz
uint32_t emu_bank_preset_count(const tEmuBank * bank);
const char * emu_bank_preset_name(const tEmuBank * bank, uint32_t preset);
const char * emu_bank_path(const tEmuBank * bank);
// notes §4: a preset's zones, reading the samples it names the first time any preset does; false past the last
// or when none of its samples can be read. Not for the audio thread.
bool emu_bank_preset(tEmuBank * bank, uint32_t preset, tEmuPreset * out);

#endif // __EMU_BANK_H__
