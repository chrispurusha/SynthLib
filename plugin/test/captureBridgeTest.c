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

// audio/captureBridge.c over a device and a clock made here, so every run is the same

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "captureBridge.h"
#include "synthlibLog.h"

#define CHECK(x)    do {gChecks++; if (!(x)) {gFailed++; printf("FAILED line %d: %s\n", __LINE__, # x);}} while (0)

static int      gChecks, gFailed;

// ---- the clock, one tick a nanosecond
static uint64_t gNow = 1000000000ull;

UInt64 AudioGetCurrentHostTime(void) {
    return gNow;
}

UInt64 AudioConvertNanosToHostTime(UInt64 nanos) {
    return nanos;
}

UInt64 AudioConvertHostTimeToNanos(UInt64 time) {
    return time;
}

void synthlib_log_line(const char * format, ...) {
    (void)format;
}

// ---- the device
static struct {
    uint32_t        frames;
    double          rate, ppm, next;
    uint64_t        played;
    bool            foreign, refuses, wontStart;
    int             open;
    tDeviceStream * streams[4];
} gDevice;

double device_sample_rate(AudioObjectID id) {
    (void)id;
    return gDevice.rate;
}

bool device_set_sample_rate(AudioObjectID id, double rate) {
    (void)id;
    gDevice.rate = rate;
    return true;
}

bool device_set_sample_rate_and_wait(AudioObjectID id, double rate) {
    return device_set_sample_rate(id, rate);
}

uint32_t device_buffer_frames(AudioObjectID id) {
    (void)id;
    return gDevice.frames;
}

bool device_set_buffer_frames(AudioObjectID id, uint32_t frames) {
    (void)id;
    gDevice.frames = frames;
    return true;
}

bool device_buffer_frame_range(AudioObjectID id, uint32_t * low, uint32_t * high) {
    (void)id;
    *low  = 32;
    *high = 2048;
    return true;
}

bool device_is_running_somewhere(AudioObjectID id) {
    (void)id;
    return gDevice.foreign || (gDevice.open > 0);
}

bool device_wait_until_idle(AudioObjectID id, unsigned timeoutMs) {
    (void)id;
    (void)timeoutMs;
    return true;
}

uint32_t device_latency_frames(AudioObjectID id, bool isInput) {
    (void)id;
    (void)isInput;
    return gDevice.frames;
}

bool device_open(tDeviceStream * stream, AudioObjectID id, bool isInput, uint32_t first, uint32_t channels, uint32_t maxFrames,
                 tDeviceCallback callback, void * user) {
    memset(stream, 0, sizeof(*stream));
    stream->id           = id;
    stream->isInput      = isInput;
    stream->firstChannel = first;
    stream->channels     = channels;
    stream->callback     = callback;
    stream->user         = user;
    stream->scratch      = malloc((size_t)maxFrames * channels * sizeof(float));
    return !gDevice.refuses;
}

bool device_start(tDeviceStream * stream) {
    if (gDevice.wontStart) {
        return false;
    }
    gDevice.streams[gDevice.open++] = stream;
    gDevice.next                    = (double)gNow;
    return true;
}

void device_close(tDeviceStream * stream) {
    for (int i = 0; i < gDevice.open; i++) {
        if (gDevice.streams[i] == stream) {
            gDevice.streams[i] = gDevice.streams[--gDevice.open];
            break;
        }
    }

    free(stream->scratch);
    stream->scratch = NULL;
}

static double gHeard, gHeardStep;      // what the device was given: its sum of squares, and its largest step
static long   gHeardFrames;
static float  gHeardLast;

static void feed(void) {
    static float input[4096], output[4096];

    for (int s = 0; s < gDevice.open; s++) {
        tDeviceStream * stream = gDevice.streams[s];

        if (!stream->isInput) {
            stream->callback(stream->user, NULL, output, gDevice.frames);

            for (uint32_t i = 0; i < gDevice.frames; i++) {
                float value = output[i * stream->channels];

                gHeard    += (double)value * value;
                gHeardStep = fmax(gHeardStep, fabs((double)value - gHeardLast));
                gHeardLast = value;
                gHeardFrames++;
                CHECK((stream->channels == 1) || (output[(i * 2) + 1] == value));
            }

            continue;
        }

        for (uint32_t i = 0; i < gDevice.frames; i++) {
            float value = 0.5f * (float)sin((double)(gDevice.played + i) * 2.0 * M_PI * 1000.0 / 48000.0);

            for (uint32_t c = 0; c < stream->channels; c++) {
                input[(i * stream->channels) + c] = value;
            }
        }

        stream->callback(stream->user, input, NULL, gDevice.frames);
    }

    gDevice.played += gDevice.frames;
    gDevice.next   += (gDevice.frames / (gDevice.rate * (1.0 + (gDevice.ppm * 1e-6)))) * 1e9;
}

