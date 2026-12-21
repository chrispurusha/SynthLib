/*
 * SynthLib - a small plate-like reverb: pre-delay, diffusion and an eight-line feedback network.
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

// Notes: Docs/code-notes/fxModules.md, section "fxReverb".

#include "fxReverb.h"
#include <stdlib.h>
#include <string.h>

// Voicing, by ear and measurement (notes §RV1).
#ifndef REV_DECAY_S
#define REV_DECAY_S    (2.6)
#endif
#ifndef REV_PRE_MS
#define REV_PRE_MS     (52.0)
#endif
#ifndef REV_LP_HZ
#define REV_LP_HZ      (13000.0)
#endif
#ifndef REV_LP_Q
#define REV_LP_Q       (0.6)
#endif
#ifndef REV_HP_HZ
#define REV_HP_HZ      (40.0)
#endif
#ifndef REV_SCALE
#define REV_SCALE      (0.15)
#endif
#ifndef REV_WIDTH
#define REV_WIDTH      (0.05)
#endif
#define REV_LAW_LIN    (0.0761)
#define REV_LAW_POW    (0.5443)
#define REV_LAW_EXP    (3.537)
#define REV_DIFFUSE    (0.62f)
#define REV_MOD_HZ     (0.31)
#define REV_MOD_MS     (0.45)

static const double kDiffuserMs[FX_REVERB_DIFFUSERS] = {4.77, 3.59, 12.73, 9.31};
static const double kLineMs[FX_REVERB_LINES]         = {31.71, 37.11, 41.13, 43.67, 47.63, 53.33, 59.21, 67.03};

double fx_reverb_wet_gain(int amount) {
    double u = fx_clamp(amount, 0, 255) / 255.0;

    return REV_SCALE * ((REV_LAW_LIN * u) + (REV_LAW_POW * pow(u, REV_LAW_EXP)));
}

static bool line_alloc(tFxLine * l, double samples) {
    uint32_t size = fx_pow2_at_least(samples + 8.0);
    float *  b    = calloc(size, sizeof(float));

    if (b == NULL) {
        return false;
    }
    free(l->buf);
    l->buf  = b;
    l->mask = size - 1;
    l->at   = 0;
    l->len  = (uint32_t)lround(samples);
    return true;
}

static inline float line_tap(const tFxLine * l, uint32_t delay) {
    return l->buf[(l->at - delay) & l->mask];
}

static inline void line_push(tFxLine * l, float x) {
    l->at         = (l->at + 1) & l->mask;
    l->buf[l->at] = x;
}

static inline float diffuse(tFxLine * l, float x) {   // a Schroeder allpass
    float d = line_tap(l, l->len - 1);
    float v = x + (REV_DIFFUSE * d);

    line_push(l, v);
    return d - (REV_DIFFUSE * v);
}

static void update(tFxReverb * r) {
    for (int i = 0; i < FX_REVERB_LINES; i++) {
        r->loopGain[i] = (float)pow(10.0, -3.0 * (r->line[i].len / r->rate) / r->decaySeconds);
    }

    r->wetTarget = (float)fx_reverb_wet_gain(r->amount);
}

static bool build(tFxReverb * r) {
    double ms = r->rate * 0.001;
    bool   ok = line_alloc(&r->pre, fmax(1.0, r->preDelayMs * ms));

    for (int i = 0; ok && i < FX_REVERB_DIFFUSERS; i++) {
        ok = line_alloc(&r->diffuser[i], kDiffuserMs[i] * ms);
    }

    for (int i = 0; ok && i < FX_REVERB_LINES; i++) {
        ok             = line_alloc(&r->line[i], (kLineMs[i] * ms) + ((REV_MOD_MS + 0.1) * ms));
        r->line[i].len = (uint32_t)lround(kLineMs[i] * ms);
    }

    fx_biquad_lowpass(&r->inLp, REV_LP_HZ, REV_LP_Q, r->rate);
    fx_one_pole_set(&r->inHp, REV_HP_HZ, r->rate);
    r->modStep  = REV_MOD_HZ / r->rate;
    r->wetGlide = fx_glide_coef(10.0, r->rate);
    update(r);
    return ok;
}

bool fx_reverb_init(tFxReverb * r, double rate) {
    memset(r, 0, sizeof(*r));
    r->rate         = rate;
    r->decaySeconds = REV_DECAY_S;
    r->preDelayMs   = REV_PRE_MS;
    r->width        = REV_WIDTH;
    return build(r);
}

void fx_reverb_free(tFxReverb * r) {
    free(r->pre.buf);

    for (int i = 0; i < FX_REVERB_DIFFUSERS; i++) {
        free(r->diffuser[i].buf);
    }

    for (int i = 0; i < FX_REVERB_LINES; i++) {
        free(r->line[i].buf);
    }

    memset(r, 0, sizeof(*r));
}

bool fx_reverb_set_rate(tFxReverb * r, double rate) {
    r->rate = rate;
    return build(r);
}

void fx_reverb_reset(tFxReverb * r) {
    tFxLine * all[1 + FX_REVERB_DIFFUSERS + FX_REVERB_LINES];
    int       n = 0;

    all[n++]    = &r->pre;

    for (int i = 0; i < FX_REVERB_DIFFUSERS; i++) {
        all[n++] = &r->diffuser[i];
    }

    for (int i = 0; i < FX_REVERB_LINES; i++) {
        all[n++] = &r->line[i];
    }

    for (int i = 0; i < n; i++) {
        memset(all[i]->buf, 0, (all[i]->mask + 1) * sizeof(float));
    }

    fx_biquad_clear(&r->inLp);
    r->inHp.s   = 0.0f;
    r->modPhase = 0.0;
    r->wet      = r->wetTarget;
}

void fx_reverb_set(tFxReverb * r, int amount) {
    r->amount = (int)fx_clamp(amount, 0, 255);
    update(r);
}

void fx_reverb_set_decay(tFxReverb * r, double seconds) {
    r->decaySeconds = fx_clamp(seconds, 0.1, 30.0);
    update(r);
}

void fx_reverb_set_rich(tFxReverb * r, bool rich) {
    r->rich = rich;
}

// An 8-point Hadamard transform, scaled to keep the network lossless (notes §RV1).
static inline void hadamard8(float * v) {
    for (int h = 1; h < 8; h <<= 1) {
        for (int i = 0; i < 8; i += h << 1) {
            for (int j = i; j < i + h; j++) {
                float a = v[j], b = v[j + h];

                v[j]     = a + b;
                v[j + h] = a - b;
            }
        }
    }

    for (int i = 0; i < 8; i++) {
        v[i] *= 0.35355339f;
    }
}

void fx_reverb_process(tFxReverb * r, const float * in, float * outL, float * outR, int frames) {
    const float width = r->width, modDepth = (float)(REV_MOD_MS * 0.001 * r->rate);

    for (int i = 0; i < frames; i++) {
        float x   = in[i];
        float wet = fx_glide(&r->wet, r->wetTarget, r->wetGlide);
        float s   = fx_biquad(&r->inLp, x);

        s = fx_one_pole_hp(&r->inHp, s);
        line_push(&r->pre, s);
        s = line_tap(&r->pre, r->pre.len);

        for (int k = 0; k < FX_REVERB_DIFFUSERS; k++) {
            s = diffuse(&r->diffuser[k], s);
        }

        float v[FX_REVERB_LINES];

        for (int k = 0; k < FX_REVERB_LINES; k++) {
            v[k] = line_tap(&r->line[k], r->line[k].len);
        }

        if (r->rich) {   // notes §RV3
            r->modPhase += r->modStep;
            r->modPhase -= floor(r->modPhase);
            float m = fx_triangle(r->modPhase) * modDepth;

            v[0]         = fx_read_linear(r->line[0].buf, r->line[0].mask, r->line[0].at, r->line[0].len + m);
            v[5]         = fx_read_linear(r->line[5].buf, r->line[5].mask, r->line[5].at, r->line[5].len - m);
        }
        float l  = (v[0] - v[1]) + (v[2] - v[3]) + (v[4] - v[5]) + (v[6] - v[7]);
        float rr = (v[0] + v[1]) - (v[2] + v[3]) + (v[4] + v[5]) - (v[6] + v[7]);

        hadamard8(v);

        for (int k = 0; k < FX_REVERB_LINES; k++) {
            line_push(&r->line[k], (r->loopGain[k] * v[k]) + ((k & 1) ? -s : s));
        }

        float wl = (l + (width * rr)) * wet;
        float wr = (rr + (width * l)) * wet;

        outL[i] = x + wl;
        outR[i] = x + wr;
    }
}
