/*
 * SynthLib - time stretching that leaves the attacks alone.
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
// Notes: Docs/code-notes/synthlibStretch.c.md - "// notes §k" refers there.

#include "synthlibStretch.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "synthlibBetween.h"
#include "synthlibFft.h"

#define ORDER_MOST        (14)
#define ORDER_LEAST       (9)
#define FRAME_S           (0.093) // for a tone, and where nothing was chosen. notes §4
#define LAPS              (4)     // frames over any one point
#define CLEAR             (0.3)   // of a frame: this far from an attack its window does not see it. notes §1
#define RING              (32768)
#define FASTEST           (4.0)
#define RENDER_FASTEST    (16.0)   // a whole sound at once has no hurry to make up, only what it was asked for
#define JOIN_S            (0.005)  // from one stretch to the next, all of it before the attack
#define JOIN_MOST         (0.66)   // ... of a short one
#define LOOK_UP           (4096)   // samples between asking whether to go on
#define BAND_LEAST        (4)      // bins either side of one that its agreement is judged over ...
#define BAND_PART         (16)     // ... and one more for each this many up
#define PARTS             (16)     // of a sound, looked at to choose its frame ...
#define PART              (16384)  // ... and how long each is
#define LONGEST_LOOK      (13)     // the longest frame a sound is looked at with
#define TIDIER            (0.9)    // bits: a sound with hits takes the short frame unless the long is tidier by this. notes §4
#define HITS              (1.5)    // attacks a second
#define DEEP_HZ           (170.0)  // what the shortest frame cannot tell apart ...
#define DEEP              (0.01)   // ... how much of the energy there makes a voice a low one ...
#define DEEPER            (0.25)   // ... and how much a bass
#define FAINT             (1e-10f) // of the loudest: below this a phase is noise

typedef struct {
    float * re, * im;
} tBins;

typedef struct {
    float   power;
    int32_t at;       // a bin, or -1 - bin for one of the frame before
} tHeapItem;

struct tSynthLibStretch {
    tSynthLibSound            sound;
    int                       sides;    // 1 where both are the same
    int                       room, roomSides; // the longest frame and the most sides it was made for
    double                    fastest;
    const float *             kernel;   // the caller's, or NULL
    tSynthLibFft *            fft;
    int                       order, size, hop;
    int                       suits;    // the order for this sound, and its longest. notes §4
    float *                   window[ORDER_MOST + 1];
    float *                   ring[2];
    int64_t                   made, at0;    // how far the output is whole; where in the sound it began
    double                    read;
    int64_t                   centre;       // the next frame's, in the output
    int64_t                   pos, lastPos; // ... and in the sound
    double                    exact, clearOf, plainTo, end;
    const tSynthLibWayPoint * by;           // the points still to come
    int                       byCount;
    double                    unit;
    bool                      plain;    // so far nothing has been moved: a copy
    tBins                     out[2], now[2], was[2];
    float *                   power, * powerWas, * cosine, * sine, * gain;
    float                     lap[LAPS]; // what frames 0, 1, .. hops apart add to the power of a copy. notes §5
    float *                   work;
    uint8_t *                 known;
    tHeapItem *               heap;
    int                       heapCount;
    double *                  agree;
};

// ---- a frame of the sound -----------------------------------------------------------------------------------------

// notes §8: samples [at, at + n) of one side, each times w, into out from its middle round; silence where there is none
static void take(const tSynthLibSound * s, int ch, int64_t at, int n, const float * w, float * out) {
    const float * x    = ch ? s->right : s->left;
    int           half = n / 2, stride = (s->stride > 0) ? s->stride : 1;
    int64_t       loop = s->loopEnd - s->loopStart;
    int64_t       k    = ((loop > 0) && (at >= s->loopEnd)) ? s->loopStart + (at - s->loopStart) % loop : at;

    for (int i = 0; i < n; i++, k++) {
        k                         = ((loop > 0) && (k == s->loopEnd)) ? s->loopStart : k;
        out[(i + half) & (n - 1)] = ((k >= 0) && (k < s->frames)) ? x[k * stride] * w[i] : 0.0f;
    }
}

static void take_frame(tSynthLibStretch * s, int64_t centre, tBins * out, int ch) {
    take(&s->sound, ch, centre - s->size / 2, s->size, s->window[s->order], s->work);   // turned half round, so that a frame's own middle has no slope of phase
    synthlib_fft_forward(s->fft, s->order, s->work, out->re, out->im);
}

static void add_plain(tSynthLibStretch * s, int64_t centre, int64_t pos) {   // what a frame left as it is comes back as
    const float * w = s->window[s->order];
    int           n = s->size, half = n / 2;

    for (int ch = 0; ch < s->sides; ch++) {
        take(&s->sound, ch, pos - half, n, w, s->work);

        for (int i = 0; i < n; i++) {
            s->ring[ch][(centre - half + i) & (RING - 1)] += w[i] * (2.0f / 3.0f) * s->work[(i + half) & (n - 1)];
        }
    }
}

static void add_frame(tSynthLibStretch * s, int64_t centre) {
    const float * w = s->window[s->order];
    int           n = s->size, half = n / 2;
    float         g = (2.0f / 3.0f) / (float)n;

    for (int ch = 0; ch < s->sides; ch++) {
        synthlib_fft_inverse(s->fft, s->order, s->out[ch].re, s->out[ch].im, s->work);

        for (int i = 0; i < n; i++) {
            s->ring[ch][(centre - half + i) & (RING - 1)] += g * w[i] * s->work[(i + half) & (n - 1)];
        }
    }
}

// ---- the phases: notes §2 -----------------------------------------------------------------------------------------

static void push(tSynthLibStretch * s, float power, int32_t at) {
    int i = s->heapCount++;

    for ( ; (i > 0) && (s->heap[(i - 1) / 2].power < power); i = (i - 1) / 2) {
        s->heap[i] = s->heap[(i - 1) / 2];
    }

    s->heap[i] = (tHeapItem){
        power, at
    };
}

static tHeapItem pop(tSynthLibStretch * s) {
    tHeapItem top = s->heap[0], last = s->heap[--s->heapCount];
    int       i = 0;

    for ( ; ;) {
        int k = 2 * i + 1;

        if (k >= s->heapCount) {
            break;
        }
        k         += ((k + 1 < s->heapCount) && (s->heap[k + 1].power > s->heap[k].power)) ? 1 : 0;

        if (s->heap[k].power <= last.power) {
            break;
        }
        s->heap[i] = s->heap[k];
        i          = k;
    }

    s->heap[i] = last;
    return top;
}

static void turn(tSynthLibStretch * s, float slope) {   // the angle each bin turns by, spread from the strongest
    int   half  = s->size / 2;
    float most  = 0.0f;

    for (int m = 0; m < half; m++) {
        s->power[m]    = 0.0f;
        s->powerWas[m] = 0.0f;

        for (int ch = 0; ch < s->sides; ch++) {
            float a = s->now[ch].re[m], b = (m > 0) ? s->now[ch].im[m] : 0.0f;
            float c = s->was[ch].re[m], d = (m > 0) ? s->was[ch].im[m] : 0.0f;

            s->power[m]    += a * a + b * b;
            s->powerWas[m] += c * c + d * d;
        }

        most           = fmaxf(most, s->power[m]);
        s->known[m]    = 0;
    }

    float faint = most * FAINT + 1e-20f;

    s->heapCount = 0;

    for (int m = 1; m < half; m++) {
        if (s->power[m] <= faint) {
            s->known[m]  = 1;
            s->cosine[m] = 1.0f;
            s->sine[m]   = 0.0f;
        } else if (s->powerWas[m] > faint) {
            push(s, s->powerWas[m], -1 - m);
        }
    }

    s->cosine[0] = 1.0f;
    s->sine[0]   = 0.0f;
    s->known[0]  = 1;

    for (int seed = 1; ;) {
        if (s->heapCount == 0) {   // what was not there before starts with its own phase
            while ((seed < half) && s->known[seed]) {
                seed++;
            }

            if (seed == half) {
                break;
            }
            int best = seed;

            for (int m = seed; m < half; m++) {
                best = (!s->known[m] && (s->power[m] > s->power[best])) ? m : best;
            }

            s->known[best]  = 1;
            s->cosine[best] = 1.0f;
            s->sine[best]   = 0.0f;
            push(s, s->power[best], best);
        }
        tHeapItem h = pop(s);

        if (h.at < 0) {   // on in time: what the last frame turned by, from where the sound was a hop ago
            int   m = -1 - h.at;

            if (s->known[m]) {
                continue;
            }
            float re = 0.0f, im = 0.0f;

            for (int ch = 0; ch < s->sides; ch++) {   // both sides turn together, by the stronger
                float a = s->out[ch].re[m], b = s->out[ch].im[m], c = s->was[ch].re[m], d = s->was[ch].im[m];
                re += a * c + b * d;
                im += b * c - a * d;
            }

            float g = sqrtf(re * re + im * im);

            s->cosine[m] = (g > 0.0f) ? re / g : 1.0f;
            s->sine[m]   = (g > 0.0f) ? im / g : 0.0f;
            s->known[m]  = 1;
            push(s, s->power[m], m);
            continue;
        }

        for (int d = -1; d <= 1; d += 2) {   // on in pitch
            int   m = h.at, k = m + d;

            if ((k < 1) || (k >= half) || s->known[k]) {
                continue;
            }
            float c = s->cosine[m], n = s->sine[m];

            if (slope != 0.0f) {
                float re = 0.0f, im = 0.0f;

                for (int ch = 0; ch < s->sides; ch++) {
                    float a = s->now[ch].re[k], b = s->now[ch].im[k], e = s->now[ch].re[m], f = s->now[ch].im[m];
                    re += a * e + b * f;
                    im += b * e - a * f;
                }

                float more = slope * atan2f(im, re), mc = cosf(more), ms = sinf(more), was = c;

                c = was * mc - n * ms;
                n = was * ms + n * mc;
            }
            s->cosine[k] = c;
            s->sine[k]   = n;
            s->known[k]  = 1;
            push(s, s->power[k], k);
        }
    }
}

// notes §5: frames that do not agree add as noise does, which is less than a copy; made up for, band by band
static void make_up(tSynthLibStretch * s) {
    int      half = s->size / 2;
    double * agree = s->agree, * power = s->agree + half + 1;

    agree[0] = power[0] = 0.0;

    for (int m = 0; m < half; m++) {   // running sums, so any width of band costs the same
        double a = 0.0, p = 0.0, q = 0.0;

        for (int ch = 0; (m > 0) && (ch < s->sides); ch++) {
            float x = s->was[ch].re[m], y = s->was[ch].im[m], u = s->out[ch].re[m], v = s->out[ch].im[m];

            a += u * (x * s->cosine[m] - y * s->sine[m]) + v * (x * s->sine[m] + y * s->cosine[m]);
            p += x * x + y * y;
            q += u * u + v * v;
        }

        agree[m + 1] = agree[m] + a;
        power[m + 1] = power[m] + 0.5 * (p + q);
    }

    for (int m = 0; m < half; m++) {
        int    wide = BAND_LEAST + m / BAND_PART, from = (m > wide) ? m - wide : 0, to = (m + wide + 1 < half) ? m + wide + 1 : half;
        double p = power[to] - power[from], c = (p > 0.0) ? fmin(1.0, fmax(0.0, (agree[to] - agree[from]) / p)) : 1.0;
        double sum = 0.0, on = 1.0;

        for (int j = 0; j < LAPS; j++, on *= c) {
            sum += s->lap[j] * on;
        }

        s->gain[m] = (float)(1.0 / sqrt(sum));
    }
}

// ---- frame by frame -----------------------------------------------------------------------------------------------

static void next_frame(tSynthLibStretch * s, double left) {
    int     half = s->size / 2;
    double  clear = CLEAR * s->size, due = left - ((double)s->centre - s->read), move = s->hop;
    int64_t o0   = s->centre + half - s->hop;

    for (int i = 0; i < s->hop; i++) {   // what this frame is the first to reach
        for (int ch = 0; ch < s->sides; ch++) {
            s->ring[ch][(o0 + i) & (RING - 1)] = 0.0f;
        }
    }

    if (!isinf(s->end) && ((double)s->centre > s->plainTo) && (due + s->hop > clear)) {   // notes §1
        double file = s->end - (s->exact - s->hop) - clear, time = due + s->hop - clear;

        while ((s->byCount > 0) && (s->by->rest * s->unit >= due + 0.5 * s->hop)) {
            s->by++;
            s->byCount--;
        }

        if ((s->byCount > 0) && (s->by->rest * s->unit > clear) && (s->by->file < s->end - clear)) {
            file = s->by->file - (s->exact - s->hop);
            time = due + s->hop - s->by->rest * s->unit;
        }

        if (fabs(file - time) > 0.51) {
            move = fmin(s->fastest * s->hop, fmax(0.0, s->hop * file / fmax((double)s->hop, time)));
        }
    }
    s->exact += move - s->hop;
    s->pos    = (int64_t)llround(s->exact);

    if (s->plain && (s->pos - s->lastPos == s->hop)) {
        add_plain(s, s->centre, s->pos);
    } else {
        if (s->plain) {
            for (int ch = 0; ch < s->sides; ch++) {
                take_frame(s, s->lastPos, &s->out[ch], ch);
            }

            s->plain = false;
        }

        for (int ch = 0; ch < s->sides; ch++) {
            take_frame(s, s->pos, &s->now[ch], ch);
            take_frame(s, s->pos - s->hop, &s->was[ch], ch);
        }

        turn(s, 0.0f);
        make_up(s);

        for (int ch = 0; ch < s->sides; ch++) {
            s->out[ch].re[0] = s->now[ch].re[0];
            s->out[ch].im[0] = s->now[ch].im[0];

            for (int m = 1; m < half; m++) {
                float a = s->now[ch].re[m], b = s->now[ch].im[m];
                s->out[ch].re[m] = s->gain[m] * (a * s->cosine[m] - b * s->sine[m]);
                s->out[ch].im[m] = s->gain[m] * (a * s->sine[m] + b * s->cosine[m]);
            }
        }

        add_frame(s, s->centre);
    }
    s->made    = s->centre - half + s->hop;   // the frames to come begin here
    s->lastPos = s->pos;
    s->centre += s->hop;
    s->exact  += s->hop;
}

static void begin(tSynthLibStretch * s, int order) {
    s->order   = order;
    s->size    = 1 << order;
    s->hop     = s->size / LAPS;
    s->plain   = true;
    s->plainTo = s->clearOf + CLEAR * s->size;
    s->centre  = (int64_t)floor(s->read) - s->size / 2 - SYNTHLIB_BETWEEN_TAPS;
    s->made    = s->centre - s->size / 2;
    s->exact   = (double)(s->at0 + s->centre);
    s->lastPos = s->at0 + s->centre - s->hop;

    for (int ch = 0; ch < s->sides; ch++) {
        memset(s->ring[ch], 0, sizeof(float) * RING);
    }
}

void synthlib_stretch_start(tSynthLibStretch * s, double pos, double from) {   // in the shortest frame, which costs nothing while it is a copy
    s->at0     = (int64_t)llround(pos);
    s->end     = INFINITY;
    s->read    = 0.0;
    s->clearOf = fmax(0.0, from - pos);
    s->byCount = 0;

    begin(s, ORDER_LEAST);
}

void synthlib_stretch_aim(tSynthLibStretch * s, double end, double length) {
    double span  = fmin(end - (double)s->at0 - s->read, length);
    int    order = s->suits;

    while ((order > ORDER_LEAST) && (2.0 * CLEAR * (1 << order) > 0.6 * span)) {
        order--;
    }
    s->end = end;
    begin(s, order);
}

void synthlib_stretch_by(tSynthLibStretch * s, const tSynthLibWayPoint * points, int count) {
    s->by      = points;
    s->byCount = count;
}

void synthlib_stretch_unit(tSynthLibStretch * s, double unit) {
    s->unit = unit;
}

void synthlib_stretch_read(tSynthLibStretch * s, double step, double left, float * l, float * r) {
    while ((double)s->made < s->read + SYNTHLIB_BETWEEN_TAPS) {
        next_frame(s, left);
    }
    synthlib_between_ring(s->kernel, s->ring[0], s->ring[s->sides - 1], RING - 1, s->read, l, r);
    s->read += step;
}

// ---- the frame that suits a sound: notes §4 -----------------------------------------------------------------------

typedef struct {
    double all, cubes;   // of the energy in each place in time and pitch
    double deep;         // ... and of all, what lies below DEEP_HZ
} tSpread;

static void spread_of(tSynthLibFft * fft, int order, const float * x, float * work, double rate, tSpread * out) {
    int     n = 1 << order, half = n / 2, low = (int)(DEEP_HZ * n / rate);
    float * w = work + n, * re = work + 2 * n, * im = work + 2 * n + half;

    for (int i = 0; i < n; i++) {
        w[i] = (float)(0.5 - 0.5 * cos(2.0 * M_PI * i / n));
    }

    for (int at = 0; at + n <= PART; at += n / LAPS) {
        for (int i = 0; i < n; i++) {
            work[i] = x[at + i] * w[i];
        }

        synthlib_fft_forward(fft, order, work, re, im);

        for (int m = 1; m < half; m++) {
            double p = ((double)re[m] * re[m] + (double)im[m] * im[m]) / n;

            out->all   += p;
            out->cubes += p * p * p;
            out->deep  += (m <= low) ? p : 0.0;
        }
    }
}

static double spread_bits(const tSpread * s) {   // Renyi's entropy, of order 3
    return (s->all > 0.0) ? -0.5 * log2(s->cubes / pow(s->all, 3.0)) : 0.0;
}

static bool has_hits(const float * left, const float * right, int64_t frames, double rate) {
    int count = 0;

    free(synthlib_stretch_attacks(left, right, frames, rate, &count));
    return count * rate > HITS * (double)frames;
}

void synthlib_stretch_frames(const float * left, const float * right, int64_t frames, double rate, double frame[eSynthLibMaterialCount]) {
    int            longest = (int)fmax(ORDER_LEAST + 1, fmin(LONGEST_LOOK, round(log2(FRAME_S * rate))));
    int            half    = 1 << (longest - 1);
    int64_t        span    = frames + 2 * half;
    int            parts   = (int)((span < (int64_t)PARTS * PART) ? (span + PART - 1) / PART : PARTS);
    float *        x       = malloc(PART * sizeof(float)), * work = malloc((sizeof(float) * 3) << longest);
    tSynthLibFft * fft     = synthlib_fft_create(longest - 1, longest);
    tSpread        is[2]   = {{0}}; // in the short frame, in the long
    bool           looked  = (fft != NULL) && (x != NULL) && (work != NULL);

    for (int p = 0; looked && (p < parts); p++) {
        int64_t from = (span < (int64_t)PARTS * PART) ? (int64_t)p * PART - half : (frames - PART) * p / (PARTS - 1);

        for (int i = 0; i < PART; i++) {
            int64_t k = from + i;

            x[i] = ((k >= 0) && (k < frames)) ? left[k] + right[k] : 0.0f;
        }

        spread_of(fft, longest - 1, x, work, rate, &is[0]);
        spread_of(fft, longest, x, work, rate, &is[1]);
    }

    double deep    = (is[1].all > 0.0) ? is[1].deep / is[1].all : 1.0;
    double tidier  = spread_bits(&is[0]) - spread_bits(&is[1]);
    bool   isShort = looked && (tidier < TIDIER) && ((tidier < 0.0) || has_hits(left, right, frames, rate));

    frame[eSynthLibMaterialDrums] = 0.5 * FRAME_S;
    frame[eSynthLibMaterialSolo]  = (deep < DEEP) ? 0.25 * FRAME_S : (deep < DEEPER) ? 0.5 * FRAME_S : FRAME_S;
    frame[eSynthLibMaterialTonal] = FRAME_S;
    frame[eSynthLibMaterialPad]   = 2.0 * FRAME_S;
    frame[eSynthLibMaterialAuto]  = isShort ? 0.5 * FRAME_S : FRAME_S;

    synthlib_fft_destroy(fft);
    free(x);
    free(work);
}

static bool room_for(tBins * b, int n) {
    b->re = calloc((size_t)n, sizeof(float));
    b->im = calloc((size_t)n, sizeof(float));
    return (b->re != NULL) && (b->im != NULL);
}

void synthlib_stretch_sound(tSynthLibStretch * s, const tSynthLibSound * sound) {
    double frame = (sound->frame > 0.0) ? sound->frame : FRAME_S;

    s->sound = *sound;
    s->sides = ((sound->right == sound->left) || (s->roomSides == 1)) ? 1 : 2;
    s->suits = (int)fmax(ORDER_LEAST, fmin(s->room, round(log2(frame * sound->rate))));
}

tSynthLibStretch * synthlib_stretch_create(const tSynthLibSound * sound) {
    tSynthLibStretch * s  = calloc(1, sizeof(*s));

    if (s == NULL) {
        return NULL;
    }
    s->room      = ORDER_MOST;
    s->roomSides = 2;
    synthlib_stretch_sound(s, sound);
    s->room      = s->suits;
    s->roomSides = s->sides;
    s->fastest   = FASTEST;
    s->fft      = synthlib_fft_create(ORDER_LEAST, s->suits);

    int                most = 1 << s->suits, half = most / 2;
    bool               ok = s->fft != NULL;

    for (int o = ORDER_LEAST; o <= s->suits; o++) {
        s->window[o] = malloc(sizeof(float) << o);
        ok           = ok && (s->window[o] != NULL);

        for (int i = 0; ok && (i < 1 << o); i++) {
            s->window[o][i] = (float)(0.5 - 0.5 * cos(2.0 * M_PI * i / (1 << o)));
        }
    }

    for (int ch = 0; ch < s->sides; ch++) {
        s->ring[ch] = calloc(RING, sizeof(float));
        ok          = room_for(&s->out[ch], half) && room_for(&s->now[ch], half) && room_for(&s->was[ch], half) && ok && (s->ring[ch] != NULL);
    }

    s->power    = calloc((size_t)half, sizeof(float));
    s->powerWas = calloc((size_t)half, sizeof(float));
    s->cosine   = calloc((size_t)half, sizeof(float));
    s->sine     = calloc((size_t)half, sizeof(float));
    s->gain     = calloc((size_t)half, sizeof(float));
    s->work     = calloc((size_t)most, sizeof(float));
    s->known    = calloc((size_t)half, 1);
    s->heap     = calloc((size_t)most, sizeof(tHeapItem));
    s->agree    = calloc((size_t)most + 2, sizeof(double));

    if (  !ok || (s->power == NULL) || (s->powerWas == NULL) || (s->cosine == NULL) || (s->sine == NULL) || (s->gain == NULL)
       || (s->work == NULL) || (s->known == NULL) || (s->heap == NULL) || (s->agree == NULL)) {
        synthlib_stretch_destroy(s);
        return NULL;
    }
    const float * w = s->window[ORDER_LEAST];
    int           n = 1 << ORDER_LEAST, hop = n / LAPS;

    for (int j = 0; j < LAPS; j++) {
        for (int i = 0; i + j * hop < n; i++) {
            s->lap[j] += (j ? 2.0f : 1.0f) * (4.0f / 9.0f) * w[i] * w[i] * w[i + j * hop] * w[i + j * hop] / (float)hop;
        }
    }

    synthlib_between_prepare();
    return s;
}

void synthlib_stretch_destroy(tSynthLibStretch * s) {
    if (s == NULL) {
        return;
    }

    for (int o = ORDER_LEAST; o <= ORDER_MOST; o++) {
        free(s->window[o]);
    }

    for (int ch = 0; ch < 2; ch++) {
        tBins * all[] = {&s->out[ch], &s->now[ch], &s->was[ch]};

        free(s->ring[ch]);

        for (int i = 0; i < 3; i++) {
            free(all[i]->re);
            free(all[i]->im);
        }
    }

    synthlib_fft_destroy(s->fft);
    free(s->power);
    free(s->powerWas);
    free(s->cosine);
    free(s->sine);
    free(s->gain);
    free(s->work);
    free(s->known);
    free(s->heap);
    free(s->agree);
    free(s);
}

void synthlib_stretch_kernel(tSynthLibStretch * s, const float * kernel) {
    s->kernel = kernel;
}

// ---- the attacks: notes §6 ----------------------------------------------------------------------------------------

#define HOP_S      (0.0029)
#define APART_S    (0.045)    // no two attacks closer
#define RISE       (0.7)      // how far the level must climb, in nepers over what came before

int32_t * synthlib_stretch_attacks(const float * left, const float * right, int64_t frames, double rate, int * found) {
    int64_t   hop = (int64_t)fmax(16.0, HOP_S * rate), count = frames / hop;
    int       back = 8, last = -1;
    double    top     = 0.0;
    double *  level   = calloc((size_t)count + 1, sizeof(double));

    int32_t * attacks = malloc(4 * ((size_t)(count / (int64_t)(APART_S / HOP_S)) + 4));

    *found = 0;

    if ((level == NULL) || (attacks == NULL)) {
        free(level);
        free(attacks);
        return NULL;
    }

    for (int64_t h = 0; h < count; h++) {   // the differences: an attack is brighter than what it breaks into
        double sum = 0.0;

        for (int64_t n = h * hop + 1; n < (h + 1) * hop; n++) {
            double a = left[n] - left[n - 1], b = right[n] - right[n - 1];
            sum += a * a + b * b;
        }

        level[h] = sum / (double)hop;
        top      = fmax(top, level[h]);
    }

    for (int64_t h = 0; h < count; h++) {
        double before = 1e-5 * top + 1e-12, here = level[h];

        for (int64_t k = h - 1; (k >= 0) && (k >= h - back); k--) {   // the louder of what has just been, dying away
            before = fmax(before, level[k] * exp(-0.12 * (double)(h - k)));
        }

        if ((0.5 * log(here / before) > RISE) && ((last < 0) || ((h - last) * HOP_S > APART_S))) {
            int64_t n = h * hop, to = n + hop;
            float   peak = 0.0f;

            for (int64_t k = n; k < to; k++) {
                peak = fmaxf(peak, fabsf(left[k]) + fabsf(right[k]));
            }

            n                   = (n > hop) ? n - hop : 0;

            while ((n < to) && (fabsf(left[n]) + fabsf(right[n]) < 0.2f * peak)) {   // from where it starts to show
                n++;
            }
            attacks[(*found)++] = (int32_t)n;
            last                = (int)h;
        }
    }

    free(level);
    return attacks;
}

// ---- a whole sound at once: notes §7 ------------------------------------------------------------------------------

bool synthlib_stretch_render(const tSynthLibSound * sound, int64_t from, double outRate, double pitch, float * outLeft, float * outRight, uint32_t outFrames,
                             bool (*cancelled)(void * user), void * user) {
    if ((from < 0) || (from >= sound->frames) || (outFrames == 0)) {
        return false;
    }
    double             per     = (double)outFrames / (double)(sound->frames - from); // samples out for one in
    double             step    = pitch * sound->rate / outRate;                      // of what is stretched, for one out
    int                count   = 0;
    tSynthLibSound     own     = *sound;

    if (own.frame <= 0.0) {
        double frame[eSynthLibMaterialCount];

        synthlib_stretch_frames(sound->left, sound->right, sound->frames, sound->rate, frame);
        own.frame = frame[eSynthLibMaterialAuto];
    }

    int32_t *          attack  = synthlib_stretch_attacks(sound->left, sound->right, sound->frames, sound->rate, &count);
    tSynthLibStretch * s[2]    = {synthlib_stretch_create(&own), synthlib_stretch_create(&own)};
    float *            kernel  = (step > 1.001) ? synthlib_between_kernel(NULL, 0.96 / step) : NULL;
    bool               ok      = (attack != NULL) && (s[0] != NULL) && (s[1] != NULL) && ((step <= 1.001) || (kernel != NULL));
    double             due     = (double)outFrames;  // where what plays now gives way
    int                next = 0, turn = 0;
    uint32_t           join    = 0;                  // how long before that the next one comes in
    bool               joining = false;

    for (int i = 0; ok && (i < 2); i++) {
        s[i]->fastest = RENDER_FASTEST;
        synthlib_stretch_kernel(s[i], kernel);
    }

    for (uint32_t i = 0; ok && (i < outFrames); i++) {
        if ((i % LOOK_UP) == 0) {
            ok = (cancelled == NULL) || !cancelled(user);
        }

        if ((i == 0) || (joining && ((double)i >= due))) {   // an attack is reached: on to the next, or the end
            double end = (double)sound->frames;

            turn    = (i == 0) ? turn : 1 - turn;
            joining = false;
            due     = (double)outFrames;

            if (i == 0) {
                synthlib_stretch_start(s[turn], (double)from, (double)from);
            }

            while ((next < count) && ((double)(attack[next] - from) * per < (double)i + 1.0)) {
                next++;
            }

            if (next < count) {
                end = attack[next];
                due = (end - (double)from) * per;
            }
            join    = (uint32_t)fmin(JOIN_S * outRate, JOIN_MOST * (due - i));
            synthlib_stretch_aim(s[turn], end, (due - i) * step);
        }
        float l, r;

        if (!joining && (next < count) && ((double)i >= due - join)) {
            joining = true;
            synthlib_stretch_start(s[1 - turn], attack[next] - (due - i) * step, attack[next]);
        }
        synthlib_stretch_read(s[turn], step, (due - i) * step, &l, &r);

        if (joining) {
            float a, b, x = (float)fmin(1.0, 1.0 - (due - i) / (join + 1.0));

            synthlib_stretch_read(s[1 - turn], step, INFINITY, &a, &b);

            if (attack[next] - (due - i) * step >= 0.0) {   // before the sound's start there is nothing to come in with
                l += x * (a - l);
                r += x * (b - r);
            }
        }
        outLeft[i] = l;

        if (outRight != NULL) {
            outRight[i] = r;
        }
    }

    synthlib_stretch_destroy(s[0]);
    synthlib_stretch_destroy(s[1]);
    free(kernel);
    free(attack);
    return ok;
}
