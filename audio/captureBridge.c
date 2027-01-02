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

#include <CoreAudio/HostTime.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "captureBridge.h"
#include "synthlibLog.h"

// notes §1

// notes §8
#define AUTO_MARGIN       (1.25)

// notes §43 - for callbacks that are late, in time and not in frames: the same at every rate
#define SAFETY_MS         (1.5)
#define PLAY_SAFETY_MS    (2.5)

// How long to watch the host's real block size before trusting it, and how much has to be on the
// table before disturbing the host's delay compensation to claim it.
#define SETTLE_SECONDS     (2.0)
#define RETUNE_MIN_GAIN    (64.0)     // frames

// notes §4 - how fast the host's pace may wander, as a share of the time passed, and how many
// callbacks off it counts as a stop
#define PACE_FOLLOW           (0.004)
#define PACE_RESTART          (8.0)

// notes §41 - how fast the host's grid may be found later than it was: more than two clocks differ by
#define STEADY_FOLLOW         (0.0002)

#define PLAY_START_SECONDS    (5.0)     // notes §39 - how long a device is given to start
#define PLAY_FADE             (128)     // notes §39 - frames the sound comes in over

#define LARGER_WITHIN         (4)       // notes §42 - callbacks

#define RATE_SETTLE_MS        (1000.0)  // notes §44
#define RATE_MOVED_MS         (5000.0)  // notes §44 - so two programs wanting different rates do not fight over it
#define FRAMES_POLL_MS        (1000.0)  // how often the device's size is looked at while waiting
#define FRAMES_WAIT_MS        (15000.0) // how long a device is given: the Analog Keys takes almost 10 s

// notes §6 - A DEVICE'S RATE AND BUFFER SIZE ARE THE DEVICE'S, shared by every instance in this program
#define SHARED_DEVICES        (16)
#define SHARED_HOLDERS        (16)

typedef struct {
    AudioObjectID    id;                        // 0 = a free entry
    bool             foreign;                   // running for something other than us at first open
    uint32_t         originalFrames;            // what to hand back when the last of us closes; 0 = untouched
    double           originalRate;
    double           restoredRate;              // notes §44 - handed back at restoredAtMs, and perhaps not there yet
    double           restoredAtMs;
    tCaptureBridge * holders[SHARED_HOLDERS];
    int              holderCount;
} tSharedDevice;

static tSharedDevice   gShared[SHARED_DEVICES];
static pthread_mutex_t gSharedLock = PTHREAD_MUTEX_INITIALIZER;

void capture_bridge_init(tCaptureBridge * self, const tCaptureBridgeHooks * hooks) {
    memset(self, 0, sizeof(*self));
    self->hooks            = *hooks;
    atomic_store(&self->snapRatio, 1.0);
    atomic_store(&self->retuneState, eRetuneSettled);
    atomic_store(&self->needResync, true);
    atomic_store(&self->captureChannels, CAPTURE_BRIDGE_CHANNELS);
    self->blockStartsCycle = true;
    self->hostMaxFrames    = 1024;
    self->nominalRatio     = 1.0;                        // a divisor, so never zero
    pthread_mutex_init(&self->configLock, NULL);
    pthread_mutex_init(&self->renderLock, NULL);
}

// Closed first
void capture_bridge_free(tCaptureBridge * self) {
    pthread_mutex_destroy(&self->renderLock);
    pthread_mutex_destroy(&self->configLock);
}

// configLock held
void capture_bridge_setup(tCaptureBridge * self, double sampleRate, uint32_t maxBlockFrames) {
    self->hostRate      = sampleRate;
    atomic_store(&self->eventRate, sampleRate);

    // notes §9
    if ((self->hostMaxFrames != 0) && (maxBlockFrames != self->hostMaxFrames)) {
        self->observedMaxFrames = 0;
        self->observedFrames    = 0;
        atomic_store(&self->retuneState, eRetuneWatching);
    }
    self->hostMaxFrames = maxBlockFrames;
}

// notes §10
static void publish_snapshot(tCaptureBridge * self) {
    atomic_store(&self->snapHostRate, self->hostRate);
    atomic_store(&self->snapRatio, self->nominalRatio);
    atomic_store(&self->snapSetpoint, self->setpointFrames);
    atomic_store(&self->snapDeviceLatency, self->deviceLatency);
}

// The filter's delay is in the frames that go into it: the device's when capturing, the host's when playing
double capture_bridge_filter_frames(tCaptureBridge * self) {
    double ratio = atomic_load(&self->snapRatio);

    return resampler_latency_frames() * ((self->plays && (ratio > 0.0)) ? ratio : 1.0);
}

// The snapshot's version of capture_bridge_latency(self). Safe from any thread; never touches a
// field the worker can be rewriting.
double capture_bridge_snapshot_latency(tCaptureBridge * self) {
    // notes §11
    double ratio = atomic_load(&self->snapRatio);

    if (ratio <= 0.0) {
        return 0.0;    // mid-swap, or nothing open: no latency to report rather than inf
    }
    // Before a block has run there is nothing measured yet, so the setpoint is the estimate.
    return (atomic_load(&self->snapSetpoint) + capture_bridge_filter_frames(self) + (double)atomic_load(&self->snapDeviceLatency))
           / ratio;
}

// The pipeline's delay for a given ring occupancy. A sample read out of a ring holding `fill`
// frames entered it `fill` frames ago, so the occupancy IS the delay - the rest is what the
// resampler and the device's own converters add.
double capture_bridge_latency_for_fill(tCaptureBridge * self, double fillFrames) {
    double inputFrames = fillFrames + capture_bridge_filter_frames(self) + (double)self->deviceLatency;

    if (self->nominalRatio <= 0.0) {
        return 0.0;
    }
    // Reported in the HOST's frames, and the ring is measured in the device's.
    return inputFrames / self->nominalRatio;
}

