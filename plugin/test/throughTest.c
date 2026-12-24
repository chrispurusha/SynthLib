/*
 * SynthLib - offline checks of synthlibThrough.c.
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

// synthlibThrough.c: the effect's description, and its sound unchanged whatever the buffers; the instrument's own as before

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "synthlibThrough.h"

#define FRAMES    (512)

static int      gFailed, gRuns;
static bool     gMuted;
static uint32_t gInputs;

static void check(bool ok, const char * what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    gFailed += ok ? 0 : 1;
}

static void engine(void * inst, const float *const * in, uint32_t numIn, float ** out, uint32_t numOut, uint32_t frames,
                   const tSynthLibTransport * transport) {
    (void)inst;
    (void)in;
    (void)transport;
    gRuns++;
    gInputs = numIn;

    for (uint32_t ch = 0; ch < numOut; ch++) {
        for (uint32_t i = 0; i < frames; i++) {
            out[ch][i] = 7.0f;
        }
    }
}

static bool muted(const void * inst) {
    (void)inst;
    return gMuted;
}

static uint32_t latency(void * inst) {
    (void)inst;
    return 32;
}

static float gIn[2][FRAMES], gOut[2][FRAMES];

static void fill(void) {
    for (uint32_t i = 0; i < FRAMES; i++) {
        gIn[0][i] = (float)rand() / (float)RAND_MAX;
        gIn[1][i] = -(float)rand() / (float)RAND_MAX;
    }

    memset(gOut, 0x55, sizeof(gOut));
}

static bool all(const float * x, float v) {
    for (uint32_t i = 0; i < FRAMES; i++) {
        if (x[i] != v) {
            return false;
        }
    }

    return true;
}

int main(void) {
    static const uint8_t      a[16] = {1}, b[16] = {2};
    const tSynthLibPluginDesc synth   = {.name = "Synth", .isInstrument = true, .numParams = 3, .cb = {.latencySamples = latency, .process = engine}};
    tSynthLibPluginDesc       fx;
    tSynthLibThrough          t       = {.on = true};
    const tSynthLibSetup      setup   = {.sampleRate = 48000.0, .maxFrames = FRAMES};
    const float *             in[2]   = {gIn[0], gIn[1]};
    float *                   out[2]  = {gOut[0], gOut[1]};
    static float              kept[2][FRAMES];

    synthlib_through_describe(&fx, &synth, "Synth FX", a, b, 0x53796E78u);
    check(!fx.isInstrument && (fx.numInputs == 1) && (fx.inputs[0].channels == 2) && (strcmp(fx.name, "Synth FX") == 0), "an effect, with an input");
    check((fx.auType == 0x61756678u) && (fx.vst3ProcessorUid == a) && (fx.vst3ControllerUid == b), "its own ids");
    check((fx.cb.latencySamples == NULL) && (fx.numParams == 3) && (fx.cb.process == engine), "no latency; the rest the same");

    synthlib_through_prepare(&t, &setup);
    fill();
    synthlib_through_process(&t, engine, muted, NULL, in, 2, out, 2, FRAMES, NULL);
    check((memcmp(gOut, gIn, sizeof(gIn)) == 0) && (gRuns == 1) && (gInputs == 0), "two buffers: the sound to the bit, the engine run apart");

    fill();
    memcpy(kept, gIn, sizeof(gIn));
    float *                   same[2] = {gIn[0], gIn[1]};

    synthlib_through_process(&t, engine, muted, NULL, in, 2, same, 2, FRAMES, NULL);
    check(memcmp(gIn, kept, sizeof(gIn)) == 0, "one buffer for both");

    synthlib_through_process(&t, engine, muted, NULL, in, 1, same, 2, FRAMES, NULL);
    check((memcmp(gIn[0], kept[0], sizeof(gIn[0])) == 0) && (memcmp(gIn[1], kept[0], sizeof(gIn[0])) == 0), "a mono input to both sides");

    synthlib_through_process(&t, engine, muted, NULL, NULL, 0, out, 2, FRAMES, NULL);
    check(all(gOut[0], 0.0f) && all(gOut[1], 0.0f), "no input is silence");

    const tSynthLibSetup      small   = {.sampleRate = 48000.0, .maxFrames = 64};

    synthlib_through_prepare(&t, &small);
    fill();
    gRuns  = 0;
    synthlib_through_process(&t, engine, muted, NULL, in, 2, out, 2, FRAMES, NULL);
    check((memcmp(gOut, gIn, sizeof(gIn)) == 0) && (gRuns == 0), "a block longer than promised");
    synthlib_through_free(&t);
    fill();
    synthlib_through_process(&t, engine, muted, NULL, in, 2, out, 2, FRAMES, NULL);
    check(memcmp(gOut, gIn, sizeof(gIn)) == 0, "before prepare()");

    tSynthLibThrough          none    = {0};

    synthlib_through_prepare(&none, &setup);
    check(none.spare == NULL, "the instrument keeps no buffer");
    synthlib_through_process(&none, engine, muted, NULL, NULL, 0, out, 2, FRAMES, NULL);
    check(all(gOut[0], 7.0f) && all(gOut[1], 7.0f), "the instrument plays");
    gMuted = true;
    synthlib_through_process(&none, engine, muted, NULL, NULL, 0, out, 2, FRAMES, NULL);
    check(all(gOut[0], 0.0f) && all(gOut[1], 0.0f), "and is silent with its engine off");
    return (gFailed == 0) ? 0 : 1;
}
