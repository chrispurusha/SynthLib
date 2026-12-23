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

#include "fxDelay.h"
#include <stdlib.h>
#include <string.h>

// Voicing, by ear and measurement (notes §D1-§D5).
#ifndef ECHO_LOOP_GAIN
#define ECHO_LOOP_GAIN          (0.4246)
#endif
#ifndef ECHO_LOOP_HP_HZ
#define ECHO_LOOP_HP_HZ         (56.0)
#endif
#ifndef MONO_LOOP_GAIN
#define MONO_LOOP_GAIN          (0.598)
#endif
#ifndef MONO_WET_LP_HZ
#define MONO_WET_LP_HZ          (3145.0)
#endif
#ifndef MONO_WET_LP_Q
#define MONO_WET_LP_Q           (0.705)
#endif
#ifndef MONO_WET_SCALE
#define MONO_WET_SCALE          (1.0)
#endif
#define ECHO_LOOP_AP_HZ         (79.0)
#define PAN_HALF                (255.0f / 512.0f) // notes §D3
#define ECHO_LOOP_LAG_MS        (2.0 / 96.0)
#ifndef ECHO_WET_LP_HZ
#define ECHO_WET_LP_HZ          (3378.0)
#endif
#ifndef ECHO_WET_LP_Q
#define ECHO_WET_LP_Q           (0.773)
#endif
#ifndef ECHO_TIME_MIN_MS
#define ECHO_TIME_MIN_MS        (10.0)
#endif
#ifndef ECHO_TIME_MAX_MS
#define ECHO_TIME_MAX_MS        (800.0)
#endif
#ifndef CHORUS_MIN_MS
#define CHORUS_MIN_MS           (10.02)
#endif
#ifndef CHORUS_SWING_MS
#define CHORUS_SWING_MS         (7.5)
#endif // either side of the centre, Level 255
#define CHORUS_HZ_AT_0          (0.06373)
#ifndef CHORUS_OCTAVES
#define CHORUS_OCTAVES          (11.0)
#endif
#define FLANGER_HZ_AT_0         (0.0040)
#ifndef FLANGER_OCTAVES
#define FLANGER_OCTAVES         (12.0)
#endif
#ifndef FLANGER_MIN_MS
#define FLANGER_MIN_MS          (0.505)
#endif
#ifndef FLANGER_SPAN_MS
#define FLANGER_SPAN_MS         (8.29)
#endif
#ifndef FLANGER_CURVE
#define FLANGER_CURVE           (1.63)
#endif
#ifndef FLANGER_FEEDBACK
#define FLANGER_FEEDBACK        (0.78)
#endif
#ifndef FLANGER_DRY
#define FLANGER_DRY             (0.95)
#endif
#ifndef FLANGER_DAMP_HZ
#define FLANGER_DAMP_HZ         (12000.0)
#endif
#ifndef ECHO_CHORUS_HZ
#define ECHO_CHORUS_HZ          (0.2853)
#endif
#ifndef ECHO_CHORUS_SWING_MS
#define ECHO_CHORUS_SWING_MS    (3.765)
#endif
#ifndef MIX_RAMP_LEVEL
#define MIX_RAMP_LEVEL          (8.0)
#endif // notes §D4: the modulated types fade in over the first steps of Level
#define TIME_GLIDE_MS           (60.0)
#define MIX_GLIDE_MS            (10.0)

static const double      kSyncWholes[FX_DELAY_SYNC_VALUES] = {
    1.0 / 32.0, 1.0 / 24.0, 3.0 / 64.0, 1.0 / 16.0, 1.0 / 12.0, 3.0 / 32.0, 1.0 / 8.0, 1.0 / 6.0,
    3.0 / 16.0,  1.0 / 4.0,  1.0 / 3.0,  3.0 / 8.0,  1.0 / 2.0,  2.0 / 3.0, 3.0 / 4.0,       1.0,
};
static const char *const kSyncNames[FX_DELAY_SYNC_VALUES]  = {
    "1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4", "1/2T", "1/4D", "1/2", "1/1T", "1/2D", "1/1",
};

static int sync_index(int time) {   // notes §D2: 0 is 1/32, then 17 steps each
    return (time <= 0) ? 0 : ((time >= 255) ? 15 : (1 + ((time - 1) / 17)));
}