// ---- the owner
static int                       gWoken, gMoved;
static uint32_t                  gMovedTo;

static void wake(void * user) {
    (void)user;
    gWoken++;
}

static void moved(void * user, uint32_t frames, double rate) {
    (void)user;
    (void)rate;
    gMoved++;
    gMovedTo = frames;
}

static const tCaptureBridgeHooks kHooks = {NULL, wake, moved};
static const tDeviceInfo         kInfo  = {.id = 7, .name = "Made up", .inputChannels = 2};

static bool open_with(tCaptureBridge * bridge, tCaptureBridgeSettings settings) {
    pthread_mutex_lock(&bridge->configLock);
    capture_bridge_setup(bridge, 48000.0, 128);

    bool opened = capture_bridge_open(bridge, &kInfo, &settings);

    pthread_mutex_unlock(&bridge->configLock);
    return opened;
}

static void close_it(tCaptureBridge * bridge) {
    pthread_mutex_lock(&bridge->configLock);
    capture_bridge_close(bridge);
    pthread_mutex_unlock(&bridge->configLock);
}

// The last second's loudness and its largest step from one sample to the next
static void play(tCaptureBridge * bridge, double seconds, double * rms, double * step) {
    float   left[128], right[128];
    float * out[2]   = {left, right};
    double  hostNext = (double)gNow;
    int     blocks   = (int)(seconds * 375.0);
    double  sum      = 0.0;
    float   last     = 0.0f;

    *step = 0.0;

    for (int b = 0; b < blocks; b++) {
        while (gDevice.open && (gDevice.next <= hostNext)) {
            gNow = (uint64_t)gDevice.next;
            feed();
        }
        gNow = (uint64_t)hostNext;

        double fill = 0.0;

        capture_bridge_block_begin(bridge, 128);
        capture_bridge_observe_burst(bridge, 128);

        if (capture_bridge_render(bridge, out, 128, 1.0f, &fill)) {
            capture_bridge_render_done(bridge);
        }

        if (atomic_load(&bridge->retuneState) == eRetuneRequested) {
            (void)capture_bridge_retune(bridge);
        }

        for (int i = 0; i < 128; i++) {
            if (b >= (blocks - 375)) {
                sum  += (double)left[i] * left[i];
                *step = fmax(*step, fabs((double)left[i] - last));
            }
            CHECK(left[i] == right[i]);
            last = left[i];
        }

        hostNext += 128.0 / 48000.0 * 1e9;
    }

    *rms = sqrt(sum / (375.0 * 128.0));
}

// The host's tone out of the device. calls: how many blocks the host hands over at once; gives back how many were not taken
static int play_out(tCaptureBridge * bridge, double seconds, int calls, double speed) {
    static uint64_t sent;
    float           left[128], right[128];
    double          hostNext = (double)gNow;
    int             cycles = (int)(seconds * 375.0 / calls), refused = 0;

    gHeard       = gHeardStep = 0.0;
    gHeardFrames = 0;

    for (int b = 0; b < cycles; b++) {
        while (gDevice.open && (gDevice.next <= hostNext)) {
            gNow = (uint64_t)gDevice.next;
            feed();
        }
        gNow      = (uint64_t)hostNext;

        for (int c = 0; c < calls; c++) {
            const float * in[2] = {left, right};
            double        fill  = 0.0;

            for (int i = 0; i < 128; i++, sent++) {
                left[i] = right[i] = 0.25f * (float)sin((double)sent * 2.0 * M_PI * 1000.0 / 48000.0);
            }

            capture_bridge_block_begin(bridge, 128);
            capture_bridge_observe_burst(bridge, 128);
            refused += capture_bridge_play(bridge, in, 2, 128, 2.0f, &fill) ? 0 : 1;
            gNow    += 2000;
        }

        if (atomic_load(&bridge->retuneState) == eRetuneRequested) {
            (void)capture_bridge_retune(bridge);
        }
        hostNext += calls * 128.0 / 48000.0 * 1e9 / speed;
    }

    return refused;
}

