/*
 * SynthLib - the drive section: six drive types with Tone and Depth.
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

// Notes: Docs/code-notes/fxModules.md, section "fxDrive".

#include "fxDrive.h"
#include <string.h>

// One type's voicing, by ear and measurement (notes §R1-§R3).
typedef struct {
    double inHpHz, preHz, preQ, preDb;
    double bias, shaperP, clean;   // shaperP 0: a hard limit rounded by a cubic
    double postHz, postQ, postDb, outLpHz;
    bool   dryBelow64;             // notes §R2: Depth fades the dry signal out over its first quarter
    double k[3];                   // ln gain = k0 + k1 u + k2 u^4
    double g[3];                   // level = g0 + g1 u + g2 u^2
    double depthSpan;              // u = depth / depthSpan, at most 1
} tVoicing;

static const tVoicing kVoicing[eFxDriveTypes] = {
    {
        433.0, 1352.0, 0.20, 15.3, -0.032, 0.0, 8.0, 125.0, 0.20, 5.04, 1883.0, true,
        {1.7185,    1.3922,   2.0871}, { 0.12681, -0.0065554,   0.014796}, 255.0
    },
    {
        472.0, 1837.0, 0.50, -11.1, 0.037, 10.05, 5.0, 347.0, 1.43, -2.74, 40000.0, true,
        {3.1938,    2.5949,   1.0738}, {0.062716,    0.22758,   -0.15637}, 255.0
    },
    {
        911.0, 248.0, 0.20, 12.23, 0.0168, 1.736, -1.0, 3920.0, 0.215, -0.49, 7149.0, true,
        {3.3234,    3.9119,   1.2737}, {0.071539,    0.20275,   -0.13173}, 255.0
    },
    {
        153.7, 5085.0, 0.34, -24.0, 0.090, 0.0, -0.788, 1486.0, 5.0, -0.57, 26885.0, true,
        {2.3705,    4.7286,  0.85789}, {0.019974,    0.23538,   -0.16525}, 255.0
    },
    {
        179.7, 1533.0, 0.20, -2.15, 0.0111, 0.0, 0.250, 293.0, 0.86, -0.34, 27602.0, true,
        {1.8368,    4.2575,    1.238}, { 0.13899,  -0.052065,   0.037227}, 255.0
    },
    {
        1.0, 1388.0, 4.41, 7.25, 0.0276, 0.0, 8.0, 2803.0, 0.214, 7.36, 5526.0, true,
        {3.6383, -0.075987, 0.033166}, {0.060185,   0.010127, -0.0060267}, 64.0
    },
};

// The drive's own tone, voiced by ear and measurement (notes §T2).
#define DRIVE_BASS_HZ      (256.0)
#define DRIVE_BASS_DB      (12.0)
#define DRIVE_TREBLE_HZ    (4073.0)
#define DRIVE_TREBLE_DB    (12.0)

static inline float shaper(float v, float p) {
    if (p <= 0.0f) {   // notes §R1
        float c = fminf(fmaxf(v, -1.0f), 1.0f);

        return (1.5f * c) - (0.5f * c * c * c);
    }
    return v / powf(1.0f + powf(fabsf(v), p), 1.0f / p);
}

static double dry_fade(int depth) {   // notes §R2
    double v = fx_clamp(4.0 * depth, 0.0, 255.0) / 255.0;

    return log1p(10.0 * v) / log(11.0);
}

static double inner_rate(const tFxDrive * d) {
    return d->antialias ? 2.0 * d->rate : d->rate;
}

static void update(tFxDrive * d) {
    const tVoicing * v = &kVoicing[d->type];
    double           r = inner_rate(d);
    double           u = fx_clamp(d->depth / v->depthSpan, 0.0, 1.0);

    fx_one_pole_set(&d->inHp, v->inHpHz, r);
    fx_one_pole_set(&d->outLp, fmin(v->outLpHz, 0.45 * r), r);
    fx_biquad_peak(&d->pre, v->preHz, v->preQ, v->preDb, r);
    fx_biquad_peak(&d->post, v->postHz, v->postQ, v->postDb, r);

    if (d->toneStage.rate != r) {
        fx_tone_set_rate(&d->toneStage, r);
    }
    fx_tone_voice(&d->toneStage, DRIVE_BASS_HZ, DRIVE_BASS_DB, DRIVE_TREBLE_HZ, DRIVE_TREBLE_DB);
    fx_tone_set(&d->toneStage, d->tone);

    d->bias      = (float)v->bias;
    d->shaperP   = (float)v->shaperP;
    d->clean     = (float)v->clean;
    d->biasOut   = shaper(d->bias, d->shaperP);
    d->kTarget   = (float)exp(v->k[0] + (v->k[1] * u) + (v->k[2] * u * u * u * u));
    d->gTarget   = (float)(v->g[0] + (v->g[1] * u) + (v->g[2] * u * u));
    d->mixTarget = (d->depth == 0) ? 0.0f : (v->dryBelow64 ? (float)dry_fade(d->depth) : 1.0f);
    d->glide     = fx_glide_coef(10.0, r);
}

static void make_half_band(tFxDrive * d) {   // notes §R5: a windowed sinc, computed rather than stored
    const int    mid  = FX_DRIVE_TAPS / 2;
    const double beta = 7.0;
    double       i0b = 0.0, term = 1.0;

    for (int k = 1; k < 40; k++) {   // the window's normaliser, I0(beta)
        term *= (beta / (2.0 * k)) * (beta / (2.0 * k));
        i0b  += term;
    }

    i0b += 1.0;

    for (int n = 0; n < FX_DRIVE_TAPS; n++) {
        int    m = n - mid;
        double s = (m == 0) ? 0.5 : (sin(FX_PI * m * 0.5) / (FX_PI * m));
        double r = (double)m / mid, a = beta * sqrt(fmax(0.0, 1.0 - (r * r))), i0 = 1.0;

        term    = 1.0;

        for (int k = 1; k < 40; k++) {
            term *= (a / (2.0 * k)) * (a / (2.0 * k));
            i0   += term;
        }

        d->h[n] = (float)(s * i0 / i0b);
    }
}

void fx_drive_init(tFxDrive * d, double rate) {
    memset(d, 0, sizeof(*d));
    d->rate      = rate;
    d->tone      = 128;
    d->antialias = true;
    d->inScale   = FX_DRIVE_INPUT_SCALE;
    fx_tone_init(&d->toneStage, 2.0 * rate);
    make_half_band(d);
    update(d);
    fx_drive_reset(d);
}

void fx_drive_set_rate(tFxDrive * d, double rate) {
    d->rate = rate;
    update(d);
    fx_drive_reset(d);
}

void fx_drive_reset(tFxDrive * d) {
    d->inHp.s  = 0.0f;
    d->outLp.s = 0.0f;
    fx_biquad_clear(&d->pre);
    fx_biquad_clear(&d->post);
    fx_tone_reset(&d->toneStage);
    memset(d->up, 0, sizeof(d->up));
    memset(d->down, 0, sizeof(d->down));
    d->upAt    = 0;
    d->downAt  = 0;
    d->k       = d->kTarget;
    d->g       = d->gTarget;
    d->mix     = d->mixTarget;
}

void fx_drive_set(tFxDrive * d, eFxDriveType type, int tone, int depth) {
    eFxDriveType t       = (eFxDriveType)fx_clamp(type, 0, eFxDriveTypes - 1);
    bool         newType = (t != d->type);

    d->type  = t;
    d->tone  = (int)fx_clamp(tone, 0, 255);
    d->depth = (int)fx_clamp(depth, 0, 255);
    update(d);

    if (newType) {   // notes §R6
        d->inHp.s  = 0.0f;
        d->outLp.s = 0.0f;
        fx_biquad_clear(&d->pre);
        fx_biquad_clear(&d->post);
        d->k       = d->kTarget;
        d->g       = d->gTarget;
    }
}

void fx_drive_set_antialias(tFxDrive * d, bool on) {
    if (on != d->antialias) {
        d->antialias = on;
        update(d);
        fx_drive_reset(d);
    }
}

void fx_drive_set_input_scale(tFxDrive * d, double scale) {
    d->inScale = fx_clamp(scale, 1e-6, 1e6);
}

int fx_drive_latency(const tFxDrive * d) {
    return d->antialias ? (FX_DRIVE_TAPS / 2) : 0;   // two half-bands at twice the rate
}

static inline float stage(tFxDrive * d, float x) {   // notes §R1: one sample at the inner rate
    float k   = fx_glide(&d->k, d->kTarget, d->glide);
    float g   = fx_glide(&d->g, d->gTarget, d->glide);
    float mix = fx_glide(&d->mix, d->mixTarget, d->glide);
    float u0  = fx_one_pole_hp(&d->inHp, x);
    float u   = fx_biquad(&d->pre, u0);
    float w   = shaper((k * u) + d->bias, d->shaperP) - d->biasOut + (d->clean * u0);

    w = fx_one_pole_lp(&d->outLp, fx_biquad(&d->post, w)) * g;
    fx_tone_process(&d->toneStage, &w, 1);
    return x + (mix * (w - x));
}

void fx_drive_process(tFxDrive * d, float * io, int frames) {
    if (d->depth == 0 && d->mix <= 0.0f && !d->antialias) {
        return;
    }
    const float in = (float)d->inScale, out = 1.0f / in;
    const int   n = FX_DRIVE_TAPS, mid = n / 2;

    for (int i = 0; i < frames; i++) {
        float x    = io[i] * in;

        if (!d->antialias) {
            io[i] = stage(d, x) * out;
            continue;
        }
        // Up: zero-stuffed through the half-band, the even outputs from the even taps, the odd from the centre.
        d->upAt            = (d->upAt + 1) % (mid + 1);
        d->up[d->upAt]     = x;
        float even = 0.0f;

        for (int t = 0; t <= mid; t += 1) {
            int tap = 2 * t;

            if (tap >= n) {
                break;
            }
            even += d->h[tap] * d->up[(d->upAt - t + (mid + 1)) % (mid + 1)];
        }

        float odd  = d->up[(d->upAt - (mid / 2) + (mid + 1)) % (mid + 1)];  // centre tap x 2 = 1

        float y0   = stage(d, 2.0f * even);
        float y1   = stage(d, odd);

        // Down: the same half-band, one output for two inputs.
        d->downAt          = (d->downAt + 1) % n;
        d->down[d->downAt] = y0;
        d->downAt          = (d->downAt + 1) % n;
        d->down[d->downAt] = y1;
        float acc  = 0.0f;

        for (int tap = 0; tap < n; tap++) {
            float h = d->h[tap];

            if (h != 0.0f) {
                acc += h * d->down[(d->downAt - tap + n) % n];
            }
        }

        io[i]              = acc * out;
    }
}