double fx_delay_time_ms(int time) {   // notes §D1: a decade over the knob, whole milliseconds
    double u = fx_clamp(time, 0, 255) / 255.0;

    return floor(ECHO_TIME_MIN_MS + ((ECHO_TIME_MAX_MS - ECHO_TIME_MIN_MS) * (pow(10.0, u) - 1.0) / 9.0) + 1e-9);
}

double fx_delay_sync_beats(int time) {
    return 4.0 * kSyncWholes[sync_index(time)];
}

const char * fx_delay_sync_name(int time) {
    return kSyncNames[sync_index(time)];
}

double fx_delay_chorus_hz(int time) {
    return CHORUS_HZ_AT_0 * pow(2.0, CHORUS_OCTAVES * fx_clamp(time, 0, 255) / 255.0);
}

double fx_delay_flanger_hz(int time) {
    return FLANGER_HZ_AT_0 * pow(2.0, FLANGER_OCTAVES * fx_clamp(time, 0, 255) / 255.0);
}

static bool allocate(tFxDelay * d, double rate) {
    uint32_t echoSize = fx_pow2_at_least((d->maxSeconds * rate) + 8.0);
    uint32_t modSize  = fx_pow2_at_least((0.040 * rate) + 8.0);
    float *  echo     = (float *)calloc(echoSize, sizeof(float));
    float *  mod      = (float *)calloc(modSize, sizeof(float));

    if ((echo == NULL) || (mod == NULL)) {
        free(echo);
        free(mod);
        return false;
    }
    free(d->echo);
    free(d->mod);
    d->echo     = echo;
    d->echoMask = echoSize - 1;
    d->mod      = mod;
    d->modMask  = modSize - 1;
    return true;
}

static void update(tFxDelay * d) {
    double ms;

    if (d->sync && ((d->type == eFxDelayEcho) || (d->type == eFxDelayPingPong) || (d->type == eFxDelayEchoChorus))) {
        ms = fx_delay_sync_beats(d->time) * 60000.0 / fx_clamp(d->tempo, 20.0, 999.0);
    } else {
        ms = fx_delay_time_ms(d->time);
    }
    ms                = fx_clamp(ms, 1.0, d->maxSeconds * 1000.0);
    d->echoTarget     = (float)(ms * 0.001 * d->rate);

    if (d->type == eFxDelayFlanger) {
        d->phaseStep = fx_delay_flanger_hz(d->time) / d->rate;
    } else {
        d->phaseStep = fx_delay_chorus_hz(d->time) / d->rate;
    }
    d->echoChorusStep = ECHO_CHORUS_HZ / d->rate;
    d->depthTarget    = (float)(d->level / 255.0);
    d->mixTarget      = (float)fx_clamp(d->level / MIX_RAMP_LEVEL, 0.0, 1.0);
}

static void set_filters(tFxDelay * d) {
    fx_one_pole_set(&d->loopHp, ECHO_LOOP_HP_HZ, d->rate);
    d->loopGain  = (float)((d->voice == eFxDelayVoiceMono) ? MONO_LOOP_GAIN : -ECHO_LOOP_GAIN);
    d->loopLag   = (float)((d->voice == eFxDelayVoiceMono) ? 0.0 : ECHO_LOOP_LAG_MS * 0.001 * d->rate);
    d->loopApP   = (float)((d->voice == eFxDelayVoiceMono) ? 0.0 : exp(-2.0 * FX_PI * ECHO_LOOP_AP_HZ / d->rate));
    d->wetScale  = (float)((d->voice == eFxDelayVoiceMono) ? MONO_WET_SCALE : 1.0);

    for (int c = 0; c < 2; c++) {
        if (d->voice == eFxDelayVoiceMono) {
            fx_biquad_lowpass(&d->wetLp[c], MONO_WET_LP_HZ, MONO_WET_LP_Q, d->rate);
        } else {
            fx_biquad_two_pole(&d->wetLp[c], ECHO_WET_LP_HZ, ECHO_WET_LP_Q, d->rate);
        }
    }

    d->echoGlide = fx_glide_coef(TIME_GLIDE_MS, d->rate);
    d->mixGlide  = fx_glide_coef(MIX_GLIDE_MS, d->rate);
}

