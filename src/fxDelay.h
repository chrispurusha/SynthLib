/*
 * SynthLib - the delay section: echo, ping-pong echo, chorus, stereo chorus, flanger, echo with chorus.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If not, see
 * <https://www.gnu.org/licenses/>.
 */

// Notes: Docs/code-notes/fxModules.md, section "fxDelay".

#ifndef FX_DELAY_H
#define FX_DELAY_H

#include <stdbool.h>
#include <stdint.h>
#include "fxFilters.h"

typedef enum {
    eFxDelayEcho,          // "Delay"
    eFxDelayPingPong,      // "Pan Delay"
    eFxDelayChorus,        // "Chorus"
    eFxDelayStereoChorus,  // "Stereo Chorus"
    eFxDelayFlanger,       // "Flanger"
    eFxDelayEchoChorus,    // "Delay+Chorus"
    eFxDelayTypes
} eFxDelayType;

#define FX_DELAY_SYNC_VALUES    (16)

typedef enum {
    eFxDelayVoiceBass,     // the bass synthesizer's delay section (the default)
    eFxDelayVoiceMono      // the mono synthesizer's echo: more repeats, darker (notes §D8)
} eFxDelayVoice;

typedef struct {
    // settings
    double        rate, maxSeconds;
    eFxDelayType  type;
    int           time, level;  // the panel's 0..255
    bool          sync;
    double        tempo;
    bool          smooth;       // notes §D6: glide the echo time instead of jumping
    eFxDelayVoice voice;
    float         loopGain, wetScale;
    double        loopLag;
    float         loopApP, loopApX1, loopApY1;
    // echo
    float *       echo;         // one line, power-of-two size
    uint32_t      echoMask, echoAt;
    double        echoDelay;    // samples, as it glides (notes §D6)
    double        echoTarget, echoGlide;
    tFxOnePole    loopHp;
    tFxBiquad     wetLp[2];
    // chorus and flanger
    float *       mod;
    uint32_t      modMask, modAt;
    double        phase, phaseStep, echoChorusStep, echoChorusPhase;
    float         mix, mixTarget, mixGlide;
    float         depth, depthTarget;
    float         flangeFb;
} tFxDelay;

bool fx_delay_init(tFxDelay * d, double rate, double maxSeconds);   // allocates; not on the audio thread
void fx_delay_free(tFxDelay * d);
bool fx_delay_set_rate(tFxDelay * d, double rate);                  // reallocates if the lines grow
void fx_delay_reset(tFxDelay * d);
void fx_delay_set(tFxDelay * d, eFxDelayType type, int time, int level, bool sync);
void fx_delay_set_tempo(tFxDelay * d, double bpm);
void fx_delay_set_smooth(tFxDelay * d, bool smooth);
void fx_delay_set_voice(tFxDelay * d, eFxDelayVoice voice);
void fx_delay_settle(tFxDelay * d);                                                            // its settings now, with no glide: for silent lines
void fx_delay_process(tFxDelay * d, const float * in, float * outL, float * outR, int frames); // dry included

double fx_delay_time_ms(int time);                                                             // the panel's Time as ms, unsynced
double fx_delay_sync_beats(int time);                                                          // the panel's Time as quarter notes, synced
const char * fx_delay_sync_name(int time);
double fx_delay_chorus_hz(int time);
double fx_delay_flanger_hz(int time);

#endif // FX_DELAY_H