double capture_bridge_latency(tCaptureBridge * self) {
    return capture_bridge_latency_for_fill(self, self->setpointFrames);
}

// notes §12
double capture_bridge_latency_measured(tCaptureBridge * self, double fillFrames, uint64_t at) {
    if (self->nominalRatio <= 0.0) {
        return 0.0;
    }
    double buffered   = (double)self->deviceLatency - (double)self->openDeviceFrames;

    if (buffered < 0.0) {
        buffered = 0.0;
    }
    double inRing     = fillFrames + buffered + resampler_latency_frames();

    // notes §13
    double sinceWrite = capture_bridge_frames_between(self, atomic_load(&self->lastWriteHostTime), at);
    double sanest     = ((double)self->openDeviceFrames * 4.0) / self->nominalRatio;

    if ((atomic_load(&self->lastWriteHostTime) == 0) || (sinceWrite > sanest)) {
        sinceWrite = 0.0;
    }
    return sinceWrite + (inRing / self->nominalRatio);
}

static double minimum_setpoint_for(tCaptureBridge * self, uint32_t hostFrames, uint32_t deviceFrames) {
    return ((double)hostFrames * self->nominalRatio)
           + (double)deviceFrames
           + ((self->plays ? PLAY_SAFETY_MS : SAFETY_MS) / 1000.0 * self->nominalRatio * self->hostRate);
}

// With the open device's own buffer
static double minimum_setpoint_for_host(tCaptureBridge * self, uint32_t hostFrames) {
    return minimum_setpoint_for(self, hostFrames, self->openDeviceFrames);
}

// notes §14
uint64_t capture_bridge_block_begin(tCaptureBridge * self, int32_t frames) {
    uint64_t now     = AudioGetCurrentHostTime();

    // notes §15
    self->blockActualHostTime = now;
    uint64_t start   = now;
    double   rate    = atomic_load(&self->eventRate);

    // notes §16
    double   gap     = capture_bridge_frames_between(self, self->lastCallHostTime, now);

    self->blockStartsCycle    = (self->lastCallHostTime == 0) || (gap > ((double)self->lastCallFrames * 0.5));
    self->lastCallHostTime    = now;
    self->lastCallFrames      = (uint32_t)frames;

    // notes §17
    if (self->nextBlockHostTime > now) {
        start = self->nextBlockHostTime;
    }
    // notes §18
    double   cycle   = (double)self->hostMaxFrames * 8.0;

    if ((double)self->observedMaxFrames * 2.0 > cycle) {
        cycle = (double)self->observedMaxFrames * 2.0;
    }

    if (cycle < 4096.0) {
        cycle = 4096.0;
    }

    if (rate > 0.0) {
        uint64_t ceiling = now + AudioConvertNanosToHostTime(
            (uint64_t)((cycle / rate) * 1.0e9));

        if (start > ceiling) {
            start = now;
        }
    }
    // notes §19
    double   advance = (double)frames;

    if (rate > 0.0) {
        double ahead = capture_bridge_frames_between(self, now, start);
        double allow = (self->observedMaxFrames > 0) ? (double)self->observedMaxFrames : (double)self->hostMaxFrames;

        if (ahead > allow) {
            double shave = (ahead - allow);
            double most  = advance * 0.02;

            advance -= (shave > most) ? most : shave;
        }
    }
    self->nextBlockHostTime = (rate > 0.0)
                        ? start + AudioConvertNanosToHostTime(
        (uint64_t)((advance / rate) * 1.0e9))
                        : 0;

    self->blockHostTimeNow  = start;

    return start;
}

void capture_bridge_restart_timeline(tCaptureBridge * self) {
    self->nextBlockHostTime = 0;
}

// HOW FAR INTO A CALLBACK AN AVERAGE BLOCK SITS. A host that hands over one block per callback
// has none of this; one that delivers 512 in four 128s has a block starting 0, 128, 256 or 384
// frames in, averaging 192. Audio thread only, and both figures it reads are audio-thread state.
double capture_bridge_callback_lead(tCaptureBridge * self) {
    double burst = (double)self->observedMaxFrames;
    double call  = (double)self->lastCallFrames;

    return (burst > call) ? ((burst - call) / 2.0) : 0.0;
}

// How many of the host's frames separate two host-clock instants. 0 if they are the wrong way
// round, which is what a caller wants everywhere it is used here.
double capture_bridge_frames_between(tCaptureBridge * self, uint64_t from, uint64_t to) {
    double rate = atomic_load(&self->eventRate);

    if ((to <= from) || (rate <= 0.0)) {
        return 0.0;
    }
    return ((double)AudioConvertHostTimeToNanos(to - from) / 1.0e9) * rate;
}

// WHERE AN EVENT BELONGS IN WALL TIME, from where it belongs in the block. Offset 0 is the top
// of this block, which is now; anything later is that many frames into the future and CoreMIDI
// will hold it until then.
uint64_t capture_bridge_host_time(tCaptureBridge * self, uint64_t blockHostTime, int32_t sampleOffset) {
    double rate  = atomic_load(&self->eventRate);

    if ((sampleOffset <= 0) || (rate <= 0.0)) {
        return blockHostTime;
    }
    double nanos = ((double)sampleOffset / rate) * 1.0e9;

    return blockHostTime + AudioConvertNanosToHostTime((uint64_t)nanos);
}