bool fx_delay_init(tFxDelay * d, double rate, double maxSeconds) {
    memset(d, 0, sizeof(*d));
    d->maxSeconds = (maxSeconds > 0.1) ? maxSeconds : 4.0;
    d->rate       = rate;
    d->tempo      = 120.0;
    d->smooth     = true;

    if (!allocate(d, rate)) {
        return false;
    }
    set_filters(d);
    fx_delay_reset(d);
    return true;
}

void fx_delay_free(tFxDelay * d) {
    free(d->echo);
    free(d->mod);
    d->echo = NULL;
    d->mod  = NULL;
}

bool fx_delay_set_rate(tFxDelay * d, double rate) {
    if (((d->maxSeconds * rate) + 8.0 > (double)(d->echoMask + 1)) || ((0.040 * rate) + 8.0 > (double)(d->modMask + 1))) {
        if (!allocate(d, rate)) {
            return false;
        }
    }
    d->rate = rate;
    set_filters(d);
    fx_delay_reset(d);
    return true;
}

void fx_delay_settle(tFxDelay * d) {
    d->echoDelay = d->echoTarget;
    d->mix       = d->mixTarget;
    d->depth     = d->depthTarget;
}

void fx_delay_reset(tFxDelay * d) {
    memset(d->echo, 0, (d->echoMask + 1) * sizeof(float));
    memset(d->mod, 0, (d->modMask + 1) * sizeof(float));
    d->echoAt          = 0;
    d->modAt           = 0;
    d->phase           = 0.0;
    d->echoChorusPhase = 0.0;
    d->loopHp.s        = 0.0f;
    d->loopApX1        = 0.0f;
    d->loopApY1        = 0.0f;
    d->flangeFb        = 0.0f;

    for (int c = 0; c < 2; c++) {
        fx_biquad_clear(&d->wetLp[c]);
    }

    update(d);
    fx_delay_settle(d);
}

void fx_delay_set(tFxDelay * d, eFxDelayType type, int time, int level, bool sync) {
    d->type  = ((type >= 0) && (type < eFxDelayTypes)) ? type : eFxDelayEcho;
    d->time  = (int)fx_clamp(time, 0, 255);
    d->level = (int)fx_clamp(level, 0, 255);
    d->sync  = sync;
    update(d);
}

void fx_delay_set_tempo(tFxDelay * d, double bpm) {
    if (bpm > 0.0) {
        d->tempo = bpm;
        update(d);
    }
}

void fx_delay_set_smooth(tFxDelay * d, bool smooth) {
    d->smooth = smooth;
}

void fx_delay_set_voice(tFxDelay * d, eFxDelayVoice voice) {
    d->voice = voice;
    set_filters(d);
    update(d);
}

static inline float wet_lp(tFxDelay * d, int c, float x) {
    return fx_biquad(&d->wetLp[c], x);
}

static inline float mod_read(const tFxDelay * d, double at) {
    return fx_read_cubic(d->mod, d->modMask, d->modAt, at);
}

static inline float loop_filter(tFxDelay * d, float tap) {   // notes §D1
    float h = fx_one_pole_hp(&d->loopHp, tap);

    if (d->loopApP > 0.0f) {
        float y = (d->loopApY1 * d->loopApP) + d->loopApX1 - (d->loopApP * h);

        d->loopApX1 = h;
        d->loopApY1 = y;
        h           = y;
    }
    return d->loopGain * h;
}

static inline float loop_tap(const tFxDelay * d) {
    return (d->loopLag > 0.0f) ? fx_read_cubic(d->echo, d->echoMask, d->echoAt, d->echoDelay + d->loopLag)
           : fx_read_cubic(d->echo, d->echoMask, d->echoAt, d->echoDelay);
}

static inline float chorus_tap(tFxDelay * d, double phase, float swingMs) {
    double ms = CHORUS_MIN_MS + swingMs * (1.0 + fx_triangle(phase));

    return mod_read(d, ms * 0.001 * d->rate);
}