static double heard(void) {
    return sqrt(gHeard / (double)gHeardFrames);
}

static void playing_tests(double loud, double steep) {
    static tCaptureBridge        bridge;
    const tCaptureBridgeSettings stereo = {.frames = 64, .channels = 2, .plays = true};

    capture_bridge_init(&bridge, &kHooks);
    gDevice.frames = 256;

    // ---- every rate, another clock, and a host that hands over one block or four at a time
    for (int which = 0; which < 6; which++) {
        gDevice.rate = (which % 3 == 0) ? 48000.0 : ((which % 3 == 1) ? 96000.0 : 44100.0);
        gDevice.ppm  = 120.0;
        int    calls   = (which < 3) ? 1 : 4;
        double scale   = 48000.0 / gDevice.rate;

        pthread_mutex_lock(&bridge.configLock);
        capture_bridge_setup(&bridge, 48000.0, (calls == 1) ? 128 : 512);
        CHECK(capture_bridge_open(&bridge, &kInfo, &stereo));
        pthread_mutex_unlock(&bridge.configLock);
        CHECK(play_out(&bridge, 5.0, calls, 1.0) == 0);
        int    resyncs = atomic_load(&bridge.resyncs);

        CHECK(play_out(&bridge, 40.0, calls, 1.0) == 0);
        CHECK((fabs(heard() - loud) < 0.002) && (gHeardStep < (steep * scale * 1.05)) && (gHeardStep > (steep * scale * 0.95)));
        CHECK(atomic_load(&bridge.resyncs) == resyncs);
        close_it(&bridge);
    }

    gDevice.rate = 48000.0;
    gDevice.ppm  = 0.0;

    // ---- a save, which holds configLock, costs no block
    CHECK(play_out(&bridge, 0.1, 1, 1.0) == 37);         // nothing open: the host keeps its sound
    CHECK(open_with(&bridge, stereo));
    CHECK(play_out(&bridge, 3.0, 1, 1.0) == 0);
    pthread_mutex_lock(&bridge.configLock);
    CHECK(play_out(&bridge, 1.0, 1, 1.0) == 0);
    pthread_mutex_unlock(&bridge.configLock);
    CHECK(fabs(heard() - loud) < 0.002);

    // ---- an export nobody announced, 20 times as fast: the host soon has its sound back and keeps it, and then plays on
    int blocks  = (int)(60.0 * 375.0);
    int refused = play_out(&bridge, 60.0, 1, 20.0);

    CHECK((refused > (blocks * 99 / 100)) && (refused < blocks));
    (void)play_out(&bridge, 3.0, 1, 1.0);
    CHECK(play_out(&bridge, 2.0, 1, 1.0) == 0);
    CHECK((fabs(heard() - loud) < 0.002) && (gHeardStep < (steep * 1.05)));

    // ---- the host stops and goes on: one restart, faded in
    gNow        += 500000000ull;

    while (gDevice.next <= (double)gNow) {
        feed();
    }
    int before  = atomic_load(&bridge.resyncs);

    (void)play_out(&bridge, 2.0, 1, 1.0);
    CHECK((atomic_load(&bridge.resyncs) == (before + 1)) && (gHeardStep < (steep * 1.05)));
    close_it(&bridge);

    // ---- a device slow to start is waited for, in silence and with no fault counted; one that never starts is not
    CHECK(open_with(&bridge, stereo));
    gDevice.next = (double)gNow + 2.0e9;
    CHECK(play_out(&bridge, 3.5, 1, 1.0) == 0);
    CHECK(play_out(&bridge, 2.0, 1, 1.0) == 0);
    CHECK((fabs(heard() - loud) < 0.002) && (atomic_load(&bridge.resyncs) == 0) && (gHeardStep < (steep * 1.05)));
    close_it(&bridge);
    CHECK(open_with(&bridge, stereo));
    gDevice.next = (double)gNow + 60.0e9;
    CHECK(play_out(&bridge, 4.5, 1, 1.0) == 0);
    (void)play_out(&bridge, 1.0, 1, 1.0);
    CHECK(play_out(&bridge, 1.0, 1, 1.0) == 375);
    close_it(&bridge);

    // ---- one channel is the two sides together
    CHECK(open_with(&bridge, (tCaptureBridgeSettings){.frames = 64, .channels = 1, .plays = true}));
    (void)play_out(&bridge, 3.0, 1, 1.0);
    (void)play_out(&bridge, 2.0, 1, 1.0);
    CHECK(fabs(heard() - loud) < 0.002);
    close_it(&bridge);
    CHECK((gDevice.frames == 256) && (gDevice.open == 0));
    capture_bridge_free(&bridge);
}