// notes §4 - how far past the host's own steady pace this call asks for audio, in frames
static double frames_ahead(tCaptureBridge * self, int32_t frames) {
    double usual   = (double)((self->observedMaxFrames > 0) ? self->observedMaxFrames : self->hostMaxFrames);
    double elapsed = capture_bridge_frames_between(self, self->paceHostTime, self->blockActualHostTime);
    double before  = self->paceAhead - elapsed;      // below 0: a late one
    double follow  = elapsed * PACE_FOLLOW;

    if ((self->paceHostTime == 0) || (fabs(before) > (usual * PACE_RESTART))) {
        before = 0.0;                                // a start, or a stop in between
    } else {
        before = (before < 0.0) ? fmin(before + follow, 0.0) : fmax(before - follow, 0.0);
    }
    self->paceHostTime = self->blockActualHostTime;
    self->paceAhead    = before + (double)frames;

    return self->paceAhead;
}

// notes §41
static void observe_lateness(tCaptureBridge * self, int32_t frames) {
    double usual   = (double)((self->observedMaxFrames > 0) ? self->observedMaxFrames : self->hostMaxFrames);
    double elapsed = capture_bridge_frames_between(self, self->steadyHostTime, self->blockActualHostTime);
    double ahead   = self->steadyAhead - elapsed;

    if ((self->steadyHostTime == 0) || (fabs(ahead) > usual) || (self->blockStartsCycle && (ahead > 0.0))) {
        ahead = 0.0;                                 // a start, a gap, or the earliest yet
    } else if (ahead < 0.0) {
        ahead = fmin(ahead + (elapsed * STEADY_FOLLOW), 0.0);
    }
    self->callAhead      = ahead;
    self->steadyAhead    = ahead + (double)frames;
    self->steadyHostTime = self->blockActualHostTime;
}

// notes §20
void capture_bridge_observe_burst(tCaptureBridge * self, int32_t frames) {
    observe_lateness(self, frames);

    double ahead = frames_ahead(self, frames);

    // notes §21
    self->burstBefore = self->blockStartsCycle ? 0 : self->burstFrames;

    if ((self->observedMaxFrames > 0) && (self->burstBefore > self->observedMaxFrames)) {
        self->burstBefore = self->observedMaxFrames;
    }

    if (self->blockStartsCycle) {
        // notes §22, §4
        uint32_t ceiling = (self->hostMaxFrames > 0) ? (self->hostMaxFrames * 4) : 8192;

        uint32_t needed  = (uint32_t)fmin((double)self->burstFrames, ceil(fmax(self->burstAhead, 0.0)));

        // notes §42 - a host that hands over more does so again at once; one early call does not
        if ((needed > self->observedMaxFrames) && (needed <= ceiling)) {
            if ((self->observedMaxFrames == 0) || (self->largerCycles > 0)) {
                self->observedMaxFrames = (self->largerCycles > 0) ? (uint32_t)fmin(needed, self->largerFrames) : needed;
                self->largerCycles      = 0;
            } else {
                self->largerFrames = needed;
                self->largerCycles = LARGER_WITHIN;
            }
        } else if (self->largerCycles > 0) {
            self->largerCycles--;
        }
        self->burstFrames = (uint32_t)frames;
        self->burstAhead  = ahead;
    } else {
        self->burstFrames += (uint32_t)frames;
        self->burstAhead   = fmax(self->burstAhead, ahead);
    }
}

static void observe_block(tCaptureBridge * self, int32_t frames) {
    // notes §23
    if (self->running && (self->observedMaxFrames > 0) && (self->retuneState != eRetuneRequested)) {
        double needed = minimum_setpoint_for_host(self, self->observedMaxFrames) * AUTO_MARGIN;

        if (needed > (self->setpointFrames + RETUNE_MIN_GAIN)) {
            self->retuneState = eRetuneRequested;
            self->hooks.wake(self->hooks.user);
            return;
        }
    }

    if (self->retuneState != eRetuneWatching) {
        return;
    }
    self->observedFrames += (uint64_t)frames;

    if ((double)self->observedFrames < (SETTLE_SECONDS * self->hostRate)) {
        return;
    }
    double candidate = minimum_setpoint_for_host(self, self->observedMaxFrames) * AUTO_MARGIN;

    // Nothing to gain if the host is using what it declared.
    if (self->observedMaxFrames >= self->hostMaxFrames) {
        self->retuneState = eRetuneSettled;
        return;
    }

    if ((self->setpointFrames - candidate) >= RETUNE_MIN_GAIN) {
        self->retuneState = eRetuneRequested;
        self->hooks.wake(self->hooks.user);
    } else {
        self->retuneState = eRetuneSettled;
    }
}

static void silence(float ** out, int32_t frames) {
    for (int c = 0; c < CAPTURE_BRIDGE_CHANNELS; c++) {
        memset(out[c], 0, (size_t)frames * sizeof(float));
    }
}

// notes §24
static void capture_callback(void * user, const float * input, float * output, uint32_t frames) {
    (void)output;

    tCaptureBridge * self   = (tCaptureBridge *)user;
    const float *    source = input;

    if (self->captureChannels == 1) {
        for (uint32_t i = 0; i < frames; i++) {
            self->widen[(i * 2) + 0] = input[i];
            self->widen[(i * 2) + 1] = input[i];
        }

        source = self->widen;
    }
    // WHEN THE NEWEST FRAME IN THE RING GOT HERE. Without it the ring's occupancy cannot be
    // turned into an age: see capture_bridge_latency_measured(self).
    atomic_store(&self->lastWriteHostTime, AudioGetCurrentHostTime());

    if (!ring_write(&self->ring, source, frames)) {
        atomic_store(&self->needResync, true);
    }
}

