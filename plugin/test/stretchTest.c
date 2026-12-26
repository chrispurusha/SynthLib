/*
 * SynthLib - offline checks of synthlibStretch.c and synthlibFft.c.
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

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "synthlibFft.h"
#include "synthlibStretch.h"

#define LONG    (66150)
#define RATE    (44100.0)

static int   gFailed;
static float gX[LONG], gY[LONG], gZ[LONG];

static void check(int ok, const char * what) {
    if (!ok) {
        gFailed++;
        printf("FAIL %s\n", what);
    }
}

static double frequency(const float * x, uint32_t n, double rate) {
    uint32_t first = 0, last = 0, count = 0;

    for (uint32_t i = 1; i < n; i++) {
        if ((x[i - 1] < 0.0f) && (x[i] >= 0.0f)) {
            first = (count == 0) ? i : first;
            last  = i;
            count++;
        }
    }

    return (count < 2) ? 0.0 : (count - 1) * rate / (last - first);
}

static tSynthLibSound sound_of(const float * l, const float * r, int64_t frames, double rate, double frame) {
    return (tSynthLibSound){
        .left = l, .right = r, .frames = frames, .rate = rate, .frame = frame
    };
}

static bool stop_soon(void * user) {
    return ++*(int *)user > 2;
}

static double difference(const float * a, const float * b, int n) {
    double most = 0.0;

    for (int i = 0; i < n; i++) {
        most = fmax(most, fabs((double)a[i] - b[i]));
    }

    return most;
}

static void fft_checks(void) {
    tSynthLibFft * f = synthlib_fft_create(3, 10);
    static float   re[512], im[512], back[1024];

    for (int o = 3; o <= 10; o++) {
        int    n     = 1 << o;
        double worst = 0.0;

        synthlib_fft_forward(f, o, gX, re, im);

        for (int k = 0; k <= n / 2; k++) {   // against the sum itself
            double a = 0.0, b = 0.0, r = (k == n / 2) ? im[0] : re[k], i = ((k == 0) || (k == n / 2)) ? 0.0 : im[k];

            for (int j = 0; j < n; j++) {
                a += gX[j] * cos(2.0 * M_PI * j * k / n);
                b -= gX[j] * sin(2.0 * M_PI * j * k / n);
            }

            worst = fmax(worst, fmax(fabs(a - r), fabs(b - i)));
        }

        check(worst < 1e-3, "the transform is the sum it stands for");
        synthlib_fft_inverse(f, o, re, im, back);

        for (int j = 0; j < n; j++) {
            back[j] /= (float)n;
        }

        check(difference(back, gX, n) < 1e-6, "there and back");
    }

    synthlib_fft_destroy(f);
}

static void tone_checks(float * l, float * r) {
    const double lengths[] = {1.0 / 16.0, 0.5, 1.0, 1.3, 4.0, 16.0}, semis[] = {-24.0, 0.0, 7.0, 24.0};

    for (int i = 0; i < 6; i++) {
        for (int p = 0; p < 4; p++) {
            uint32_t       m = (uint32_t)(LONG * lengths[i] * 48000.0 / RATE);
            double         want = 440.0 * pow(2.0, semis[p] / 12.0), power = 0.0;
            tSynthLibSound s = sound_of(gX, gY, LONG, RATE, 0.0);

            l[m] = r[m] = 77.0f;
            check(synthlib_stretch_render(&s, 0, 48000.0, want / 440.0, l, r, m, NULL, NULL), "it renders");
            check((l[m] == 77.0f) && (r[m] == 77.0f), "no further than it was asked");

            for (uint32_t k = m / 4; k < 3 * m / 4; k++) {
                power += (double)l[k] * l[k];
            }

            check(fabs(10.0 * log10(power / (m / 2) / 0.125)) < 0.5, "a tone keeps its level");
            check(fabs(frequency(l + m / 8, m / 4 * 3, 48000.0) / want - 1.0) < 0.004, "and its pitch");

            for (uint32_t k = 0; k < m; k++) {
                r[k] /= 0.3f;
            }

            check(difference(l, r, (int)m) < 1e-3, "both sides are treated alike");
        }
    }
}

static void loop_checks(void) {   // notes §8: a sound that goes round, its sides together, in a stretcher made for another
    static float     both[4410 * 2], flat[44100], l[44100], r[44100];
    tSynthLibSound   big = sound_of(gX, gY, LONG, RATE, 0.186), loop = {both, both + 1, 4410, RATE, 0.046, 2, 441, 4410}, plain = sound_of(flat, flat, 44100, RATE, 0.046);

    for (int i = 0; i < 44100; i++) {   // 200 Hz: a whole number of times in the loop
        flat[i] = (float)(0.5 * sin(2.0 * M_PI * 200.0 / RATE * i));

        if (i < 4410) {
            both[2 * i]     = flat[i];
            both[2 * i + 1] = 0.5f * flat[i];
        }
    }

    tSynthLibStretch * a = synthlib_stretch_create(&big), * b = synthlib_stretch_create(&plain);
    float              worst = 0.0f, side = 0.0f;

    synthlib_stretch_sound(a, &loop);

    for (int i = 0; i < 2; i++) {
        synthlib_stretch_start(i ? b : a, 0.0, 0.0);
        synthlib_stretch_aim(i ? b : a, 20000.0, 40000.0);
    }

    for (int i = 0; i < 30000; i++) {
        float x, y;

        synthlib_stretch_read(a, 1.0, 40000.0 - i, &l[i], &r[i]);
        synthlib_stretch_read(b, 1.0, 40000.0 - i, &x, &y);
        worst = fmaxf(worst, fabsf(l[i] - x));
        side  = fmaxf(side, fabsf(r[i] - 0.5f * l[i]));
    }

    check(worst < 1e-3f, "a loop is heard as if it were written out");
    check(side < 1e-3f, "sides kept together are told apart");
    synthlib_stretch_destroy(a);
    synthlib_stretch_destroy(b);
}

static void frame_checks(void) {   // notes §4: what each material and Auto make of a sound
    double         drums[eSynthLibMaterialCount], tone[eSynthLibMaterialCount];
    static float   out[LONG * 2];

    for (int i = 0; i < LONG; i++) {   // six hits a second, half of each a noise
        int k = i % 7350;

        gZ[i] = (float)(exp(-k / 900.0) * (0.4 * sin(k * 0.03) + 0.4 * ((double)rand() / RAND_MAX - 0.5)));
    }

    synthlib_stretch_frames(gZ, gZ, LONG, RATE, drums);
    synthlib_stretch_frames(gX, gX, LONG, RATE, tone);
    check(drums[eSynthLibMaterialAuto] == drums[eSynthLibMaterialDrums], "Auto hears drums");
    check(tone[eSynthLibMaterialAuto] == tone[eSynthLibMaterialTonal], "Auto hears a tone");
    check((tone[eSynthLibMaterialSolo] < tone[eSynthLibMaterialDrums]) && (drums[eSynthLibMaterialSolo] > tone[eSynthLibMaterialSolo]), "a low voice has a longer frame");
    check(tone[eSynthLibMaterialPad] > tone[eSynthLibMaterialTonal], "a pad has the longest");

    for (int m = 0; m < eSynthLibMaterialCount; m++) {
        for (double rate = RATE; rate < 200000.0; rate *= 2.0) {
            tSynthLibSound s = sound_of(gX, gX, LONG, rate, tone[m]);

            check(synthlib_stretch_render(&s, 0, rate, 1.0, out, NULL, LONG * 2, NULL, NULL), "every material renders at any rate");
            check(fabs(frequency(out + LONG / 2, LONG, RATE) / 440.0 - 1.0) < 0.004, "and keeps its pitch");
            check(synthlib_stretch_render(&s, 0, rate, 1.0, out, NULL, LONG, NULL, NULL) && (difference(out, gX, LONG) < 1e-6), "and is a copy at its own length");
        }
    }
}

int main(void) {
    float *        l = malloc(sizeof(float) * LONG * 18), * r = malloc(sizeof(float) * LONG * 18);
    int            asked = 0;

    for (int i = 0; i < LONG; i++) {
        gX[i] = 0.5f * sinf((float)(2.0 * M_PI * 440.0 / RATE * i));
        gY[i] = 0.3f * gX[i];
    }

    fft_checks();
    tone_checks(l, r);
    frame_checks();
    loop_checks();

    tSynthLibSound mono = sound_of(gX, gX, LONG, RATE, 0.0), two = sound_of(gX, gZ, LONG, RATE, 0.0), one = sound_of(gZ, gZ, LONG, RATE, 0.0);

    memcpy(gZ, gX, sizeof(gZ));
    synthlib_stretch_render(&mono, 0, RATE, 1.0, l, NULL, LONG * 2, NULL, NULL);
    synthlib_stretch_render(&two, 0, RATE, 1.0, r, r + LONG * 2, LONG * 2, NULL, NULL);
    check(difference(l, r, LONG * 2) < 1e-5, "mono is stereo with both sides the same");
    synthlib_stretch_render(&mono, 0, RATE, 1.0, l, NULL, LONG, NULL, NULL);
    check(difference(l, gX, LONG) < 1e-6, "at its own length a sound is copied");
    synthlib_stretch_render(&mono, 1000, RATE, 1.0, l, NULL, LONG - 1000, NULL, NULL);
    check(difference(l, gX + 1000, LONG - 1000) < 1e-6, "from part way, the rest is copied");
    synthlib_stretch_render(&mono, 1033, RATE, 0.5, l, NULL, LONG / 2, NULL, NULL);
    r[0] = gX[1033];

    for (int i = 1; i < 2000; i++) {
        asked += fabsf(l[i] - l[i - 1]) > 0.0165f;   // an octave down, no step a tone would not have
    }

    check((asked == 0) && (fabsf(l[0] - r[0]) < 1e-4f), "it goes on from what came before");
    check(!synthlib_stretch_render(&mono, 0, RATE, 1.0, l, NULL, LONG, stop_soon, &asked), "told to stop, it stops");

    for (int n = 1; n < 3000; n = n * 3 + 1) {
        tSynthLibSound tiny = sound_of(gX, gX, n, RATE, 0.0);

        check(synthlib_stretch_render(&tiny, 0, RATE, 1.0, l, NULL, (uint32_t)n * 4, NULL, NULL), "a very short sound");
        check(isfinite(difference(l, gX, n)), "is a sound still");
    }

    for (int i = 0; i < LONG; i++) {   // a hit every quarter second
        int k = i % 11025;

        gZ[i] = (k < 400) ? (float)(0.8 * exp(-k / 60.0) * sin(k * 0.4)) : 0.0f;
    }

    synthlib_stretch_render(&one, 0, RATE, 1.0, l, NULL, LONG * 2, NULL, NULL);

    for (int h = 1; h < 6; h++) {
        int at = h * 22050 - 900;

        while ((at < h * 22050 + 900) && (fabsf(l[at]) < 0.2f)) {
            at++;
        }
        check(abs(at - h * 22050) < 30, "a hit lands where it should");
    }

    memset(gZ, 0, sizeof(gZ));
    synthlib_stretch_render(&one, 0, RATE, 1.0, l, NULL, LONG * 2, NULL, NULL);
    check(difference(l, l + LONG, LONG) == 0.0 && (l[0] == 0.0f), "silence stays silent");
    free(l);
    free(r);
    printf("stretchTest: %s\n", gFailed ? "FAILED" : "ok");
    return gFailed != 0;
}