void fx_delay_process(tFxDelay * d, const float * in, float * outL, float * outR, int frames) {
    const float level = (float)(d->level / 255.0) * d->wetScale;

    if (d->level == 0) {   // notes §D4: Level 0 is a bypass, and the lines keep running so a fade-in is clean
        for (int i = 0; i < frames; i++) {
            float x = in[i];

            d->echoAt          = (d->echoAt + 1) & d->echoMask;
            d->echo[d->echoAt] = x;
            d->modAt           = (d->modAt + 1) & d->modMask;
            d->mod[d->modAt]   = x;
            outL[i]            = x;
            outR[i]            = x;
        }

        d->flangeFb = 0.0f;
        return;
    }

    for (int i = 0; i < frames; i++) {
        float x     = in[i];
        float l = x, r = x;
        float mix   = fx_glide(&d->mix, d->mixTarget, d->mixGlide);
        float depth = fx_glide(&d->depth, d->depthTarget, d->mixGlide);

        if (d->smooth) {
            fx_glide(&d->echoDelay, d->echoTarget, d->echoGlide);
        } else {
            d->echoDelay = d->echoTarget;
        }

        switch (d->type) {
            case eFxDelayEcho:
            case eFxDelayEchoChorus:
            {
                float tap = fx_read_cubic(d->echo, d->echoMask, d->echoAt, d->echoDelay);
                float fb  = loop_filter(d, loop_tap(d));

                d->echoAt          = (d->echoAt + 1) & d->echoMask;
                d->echo[d->echoAt] = x + fb;
                l                  = x + (level * wet_lp(d, 0, tap));
                r                  = l;

                if (d->type == eFxDelayEchoChorus) {   // notes §D5: the chorus takes the echoes too
                    d->modAt            = (d->modAt + 1) & d->modMask;
                    d->mod[d->modAt]    = l;
                    d->echoChorusPhase += d->echoChorusStep;
                    d->echoChorusPhase -= floor(d->echoChorusPhase);
                    float swing = (float)ECHO_CHORUS_SWING_MS;
                    float cl    = chorus_tap(d, d->echoChorusPhase, swing);
                    float cr    = chorus_tap(d, d->echoChorusPhase + 0.5, swing);
                    float dry   = l;

                    l                   = dry + (mix * cl);
                    r                   = dry + (mix * cr);
                }
                break;
            }

            case eFxDelayPingPong:     // notes §D3: the right side hears the line at half the time
            {
                float tap  = fx_read_cubic(d->echo, d->echoMask, d->echoAt, d->echoDelay);
                float half = fx_read_cubic(d->echo, d->echoMask, d->echoAt, fmaxf(1.0f, (PAN_HALF * d->echoDelay) + (0.5f * d->loopLag)));
                float fb   = loop_filter(d, loop_tap(d));

                d->echoAt          = (d->echoAt + 1) & d->echoMask;
                d->echo[d->echoAt] = x + fb;
                l                  = x + (2.0f * level * wet_lp(d, 0, tap));
                r                  = x + (2.0f * level * wet_lp(d, 1, half));
                break;
            }

            case eFxDelayChorus:
            case eFxDelayStereoChorus:     // notes §D4
            {
                d->modAt         = (d->modAt + 1) & d->modMask;
                d->mod[d->modAt] = x;
                d->phase        += d->phaseStep;
                d->phase        -= floor(d->phase);
                float swing = (float)CHORUS_SWING_MS * depth;
                float wr    = chorus_tap(d, d->phase, swing);

                if (d->type == eFxDelayChorus) {
                    float wl = chorus_tap(d, d->phase + 0.5, swing);

                    l = x + (mix * wl);
                    r = x + (mix * wr);
                } else {
                    l = x * (1.0f + (mix * ((float)M_SQRT2 - 1.0f)));
                    r = ((1.0f - mix) * x) + (mix * (float)M_SQRT2 * wr);
                }
                break;
            }

            case eFxDelayFlanger:     // notes §D4
            {
                d->phase        += d->phaseStep;
                d->phase        -= floor(d->phase);
                double u   = 0.5 * (1.0 + fx_triangle(d->phase));
                double ms  = depth * (FLANGER_MIN_MS + (FLANGER_SPAN_MS * pow(u, FLANGER_CURVE)));
                double at  = fx_clamp((ms * 0.001 * d->rate) - 1.0, 1.0, (double)d->modMask - 4.0);
                float  tap = mod_read(d, at);   // read before the write: the loop is exactly the tap's delay

                d->flangeFb      = tap;
                d->modAt         = (d->modAt + 1) & d->modMask;
                d->mod[d->modAt] = x + (FLANGER_FEEDBACK * d->flangeFb);
                l                = (x * (1.0f - (mix * (1.0f - (float)FLANGER_DRY)))) + (mix * tap);
                r                = l;
                break;
            }

            default:
                break;
        }
        outL[i] = l;
        outR[i] = r;
    }
}