// notes §39 - the device's thread, playing the host's sound. The ring is in the host's frames, the setpoint in the device's
static void play_callback(void * user, const float * input, float * output, uint32_t frames) {
    (void)input;

    tCaptureBridge * self     = (tCaptureBridge *)user;
    uint32_t         channels = self->captureChannels;

    memset(output, 0, (size_t)frames * channels * sizeof(float));

    if (!self->running || (frames > self->widenFrames)) {
        return;
    }
    atomic_store(&self->pulledAt, AudioGetCurrentHostTime());

    double           perFrame = 1.0 / self->nominalRatio;
    double           setpoint = atomic_load(&self->snapSetpoint) * perFrame;

    if (atomic_load(&self->needResync)) {
        if (ring_fill(&self->ring) < (uint64_t)setpoint) {
            return;
        }
        ring_resync(&self->ring, (uint32_t)setpoint);
        resampler_reset(&self->resampler);
        drift_reset(&self->drift);
        drift_set_setpoint(&self->drift, setpoint);
        atomic_store(&self->needResync, false);
        self->fadeLeft = PLAY_FADE;

        if (self->primed) {
            atomic_fetch_add(&self->resyncs, 1);
            self->hooks.wake(self->hooks.user);
        }
        self->primed   = true;
    }
    double           ratio    = perFrame * (1.0 + drift_update(&self->drift, (double)ring_fill(&self->ring), (double)frames / self->openDeviceRate));
    uint32_t         needed   = resampler_needed(&self->resampler, frames, ratio);

    needed = (needed > self->pullCapacity) ? self->pullCapacity : needed;

    if (needed > 0) {
        if (!ring_read(&self->ring, self->pullBuffer, needed)) {
            atomic_store(&self->needResync, true);
        }
        resampler_push(&self->resampler, self->pullBuffer, needed);
    }
    resampler_process(&self->resampler, self->widen, frames, ratio);

    for (uint32_t i = 0; (i < frames) && (self->fadeLeft > 0); i++, self->fadeLeft--) {
        float level = 1.0f - ((float)self->fadeLeft / (float)PLAY_FADE);

        self->widen[(i * 2) + 0] *= level;
        self->widen[(i * 2) + 1] *= level;
    }

    if (channels == 2) {
        memcpy(output, self->widen, (size_t)frames * 2 * sizeof(float));
        return;
    }

    for (uint32_t i = 0; i < frames; i++) {
        output[i] = 0.5f * (self->widen[i * 2] + self->widen[(i * 2) + 1]);
    }
}

double capture_bridge_now_ms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ((double)ts.tv_sec * 1000.0) + ((double)ts.tv_nsec / 1.0e6);
}

// gSharedLock held.
static tSharedDevice * shared_find(AudioObjectID id, bool add) {
    tSharedDevice * free = NULL;

    for (int i = 0; i < SHARED_DEVICES; i++) {
        if (gShared[i].id == id) {
            return &gShared[i];
        }

        if ((free == NULL) && ((gShared[i].id == 0) || ((gShared[i].holderCount == 0) && (gShared[i].restoredRate > 0.0)))) {
            free = &gShared[i];
        }
    }

    if (!add || (free == NULL)) {
        return NULL;
    }
    memset(free, 0, sizeof(*free));
    free->id = id;
    return free;
}

static bool shared_held_by_another(tCaptureBridge * self, AudioObjectID id) {
    bool                  found  = false;

    pthread_mutex_lock(&gSharedLock);

    const tSharedDevice * shared = shared_find(id, false);

    for (int i = 0; (shared != NULL) && (i < shared->holderCount); i++) {
        found = found || ((shared->holders[i] != self) && atomic_load(&shared->holders[i]->running));
    }

    pthread_mutex_unlock(&gSharedLock);

    return found;
}

// Tell every other instance on this device that its rate or buffer moved, so each reopens on it. gSharedLock held.
static void shared_tell_others(tSharedDevice * shared, tCaptureBridge * self, uint32_t frames, double rate) {
    for (int i = 0; i < shared->holderCount; i++) {
        tCaptureBridge * other = shared->holders[i];

        if (other == self) {
            continue;
        }
        other->hooks.device_moved(other->hooks.user, frames, rate);
    }

    if (shared->holderCount > 1) {
        synthlib_log_line("shared device: told %d other instance(s) it is now %u frames%s", shared->holderCount - 1,
                          frames, (rate > 0.0) ? " and a new rate" : "");
    }
}

// The close half: the device's settings go back only when the last instance holding it lets go.
static void shared_release(tCaptureBridge * self) {
    AudioObjectID   id     = (self->sharedDevice != 0) ? self->sharedDevice : self->keptDevice;

    self->keptDevice = 0;

    if ((id == 0) || ((self->sharedDevice == 0) && (id == self->keepSettingsFor))) {
        self->keptDevice = id;
        return;
    }
    pthread_mutex_lock(&gSharedLock);

    tSharedDevice * shared = shared_find(id, false);

    if (shared != NULL) {
        for (int i = 0; i < shared->holderCount; i++) {
            if (shared->holders[i] == self) {
                shared->holders[i] = shared->holders[--shared->holderCount];
                break;
            }
        }

        if (shared->holderCount > 0) {
            synthlib_log_line("shared device: %d other instance(s) still use it - its settings stay",
                              shared->holderCount);
        } else if (shared->id == self->keepSettingsFor) {
            self->keptDevice = id;      // handed back by a later close, if it is never reopened
            // notes §25 - about to reopen it; handing the old size back would only be set straight back
            synthlib_log_line("reopening the same device - leaving its buffer alone rather than restoring "
                              "%u frames and setting it straight back", shared->originalFrames);
        } else {
            if (shared->originalFrames > 0) {
                device_set_buffer_frames(shared->id, shared->originalFrames);
            }

            if (shared->originalRate > 0.0) {
                device_set_sample_rate(shared->id, shared->originalRate);
            }

            if ((shared->originalFrames > 0) || (shared->originalRate > 0.0)) {
                synthlib_log_line("restored device settings: %u frames, %.0f Hz", shared->originalFrames,
                                  shared->originalRate);
            }
            double rate = shared->originalRate;

            memset(shared, 0, sizeof(*shared));

            if (rate > 0.0) {
                shared->id           = id;
                shared->restoredRate = rate;
                shared->restoredAtMs = capture_bridge_now_ms();
            }
        }
    }
    pthread_mutex_unlock(&gSharedLock);
    self->sharedDevice = 0;
}

