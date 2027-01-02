/*
 * GenBridge - bridge any CoreAudio device into a DAW.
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
// Notes: Docs/code-notes/captureBridge.md - "// notes §k" refers there.

#ifndef CAPTURE_BRIDGE_H
#define CAPTURE_BRIDGE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include "device.h"
#include "drift.h"
#include "resampler.h"
#include "ring.h"

// An audio device on its own clock, played into a host on another, or the other way: a host's sound played out of one. notes §1, §39

#define CAPTURE_BRIDGE_CHANNELS    (2)     // what comes out; a single captured channel feeds both

// What a device is opened with
typedef struct {
    uint32_t frames;           // device buffer frames; 0 leaves the device as it is
    double   rate;             // 0 leaves the device as it is
    double   targetMs;         // how much to keep in hand; 0 works it out
    uint32_t firstChannel;     // the caller has checked both against what the device has
    uint32_t channels;         // 1 or 2
    bool     plays;            // notes §39 - the host's sound goes out to the device
} tCaptureBridgeSettings;

typedef struct {
    void * user;
    void (*wake)(void * user);     // there is work for the owner's worker thread; can come from the audio thread

    // Another instance moved this device's buffer size or rate (0: not that one). Reopen, but not from inside the call
    void (*device_moved)(void * user, uint32_t frames, double rate);
} tCaptureBridgeHooks;

// The block-size observation, and where it has got to.
typedef enum {
    eRetuneWatching = 0,
    eRetuneRequested,
    eRetuneSettled,
    eRetuneBlocked
} tRetuneState;

typedef struct {
    tCaptureBridgeHooks hooks;

    // notes §2
    _Atomic double      eventRate;

    // AUDIO THREAD ONLY, and it is the whole state of the block timeline: the wall time at which
    // the frames handed over so far run out. See capture_bridge_block_begin().
    uint64_t nextBlockHostTime;

    // The unmodelled clock, read at the top of the current block, and the model's answer for the
    // same block. Their difference is the frames already handed over inside this callback. AUDIO
    // THREAD ONLY.
    uint64_t blockActualHostTime;
    uint64_t blockHostTimeNow;

    // Whether the current call opened a new audio callback, and what the previous call was, which
    // is how that is decided. AUDIO THREAD ONLY.
    bool                 blockStartsCycle;
    uint64_t             lastCallHostTime;
    uint32_t             lastCallFrames;

    // notes §3
    uint32_t             burstFrames;
    double               burstAhead;          // notes §4 - the furthest past the host's pace in this burst
    double               paceAhead;           // ...and now, as of paceHostTime
    uint64_t             paceHostTime;

    uint32_t             largerFrames;        // notes §42 - a larger burst seen once, and for how many callbacks it counts
    int                  largerCycles;

    // notes §41 - the host's own grid, by its earliest calls, and how far past it this call is; below 0, late
    double               steadyAhead;
    double               callAhead;
    uint64_t             steadyHostTime;
    _Atomic unsigned     resyncsLogged;       // the worker's
    uint32_t             burstBefore;

    _Atomic double       snapHostRate;
    _Atomic double       snapRatio;
    _Atomic double       snapSetpoint;
    _Atomic uint32_t     snapDeviceLatency;

    // The block-size observation, and where it has got to.
    _Atomic tRetuneState retuneState;

    // What the conservative floor would have picked, and whether the setpoint in force came from
    // the user rather than from it. Both are written under configLock on the open path.
    double           recommendedSetpoint;
    bool             manualSetpoint;

    // Phase marks inside one reconfigure, for the lock-hold breakdown. Worker thread only.
    double           gPhaseIdle;
    double           gPhaseProps;
    double           gPhaseOpen;
    _Atomic uint32_t observedMaxFrames;
    uint64_t         observedFrames;
    uint32_t         openDeviceFrames;

    // The host-clock instant of the most recent capture callback. Written by the device thread,
    // read by the audio thread; see capture_bridge_latency_measured() for why occupancy alone is not enough.
    _Atomic uint64_t lastWriteHostTime;
    _Atomic bool     needResync;
    _Atomic double   framesRetryAtMs;         // notes §5 - next look at a buffer the device has not yet taken; 0 = none
    double           framesWaitSinceMs;       // when the current wait began
    uint32_t         framesWaitFor;           // the size being waited for
    AudioObjectID    framesWaitDevice;        // on this device

    // The device this bridge holds in the host-wide record of shared devices (notes §6); 0 = none.
    // What to hand back on close lives in that record, not here: it is the device's, not ours.
    AudioObjectID sharedDevice;
    AudioObjectID keptDevice;       // closed for a reopening, its settings not handed back yet
    _Atomic int   resyncs;          // how often the ring had to be snapped back; 0 is healthy

    // Written by the worker under configLock, read by the CoreAudio IO thread (capture_callback,
    // which takes no lock and must not) and by the audio thread's pre-trylock parameter pass. Three
    // threads, so it cannot be a plain int whatever the practical consequence of a torn read is.
    _Atomic uint32_t captureChannels;
    float *          widen;

    // Set by the owner around a close and reopen of one device, so its settings are not handed back in between. Worker only.
    AudioObjectID    keepSettingsFor;

    pthread_mutex_t  configLock;       // held by the worker while swapping devices, and by whoever reads the settings
    pthread_mutex_t  renderLock;       // notes §40 - only around the swap itself, inside configLock; trylocked in process()
    double           openUnlockedMs;   // notes §7 - how long the last open ran with configLock released

    tRing            ring;
    tResampler       resampler;
    tDrift           drift;
    double           hostRate;
    _Atomic uint32_t hostMaxFrames;
    double           nominalRatio;
    double           setpointFrames;
    uint32_t         deviceLatency;
    uint32_t         pullCapacity;
    float *          pullBuffer;
    float *          interleaved;
    _Atomic bool     running;
    bool             primed;

    // notes §39 - playing out. plays is written only while nothing runs
    bool             plays;
    uint32_t         widenFrames;             // what widen holds
    uint32_t         fadeLeft;                // the device's thread: frames of the fade-in still to go
    double           passLeft;                // the audio thread's: frames to hand back before trying the device again
    uint64_t         passFrom;
    _Atomic uint64_t pulledAt;                // when the device last asked for sound; 0 until it has
    uint64_t         openedAt;
    double           openDeviceRate;
    double           rateMovedAtMs;
    _Atomic bool     deviceShared;            // something outside this program had it running first, so its settings stand
    tDeviceStream    stream;
} tCaptureBridge;

void capture_bridge_init(tCaptureBridge * self, const tCaptureBridgeHooks * hooks);
void capture_bridge_free(tCaptureBridge * self);

// configLock held for these three. Open lets it go while the device starts, so only one thread may open or close at a time
void capture_bridge_setup(tCaptureBridge * self, double sampleRate, uint32_t maxBlockFrames);
bool capture_bridge_open(tCaptureBridge * self, const tDeviceInfo * info, const tCaptureBridgeSettings * chosen);
void capture_bridge_close(tCaptureBridge * self);

// The worker's, when woken or when framesRetryAtMs falls due
bool capture_bridge_frames_arrived(tCaptureBridge * self); // true: open it again
bool capture_bridge_retune(tCaptureBridge * self);         // when retuneState is eRetuneRequested; true: the latency moved
bool capture_bridge_rate_moved(tCaptureBridge * self);     // the worker's: true once, when the open device's rate was changed by something else
void capture_bridge_log_resyncs(tCaptureBridge * self);

// The audio thread's, in this order for each block
uint64_t capture_bridge_block_begin(tCaptureBridge * self, int32_t frames);
void capture_bridge_observe_burst(tCaptureBridge * self, int32_t frames);
bool capture_bridge_render(tCaptureBridge * self, float ** out, int32_t frames, float gain, double * fillFrames);
void capture_bridge_render_done(tCaptureBridge * self);            // only after a true

// In place of render, for a bridge opened with plays. False: nothing took it, so the host should have it. notes §39
bool capture_bridge_play(tCaptureBridge * self, const float *const * in, uint32_t inChannels, int32_t frames, float gain, double * fillFrames);
void capture_bridge_restart_timeline(tCaptureBridge * self);

// Latency in the host's frames
double capture_bridge_latency(tCaptureBridge * self);              // configLock held
double capture_bridge_snapshot_latency(tCaptureBridge * self);     // any thread
double capture_bridge_filter_frames(tCaptureBridge * self);        // the resampler's share, in the device's frames
double capture_bridge_latency_for_fill(tCaptureBridge * self, double fillFrames);
double capture_bridge_latency_measured(tCaptureBridge * self, double fillFrames, uint64_t at);

double capture_bridge_callback_lead(tCaptureBridge * self);
double capture_bridge_frames_between(tCaptureBridge * self, uint64_t from, uint64_t to);
uint64_t capture_bridge_host_time(tCaptureBridge * self, uint64_t blockHostTime, int32_t sampleOffset);
double capture_bridge_now_ms(void);

#ifdef __cplusplus
}
#endif

#endif // CAPTURE_BRIDGE_H