int main(void) {
    static tCaptureBridge one, two;
    double                rms, step;
    const double          loud  = 0.5 / sqrt(2.0);
    const double          steep = 0.5 * 2.0 * M_PI * 1000.0 / 48000.0;      // the tone's own largest step

    // ---- the tone comes through whole, two clocks apart, and the device is put back as it was
    gDevice.frames    = 256;
    gDevice.rate      = 48000.0;
    gDevice.ppm       = 80.0;
    capture_bridge_init(&one, &kHooks);
    CHECK(open_with(&one, (tCaptureBridgeSettings){.frames = 64, .channels = 2}) && (gDevice.frames == 64));
    CHECK(capture_bridge_snapshot_latency(&one) > (128.0 + 64.0));
    play(&one, 40.0, &rms, &step);
    CHECK((fabs(rms - loud) < 0.002) && (step < (steep * 1.05)));
    CHECK((atomic_load(&one.resyncs) == 0) && (atomic_load(&one.ring.underflows) == 0));
    CHECK(fabs(drift_measured_ppm(&one.drift) - 80.0) < 25.0);
    close_it(&one);
    CHECK((gDevice.frames == 256) && (gDevice.open == 0));
    play(&one, 1.0, &rms, &step);
    CHECK(rms == 0.0);

    // ---- one channel feeds both sides, and a device that stops is picked up again
    gDevice.ppm       = 0.0;
    CHECK(open_with(&one, (tCaptureBridgeSettings){.firstChannel = 1, .channels = 1}) && (gDevice.frames == 256));
    play(&one, 3.0, &rms, &step);
    CHECK(fabs(rms - loud) < 0.002);
    gWoken            = 0;
    gDevice.next     += 0.2e9;
    play(&one, 4.0, &rms, &step);
    CHECK((atomic_load(&one.resyncs) == 1) && (gWoken > 0) && (fabs(rms - loud) < 0.002));

    // ---- two on one device: the first is told, and the settings go back with the last
    capture_bridge_init(&two, &kHooks);
    CHECK(open_with(&two, (tCaptureBridgeSettings){.frames = 128, .channels = 2}) && (gMoved == 1) && (gMovedTo == 128));
    close_it(&two);
    CHECK(gDevice.frames == 128);
    close_it(&one);
    CHECK(gDevice.frames == 256);

    // ---- another program has it: its settings stand
    gDevice.foreign   = true;
    CHECK(open_with(&one, (tCaptureBridgeSettings){.frames = 64, .channels = 2}) && atomic_load(&one.deviceShared) && (gDevice.frames == 256));
    close_it(&one);
    gDevice.foreign   = false;

    // ---- a device that will not open or start leaves nothing behind, and can be tried again
    gDevice.refuses   = true;
    CHECK(!open_with(&one, (tCaptureBridgeSettings){.frames = 64, .channels = 2}) && (gDevice.frames == 256) && (one.stream.scratch == NULL));
    gDevice.refuses   = false;
    gDevice.wontStart = true;
    CHECK(!open_with(&one, (tCaptureBridgeSettings){.frames = 64, .channels = 2}) && (one.ring.buffer == NULL) && (one.pullBuffer == NULL));
    gDevice.wontStart = false;
    CHECK(open_with(&one, (tCaptureBridgeSettings){.frames = 64, .channels = 2}));
    play(&one, 3.0, &rms, &step);
    CHECK(fabs(rms - loud) < 0.002);
    close_it(&one);

    playing_tests(loud, steep);
    capture_bridge_free(&one);
    capture_bridge_free(&two);
    printf("captureBridgeTest: %d checks, %d failed\n", gChecks, gFailed);
    return gFailed ? 1 : 0;
}