static void free_buffers(tCaptureBridge * self) {
    free(self->pullBuffer);
    free(self->interleaved);
    free(self->widen);
    self->pullBuffer  = NULL;
    self->interleaved = NULL;
    self->widen       = NULL;
}

// configLock is held at the call and at the return, and let go in between - notes §7
bool capture_bridge_open(tCaptureBridge * self, const tDeviceInfo * info, const tCaptureBridgeSettings * chosen) {
    // notes §7 - THE SLOW HALF WITHOUT THE LOCK. Everything from here to the device running reads only
    // this copy of the settings and the bridge's own capture fields, which process() does not touch while
    // running is false (it was closed under the lock just before) - so the host's thread, which takes this
    // lock for getState() and the rest, no longer waits the second and a half Overbridge takes to start.
    tCaptureBridgeSettings   copy       = *chosen;
    tCaptureBridgeSettings * settings   = &copy;
    double                   unlockedAt = capture_bridge_now_ms();

    self->captureChannels = settings->channels;
    self->plays           = settings->plays;

    pthread_mutex_unlock(&self->configLock);

    // notes §26
    device_wait_until_idle(info->id, 120);

    self->gPhaseIdle      = capture_bridge_now_ms();

    // notes §6 - only something outside this program stops us setting the device; another instance shares it
    pthread_mutex_lock(&gSharedLock);

    tSharedDevice *          shared     = shared_find(info->id, true);
    bool                     deviceIsShared;
    uint32_t                 setFrames  = 0;
    double                   setRate    = 0.0;

    if (shared != NULL) {
        // notes §44
        while (  (shared->restoredRate > 0.0) && (device_sample_rate(info->id) != shared->restoredRate)
              && ((capture_bridge_now_ms() - shared->restoredAtMs) < RATE_SETTLE_MS)) {
            usleep(10000);
        }
        shared->restoredRate = 0.0;

        if (shared->holderCount == 0) {
            shared->foreign = device_is_running_somewhere(info->id);
        }

        if (shared->holderCount < SHARED_HOLDERS) {
            shared->holders[shared->holderCount++] = self;
            self->sharedDevice                     = info->id;
            self->keptDevice                       = 0;
        }
        deviceIsShared       = shared->foreign;
    } else {
        deviceIsShared = device_is_running_somewhere(info->id);     // the record is full: the old rule
    }

    if (deviceIsShared && ((settings->rate > 0.0) || (settings->frames > 0))) {
        synthlib_log_line("device '%s' is already running for another client - leaving its rate and"
                          " buffer size alone (asked for %.0f Hz, %u frames). Its buffer is whatever that"
                          " client set, and the ring and reported latency follow it",
                          info->name, settings->rate, settings->frames);
    }
    atomic_store(&self->deviceShared, deviceIsShared);

    self->gPhaseProps = capture_bridge_now_ms();

    // Rate before buffer size: changing the nominal rate can reset the buffer size on some
    // devices, so doing it the other way round silently loses the buffer setting.
    if (!deviceIsShared && (settings->rate > 0.0)) {
        // WHAT IT WAS, so the last instance to close it can hand the device back as it was found.
        // Recorded only when we are actually about to change it - and only the first time, since a
        // second instance would otherwise record the first one's setting as the original.
        double was = device_sample_rate(info->id);

        if (was != settings->rate) {
            if ((shared != NULL) && (shared->originalRate <= 0.0)) {
                shared->originalRate = was;
            }
            device_set_sample_rate_and_wait(info->id, settings->rate);
            setRate = settings->rate;
        }
    }

    if (!deviceIsShared && (settings->frames > 0)) {
        uint32_t lowest  = 0;
        uint32_t highest = 0;
        uint32_t wanted  = settings->frames;

        // CLAMPED TO WHAT THE DEVICE ALLOWS. Asking a USB interface for 16 frames is simply
        // refused, and a refusal looks exactly like a device that changed its mind on its own -
        // so ask what it can do and say what happened.
        if (device_buffer_frame_range(info->id, &lowest, &highest)) {
            if (wanted < lowest) {
                synthlib_log_line("device '%s' will not go below %u frames; %u requested",
                                  info->name, lowest, settings->frames);
                wanted = lowest;
            } else if ((highest > 0) && (wanted > highest)) {
                wanted = highest;
            }
        }
        uint32_t was     = device_buffer_frames(info->id);

        // notes §27
        if ((was != wanted) && device_set_buffer_frames(info->id, wanted)) {
            if ((shared != NULL) && (shared->originalFrames == 0)) {
                shared->originalFrames = was;
            }
            setFrames = wanted;
        }
    }

    if ((shared != NULL) && ((setFrames > 0) || (setRate > 0.0))) {
        shared_tell_others(shared, self, setFrames, setRate);
    }
    pthread_mutex_unlock(&gSharedLock);

    double   deviceRate   = device_sample_rate(info->id);

    if ((deviceRate <= 0.0) || (self->hostRate <= 0.0)) {
        goto failed_unlocked;
    }
    uint32_t deviceFrames = device_buffer_frames(info->id);

    // notes §28
    if ((settings->frames > 0) && (deviceFrames != settings->frames)) {
        uint32_t canDo   = 0;
        uint32_t canDoTo = 0;
        bool     ranged  = device_buffer_frame_range(info->id, &canDo, &canDoTo);

        // notes §29
        bool     inRange = ranged && (settings->frames >= canDo)
                           && ((canDoTo == 0) || (settings->frames <= canDoTo));

        // notes §30
        bool     held    = shared_held_by_another(self, info->id);

        synthlib_log_line("asked %s for %u frames and it gave %u - %s. Its range is %u..%u. The ring and "
                          "the reported latency follow the %u, which is why they look large against the "
                          "setting on the panel",
                          info->name, settings->frames, deviceFrames,
                          held
                 ? "ANOTHER INSTANCE IN THIS HOST ALREADY HAS THIS DEVICE OPEN, and the buffer "
                          "belongs to whoever opened it first - set them both the same, or point them "
                          "at different devices"
                 : (inRange ? "the size is one it says it supports, so something outside this "
                    "host already has the device open and the buffer belongs to whoever opened "
                    "it first"
                    : "outside what its driver will do"),
                          ranged ? canDo : 0, ranged ? canDoTo : 0, deviceFrames);

        // notes §5 - a size the device supports, and not held by one of us: it may simply be slow to
        // change (the Analog Keys takes almost 10 s). Watch for it rather than ask again.
        if (inRange && !held) {
            if (  (self->framesWaitDevice != info->id) || (self->framesWaitFor != settings->frames)
               || (atomic_load(&self->framesRetryAtMs) <= 0.0)) {
                self->framesWaitDevice  = info->id;
                self->framesWaitFor     = settings->frames;
                self->framesWaitSinceMs = capture_bridge_now_ms();
            }
            atomic_store(&self->framesRetryAtMs, capture_bridge_now_ms() + FRAMES_POLL_MS);
            synthlib_log_line("watching %s for up to %.0f s to take %u frames", info->name,
                              FRAMES_WAIT_MS / 1000.0, settings->frames);
        } else {
            atomic_store(&self->framesRetryAtMs, 0.0);
        }
    } else {
        atomic_store(&self->framesRetryAtMs, 0.0);
    }
    self->nominalRatio        = deviceRate / self->hostRate;
    self->deviceLatency       = device_latency_frames(info->id, !self->plays);
    self->manualSetpoint      = (settings->targetMs > 0.0);
    self->setpointFrames      = self->manualSetpoint
                     ? ((settings->targetMs / 1000.0) * deviceRate)
                     : 0.0;

    // notes §31
    bool         trustObserved       = (atomic_load(&self->retuneState) != eRetuneWatching) && (self->observedMaxFrames > 0);

    uint32_t     effectiveHostFrames = trustObserved
                                   ? self->observedMaxFrames
                                   : ((self->observedMaxFrames > self->hostMaxFrames) ? self->observedMaxFrames
                                      : self->hostMaxFrames);
    double       minimum             = minimum_setpoint_for(self, effectiveHostFrames, deviceFrames);

    // notes §32
    self->recommendedSetpoint = minimum * AUTO_MARGIN;

    if (self->setpointFrames <= 0.0) {
        self->setpointFrames = self->recommendedSetpoint;           // auto
    } else if (self->setpointFrames < minimum) {
        synthlib_log_line("setpoint %.0f is below the %.0f frame floor (recommended %.0f) — honouring it;"
                          " watch the underrun count", self->setpointFrames, minimum, self->recommendedSetpoint);
    }
    synthlib_log_line("open %s rate %.0f frames %u ratio %.6f floor %.0f setpoint %.0f devlat %u"
                      " -> reported latency %u",
                      info->name, deviceRate, deviceFrames, self->nominalRatio, minimum, self->setpointFrames,
                      self->deviceLatency,
                      (unsigned)((self->setpointFrames + resampler_latency_frames() + (double)self->deviceLatency)
                                 / self->nominalRatio));

    // What goes through the ring and the resampler is on the clock of whoever fills the ring
    double       inRate              = self->plays ? self->hostRate : deviceRate;
    double       inPerOut            = self->plays ? (self->hostRate / deviceRate) : self->nominalRatio;
    uint32_t     callbackMost        = deviceFrames * 4;
    uint32_t     outMost             = self->plays ? callbackMost : self->hostMaxFrames;

    uint32_t     ringFrames          = (uint32_t)(self->setpointFrames * 8.0)
                                       + (4 * (deviceFrames + self->hostMaxFrames));

    if (!ring_init(&self->ring, ringFrames, CAPTURE_BRIDGE_CHANNELS)) {
        goto failed_unlocked;
    }

    if (!resampler_init(&self->resampler, CAPTURE_BRIDGE_CHANNELS, inPerOut, outMost)) {
        goto failed_unlocked;
    }
    self->pullCapacity     = (uint32_t)((double)outMost * inPerOut * 1.5) + (4 * RESAMPLER_TAPS);
    self->pullBuffer       = (float *)calloc((size_t)self->pullCapacity * CAPTURE_BRIDGE_CHANNELS, sizeof(float));
    self->interleaved      = (float *)calloc((size_t)self->hostMaxFrames * CAPTURE_BRIDGE_CHANNELS, sizeof(float));
    self->widen            = (float *)calloc((size_t)callbackMost * CAPTURE_BRIDGE_CHANNELS, sizeof(float));
    self->widenFrames      = callbackMost;

    if ((self->pullBuffer == NULL) || (self->interleaved == NULL) || (self->widen == NULL)) {
        goto failed_unlocked;
    }
    tDriftConfig config              = drift_default_config();

    drift_init(&self->drift, &config, inRate, self->setpointFrames * (self->plays ? inPerOut : 1.0));

    self->gPhaseOpen       = capture_bridge_now_ms();

    if (!device_open(&self->stream, info->id, !self->plays, settings->firstChannel, self->captureChannels,
                     callbackMost, self->plays ? play_callback : capture_callback, self)) {
        synthlib_log_line("device_open failed for '%s' (%u ch from %u)", info->name, atomic_load(&self->captureChannels),
                          settings->firstChannel + 1);
        goto failed_unlocked;
    }

    if (!device_start(&self->stream)) {
        goto failed_unlocked;
    }
    pthread_mutex_lock(&self->configLock);   // notes §7 - the rest is quick, and is what the host reads
    self->openUnlockedMs   = capture_bridge_now_ms() - unlockedAt;
    pthread_mutex_lock(&self->renderLock);

    // notes §33
    atomic_store(&self->ring.underflows, 0);
    atomic_store(&self->ring.overflows, 0);
    atomic_store(&self->resyncs, 0);
    self->primed           = false;

    atomic_store(&self->needResync, true);

    self->fadeLeft         = 0;
    self->passLeft         = 0.0;
    self->openedAt         = AudioGetCurrentHostTime();
    atomic_store(&self->pulledAt, 0);
    self->openDeviceFrames = deviceFrames;
    self->openDeviceRate   = deviceRate;

    // notes §34
    self->observedFrames   = 0;

    // notes §35
    atomic_store(&self->retuneState, ((self->observedMaxFrames > 0) || self->manualSetpoint)
                      ? eRetuneSettled : eRetuneWatching);
    publish_snapshot(self);
    self->running          = true;           // last: a device playing is already calling, and waits for this
    pthread_mutex_unlock(&self->renderLock);

    return true;

failed_unlocked:
    device_close(&self->stream);             // nothing to one that never opened, as are the rest
    ring_free(&self->ring);
    resampler_free(&self->resampler);
    free_buffers(self);
    shared_release(self);                  // notes §6 - a failed open holds nothing
    pthread_mutex_lock(&self->configLock); // the caller unlocks it
    self->openUnlockedMs   = capture_bridge_now_ms() - unlockedAt;
    return false;
}

