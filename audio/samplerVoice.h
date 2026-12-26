/*
 * SynthLib - a sampler's voices, one sample each.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If
 * not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/samplerVoice.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_SAMPLER_VOICE_H__
#define __SYNTHLIB_SAMPLER_VOICE_H__

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include "samplerEnvelope.h"
#include "samplerCache.h"
#include "samplerSample.h"

#define SAMPLER_VOICES    (8)

// What a note plays with, read from the parameters once a block
typedef struct {
    double           tune;     // semitones, fine included
    double           velocity; // 0..1: how much velocity moves the level
    bool             keyTrack;
    int              rootKey;
    bool             gate;        // a note off starts the release; otherwise the note off is ignored
    bool             mono;        // a new note fades out the ones still sounding
    double           pan;         // -1..1
    double           gain;        // linear
    tSamplerEnvShape env;
    double           start;       // seconds into the sample
    bool             snap;        // to the nearest zero crossing
    bool             reverse;     // notes §6: the sample backwards; Start counts from its end
    double           stretch;     // notes §8: the length's multiple, tempo included; 1 is off
    double           protect;     // seconds of the original kept as they are when stretched
    int              material;    // tSynthLibMaterial: what kind of sound is stretched
    bool             protectSnap; // notes §11: its end to the nearest zero crossing (its own switch, not Snap)
    double           end;         // notes §9: where a note stops, 0..1 of the length as played; 1 the whole
    double           delay;       // notes §10: seconds a note waits before it sounds
} tSamplerPlay;

typedef struct {
    const tSamplerSample *     sample;
    double                     position; // in the sample's frames as played (reversed when reverse), or the copy's
    double                     step;     // frames per output frame; 1 through a copy
    double                     cutoff;   // the interpolator's bandwidth for that step
    double                     end;      // the position at which it has finished ringing
    double                     level;    // velocity's part
    double                     fade;     // 1 while sounding; falls to 0 when ended
    double                     fadeStep; // per output frame, 0 while not fading
    double                     rise;     // notes §5: a 1 ms fade-in for an unsnapped start, 1 once done
    double                     riseStep;
    double                     stop;     // notes §9: End, in position's units; a note ends here
    double                     stopFrom; // where its 1 ms fade-out starts (Snap Off), or stop
    uint32_t                   wait;     // notes §10: output frames still to wait before it sounds
    tSamplerEnv                env;
    const tSamplerCacheEntry * copy;     // notes §7: the resampled copy read instead, held while the voice plays
    bool                       reverse;
    uint8_t                    note;
    bool                       active;
    uint32_t                   age; // for stealing the oldest
} tSamplerVoice;

typedef struct {
    tSamplerVoice   voice[SAMPLER_VOICES];
    double          hostRate;
    uint32_t        started;
    double          outL, outR; // notes §4: the output gains (pan x volume), smoothed toward the parameters
    bool            outSet;
    tSamplerCache * cache;      // notes §7: NULL reads every note live
    bool            offline;    // notes §12: a bounce - a missing copy is built before the note plays
    _Atomic double  playhead;   // notes §15: the newest sounding note, in the sample's frames as played; -1 none
} tSamplerVoices;

void sampler_voices_init(tSamplerVoices * v, double hostRate);
void sampler_voices_set_cache(tSamplerVoices * v, tSamplerCache * cache);
void sampler_voices_set_offline(tSamplerVoices * v, bool offline);

// notes §7: the step a note plays at - what a copy is resampled for
double sampler_voices_step(const tSamplerVoices * v, const tSamplerSample * sample, const tSamplerPlay * play, uint8_t note);
bool sampler_voices_stretched(const tSamplerPlay * play);
tSamplerCacheKey sampler_voices_key(const tSamplerVoices * v, const tSamplerSample * sample, const tSamplerPlay * play, uint8_t note);   // the copy a note wants
void sampler_voices_stop(tSamplerVoices * v);
void sampler_voices_note_on(tSamplerVoices * v, const tSamplerSample * sample, const tSamplerPlay * play, uint8_t note, float velocity);
void sampler_voices_note_off(tSamplerVoices * v, const tSamplerPlay * play, uint8_t note);
void sampler_voices_fade_all(tSamplerVoices * v);    // a change of sample: every voice ends, without a click
void sampler_voices_release_all(tSamplerVoices * v); // notes §14: Tails - every note into its release, Gate or not

// notes §5: where a note starts in the sample, in its frames - Start, snapped as the settings ask
uint32_t sampler_voices_start_frame(const tSamplerSample * sample, const tSamplerPlay * play);
uint32_t sampler_voices_end_frame(const tSamplerSample * sample, const tSamplerPlay * play);     // notes §9: frames as played; frames = the whole
uint32_t sampler_voices_protect_frame(const tSamplerSample * sample, const tSamplerPlay * play); // notes §11: snapped, as played

// Adds into left and right
void sampler_voices_render(tSamplerVoices * v, const tSamplerPlay * play, float * left, float * right, uint32_t frames);
double sampler_voices_playhead(const tSamplerVoices * v);   // notes §15: for the panel, any thread

// true if any sounding voice still plays something other than sample - what must stay in memory
bool sampler_voices_use_other_than(const tSamplerVoices * v, const tSamplerSample * sample);

#endif // __SYNTHLIB_SAMPLER_VOICE_H__