// configLock held
void capture_bridge_close(tCaptureBridge * self) {
    pthread_mutex_lock(&self->renderLock);

    if (self->running) {
        device_close(&self->stream);
        ring_free(&self->ring);
        resampler_free(&self->resampler);
        self->running = false;
    }
    // notes §36
    self->nominalRatio   = 0.0;
    self->setpointFrames = 0.0;
    self->deviceLatency  = 0;
    publish_snapshot(self);
    free_buffers(self);
    pthread_mutex_unlock(&self->renderLock);

    // notes §25, §6
    shared_release(self);

    // notes §37
    self->observedFrames = 0;
    atomic_store(&self->retuneState, (self->observedMaxFrames > 0) ? eRetuneSettled : eRetuneWatching);
}

// notes §23, §31 - the worker's: takes the setpoint the host's real block size asks for. False when nothing is open
bool capture_bridge_retune(tCaptureBridge * self) {
    pthread_mutex_lock(&self->configLock);

    if (!self->running) {
        pthread_mutex_unlock(&self->configLock);
        atomic_store(&self->retuneState, eRetuneSettled);
        return false;
    }
    double before = self->setpointFrames;

    pthread_mutex_lock(&self->renderLock);
    self->setpointFrames = minimum_setpoint_for_host(self, self->observedMaxFrames) * AUTO_MARGIN;

    if (!self->plays) {
        drift_set_setpoint(&self->drift, self->setpointFrames);      // playing, the device's thread does it as it resyncs
    }
    publish_snapshot(self);

    // The ring holds more than the new setpoint wants, so snap it down rather than waiting for
    // the loop to drain it at a few hundred ppm - which would take minutes.
    atomic_store(&self->needResync, true);
    pthread_mutex_unlock(&self->renderLock);

    // Reads both ways: reclaiming frames when the host uses less than it declared, and
    // CLAIMING them when it hands over more per callback than either number suggested.
    synthlib_log_line("retuned %s: host declares %u and takes %u per callback - setpoint %.0f -> %.0f",
                      (self->setpointFrames > before) ? "UP - the ring was smaller than one callback" : "down",
                      self->hostMaxFrames, self->observedMaxFrames, before, self->setpointFrames);
    pthread_mutex_unlock(&self->configLock);
    atomic_store(&self->retuneState, eRetuneSettled);

    return true;
}

// notes §5 - the worker's: has the device taken the size it was asked for? Looked at without disturbing it
bool capture_bridge_frames_arrived(tCaptureBridge * self) {
    double   retryAt = atomic_load(&self->framesRetryAtMs);

    if ((retryAt <= 0.0) || (capture_bridge_now_ms() < retryAt)) {
        return false;
    }
    uint32_t now     = device_buffer_frames(self->framesWaitDevice);

    if (now == self->framesWaitFor) {
        atomic_store(&self->framesRetryAtMs, 0.0);
        synthlib_log_line("device took %u frames after %.1f s - reconfiguring for it", now,
                          (capture_bridge_now_ms() - self->framesWaitSinceMs) / 1000.0);
        return true;
    }

    if ((capture_bridge_now_ms() - self->framesWaitSinceMs) < FRAMES_WAIT_MS) {
        atomic_store(&self->framesRetryAtMs, capture_bridge_now_ms() + FRAMES_POLL_MS);
    } else {
        atomic_store(&self->framesRetryAtMs, 0.0);
        synthlib_log_line("device stayed at %u frames - leaving it", now);
    }
    return false;
}

// notes §4 - the worker's
bool capture_bridge_rate_moved(tCaptureBridge * self) {
    double now  = capture_bridge_now_ms();

    if (!self->running || (self->sharedDevice == 0) || ((now - self->rateMovedAtMs) < RATE_MOVED_MS)) {
        return false;
    }
    double rate = device_sample_rate(self->sharedDevice);

    if ((rate <= 0.0) || (rate == self->openDeviceRate)) {
        return false;
    }
    self->rateMovedAtMs = now;
    synthlib_log_line("the device went from %.0f to %.0f Hz under us - opening it again", self->openDeviceRate, rate);
    return true;
}

void capture_bridge_log_resyncs(tCaptureBridge * self) {
    if ((unsigned)atomic_load(&self->resyncs) != self->resyncsLogged) {
        self->resyncsLogged = (unsigned)atomic_load(&self->resyncs);

        if (self->resyncsLogged != 0) {
            synthlib_log_line("buffer started again (%u so far): %u underruns, setpoint %.0f, host %u of %u frames per callback",
                              self->resyncsLogged, atomic_load(&self->ring.underflows), atomic_load(&self->snapSetpoint),
                              self->observedMaxFrames, self->hostMaxFrames);
        }
    }
}

// The audio thread's, after observe_burst. False is silence; true keeps renderLock until capture_bridge_render_done(),
// so what the caller reads of this block is still its own
bool capture_bridge_render(tCaptureBridge * self, float ** out, int32_t frames, float gain, double * fillFrames) {
    // notes §38
    if (pthread_mutex_trylock(&self->renderLock) != 0) {
        silence(out, frames);
        return false;
    }

    if (!self->running || self->plays) {
        silence(out, frames);
        pthread_mutex_unlock(&self->renderLock);
        return false;
    }

    // Same start-up and recovery rule as the command line bridge: hold silence until there is
    // a setpoint's worth to snap to, then resync so the loop opens with zero error.
    if (atomic_load(&self->needResync)) {
        double target = self->setpointFrames - (self->callAhead * self->nominalRatio);      // notes §41

        if (ring_fill(&self->ring) < (uint64_t)target) {
            silence(out, frames);
            pthread_mutex_unlock(&self->renderLock);
            return false;
        }
        ring_resync(&self->ring, (uint32_t)target);
        resampler_reset(&self->resampler);
        drift_reset(&self->drift);
        atomic_store(&self->needResync, false);

        // The first one is the prime, not a fault. Anything after it means the loop lost the
        // buffer and had to be rescued, which is exactly what should never happen.
        if (self->primed) {
            atomic_fetch_add(&self->resyncs, 1);
            self->hooks.wake(self->hooks.user);          // which says so in the log - notes §4
        }
        self->primed = true;
    }
    observe_block(self, frames);

    double   fill       = (double)ring_fill(&self->ring);
    double   interval   = (double)frames / self->hostRate;
    double   correction = drift_update(&self->drift, fill + (self->callAhead * self->nominalRatio), interval);
    double   ratio      = self->nominalRatio * (1.0 + correction);

    uint32_t needed     = resampler_needed(&self->resampler, (uint32_t)frames, ratio);

    if (needed > self->pullCapacity) {
        needed = self->pullCapacity;
    }

    if (needed > 0) {
        if (!ring_read(&self->ring, self->pullBuffer, needed)) {
            atomic_store(&self->needResync, true);
        }
        resampler_push(&self->resampler, self->pullBuffer, needed);
    }
    resampler_process(&self->resampler, self->interleaved, (uint32_t)frames, ratio);

    for (int32_t i = 0; i < frames; i++) {
        for (int c = 0; c < CAPTURE_BRIDGE_CHANNELS; c++) {
            out[c][i] = self->interleaved[(i * CAPTURE_BRIDGE_CHANNELS) + c] * gain;
        }
    }

    *fillFrames = fill;

    return true;
}

void capture_bridge_render_done(tCaptureBridge * self) {
    pthread_mutex_unlock(&self->renderLock);
}

// notes §39 - what was refused the device goes to the host, and for a while after: a host running faster than the device can
// play is exporting, and one whose device has stopped should not go silent
static bool handing_back(tCaptureBridge * self, int32_t frames) {
    if (self->passLeft <= 0.0) {
        return false;
    }
    self->passLeft -= (double)frames;

    if (self->passLeft <= 0.0) {
        double took = capture_bridge_frames_between(self, self->passFrom, self->blockActualHostTime);

        if (took < (self->hostRate * 0.9)) {
            self->passLeft = self->hostRate;
            self->passFrom = self->blockActualHostTime;
        }
    }
    return self->passLeft > 0.0;
}

// The audio thread's, after observe_burst
bool capture_bridge_play(tCaptureBridge * self, const float *const * in, uint32_t inChannels, int32_t frames, float gain, double * fillFrames) {
    if (pthread_mutex_trylock(&self->renderLock) != 0) {
        return false;
    }

    if (!self->running || !self->plays || handing_back(self, frames)) {
        pthread_mutex_unlock(&self->renderLock);
        return false;
    }
    observe_block(self, frames);

    // Some take a second and more to start. Until then there is nothing to fill the ring for
    if (atomic_load(&self->pulledAt) == 0) {
        bool waiting = capture_bridge_frames_between(self, self->openedAt, self->blockActualHostTime) < (self->hostRate * PLAY_START_SECONDS);

        pthread_mutex_unlock(&self->renderLock);
        *fillFrames = 0.0;
        return waiting;
    }
    *fillFrames = (double)ring_fill(&self->ring) * self->nominalRatio;      // in the device's frames, as the setpoint is

    const float * left  = (inChannels > 0) ? in[0] : NULL;
    const float * right = (inChannels > 1) ? in[1] : left;
    bool          took  = true;

    for (int32_t at = 0; (at < frames) && took;) {
        int32_t run = frames - at;

        run  = (run > (int32_t)self->hostMaxFrames) ? (int32_t)self->hostMaxFrames : run;

        for (int32_t i = 0; i < run; i++) {
            self->interleaved[(i * 2) + 0] = (left != NULL) ? (left[at + i] * gain) : 0.0f;
            self->interleaved[(i * 2) + 1] = (right != NULL) ? (right[at + i] * gain) : 0.0f;
        }

        took = ring_write(&self->ring, self->interleaved, (uint32_t)run);
        at  += run;
    }

    if (!took) {
        atomic_store(&self->needResync, true);
        self->passLeft = self->hostRate;
        self->passFrom = self->blockActualHostTime;
    }
    pthread_mutex_unlock(&self->renderLock);

    return took;
}
