/*
 * SynthLib - audio device access on Linux.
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
// Notes: Docs/code-notes/deviceLinux.c.md - "// notes §k" refers there.

#if defined (__linux__)

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "device.h"

// notes §1
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#define MA_API               static
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_PULSEAUDIO
#define MA_ENABLE_ALSA
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MINIAUDIO_IMPLEMENTATION
#include "../ThirdParty/miniaudio/miniaudio.h"
#pragma clang diagnostic pop

#define FRAMES_LEAST       (64u)
#define FRAMES_MOST        (4096u)
#define FRAMES_AT_FIRST    (512u)
#define PERIODS            (2u)
#define LIST_AGE_MS        (1000)
#define WATCH_MAX          (64)

// One device, both directions, as on the Mac: notes §2. Never taken out, so an id stays good
typedef struct {
    tDeviceInfo  info;
    ma_device_id in, out;
    bool         here;
    double       rate;         // asked for; 0: its own - notes §3
    uint32_t     frames;
    int          running;      // streams of this process
} tKnown;

typedef struct {
    ma_device device;
    ma_device silence;                 // notes §6
    bool      silent;                  // that one is open
    uint32_t  from[MA_MAX_CHANNELS];   // the unit's channel -> where it is in a frame: notes §4
} tOpened;

typedef struct {
    tDeviceListChanged callback;
    void *             user;
} tWatcher;

static pthread_mutex_t gLock       = PTHREAD_MUTEX_INITIALIZER;    // everything down to gOpenCount
static ma_context      gContext;
static bool            gReady      = false;
static ma_pa_channel_map_init_extend_proc gMakeMap = NULL;
static tKnown          gKnown[DEVICE_MAX];
static uint32_t        gKnownCount = 0;
static struct timespec gListedAt   = {0};
static bool            gListed     = false;
static int             gOpenCount  = 0;

static pthread_mutex_t gWatchLock  = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  gWatchWake  = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t gWatchEdit  = PTHREAD_MUTEX_INITIALIZER;    // held across a start or a stop; taken before gWatchLock
static tWatcher        gWatchers[WATCH_MAX];
static uint32_t        gWatchCount = 0;
static pthread_t       gWatchThread;
static bool            gWatching   = false;
static bool            gWatchStop  = false;

// ---- The list - notes §2 ----------------------------------------------------------------------------------------------------

// notes §4: miniaudio has the server's own map here and is about to put a general one over it
static ma_pa_channel_map * keep_map(ma_pa_channel_map * map, unsigned channels, ma_pa_channel_map_def_t otherwise) {
    return (map->channels == channels) ? map : gMakeMap(map, channels, otherwise);
}

static bool ready(void) {
    if (!gReady) {
        ma_context_config config = ma_context_config_init();

        config.pulse.pApplicationName = "SynthLib";
        gReady                        = ma_context_init(NULL, 0, &config, &gContext) == MA_SUCCESS;

        if (gReady && (gContext.backend == ma_backend_pulseaudio)) {
            gMakeMap                                  = (ma_pa_channel_map_init_extend_proc)gContext.pulse.pa_channel_map_init_extend;
            gContext.pulse.pa_channel_map_init_extend = (ma_proc)keep_map;
        }
    }
    return gReady;
}

// "alsa_output.usb-Maker_Unit-01.analog-stereo" and "alsa_input.usb-Maker_Unit-01.pro-input-0" are one unit
static void unit_of(const ma_device_id * id, char * out, size_t size) {
    if (gContext.backend == ma_backend_alsa) {
        snprintf(out, size, "%s", id->alsa);
        return;
    }
    const char * start = strchr(id->pulse, '.');
    const char * kind  = strstr(id->pulse, "put.");
    const char * end   = strrchr(id->pulse, '.');

    if ((start == NULL) || (kind == NULL) || ((kind + 3) != start) || (end <= start)) {
        snprintf(out, size, "%s", id->pulse);
        return;
    }
    snprintf(out, size, "%.*s", (int)(end - start - 1), start + 1);
}

static void tidy_name(const char * name, char * out, size_t size) {
    size_t at = 0;

    for ( ; (*name != '\0') && (at < (size - 1)); name++) {
        if ((*name != ' ') || ((at > 0) && (out[at - 1] != ' '))) {
            out[at++] = *name;
        }
    }
    out[at] = '\0';
}

static tKnown * known_unit(const char * uid) {
    for (uint32_t i = 0; i < gKnownCount; i++) {
        if (strcmp(gKnown[i].info.uid, uid) == 0) {
            return &gKnown[i];
        }
    }

    if (gKnownCount == DEVICE_MAX) {
        return NULL;
    }
    tKnown * k = &gKnown[gKnownCount++];

    memset(k, 0, sizeof(*k));
    snprintf(k->info.uid, sizeof(k->info.uid), "%s", uid);
    k->info.id = gKnownCount;      // its place, from 1
    k->frames  = FRAMES_AT_FIRST;
    return k;
}

static tKnown * known(AudioObjectID id) {
    return ((id > 0u) && (id <= gKnownCount)) ? &gKnown[id - 1u] : NULL;
}

static void take(const ma_device_info * list, ma_uint32 count, bool isInput) {
    for (ma_uint32 i = 0; i < count; i++) {
        ma_device_type type   = isInput ? ma_device_type_capture : ma_device_type_playback;
        ma_device_info info   = list[i];
        size_t         length = strlen(info.id.pulse);
        char           uid[DEVICE_UID_LEN];

        if (isInput && (gContext.backend == ma_backend_pulseaudio) && (length > 8u) && (strcmp(info.id.pulse + length - 8u, ".monitor") == 0)) {
            continue;      // what an output is playing
        }

        if ((ma_context_get_device_info(&gContext, type, &list[i].id, &info) != MA_SUCCESS) || (info.nativeDataFormatCount == 0)) {
            continue;
        }
        unit_of(&list[i].id, uid, sizeof(uid));
        tKnown * k = known_unit(uid);

        if (k == NULL) {
            continue;
        }

        if (!k->here) {
            k->info.inputChannels  = 0;
            k->info.outputChannels = 0;
            tidy_name(list[i].name, k->info.name, sizeof(k->info.name));
        }
        k->here            = true;
        k->info.sampleRate = (double)info.nativeDataFormats[0].sampleRate;

        if (isInput) {
            k->in                  = list[i].id;
            k->info.inputChannels  = info.nativeDataFormats[0].channels;
        } else {
            k->out                 = list[i].id;
            k->info.outputChannels = info.nativeDataFormats[0].channels;
        }
    }
}

static void look(bool afresh) {
    ma_device_info * out = NULL, * in = NULL;
    ma_uint32        outs = 0, ins = 0;
    struct timespec  now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    long             age = ((now.tv_sec - gListedAt.tv_sec) * 1000L) + ((now.tv_nsec - gListedAt.tv_nsec) / 1000000L);

    if ((gListed && !afresh && (age < LIST_AGE_MS)) || !ready()) {
        return;
    }

    if (ma_context_get_devices(&gContext, &out, &outs, &in, &ins) != MA_SUCCESS) {
        return;
    }

    for (uint32_t i = 0; i < gKnownCount; i++) {
        gKnown[i].here = false;
    }

    take(out, outs, false);
    take(in, ins, true);
    gListed   = true;
    gListedAt = now;
}

uint32_t device_enumerate(tDeviceInfo * list, uint32_t max) {
    uint32_t found = 0;

    pthread_mutex_lock(&gLock);
    look(false);

    for (uint32_t i = 0; (i < gKnownCount) && (found < max); i++) {
        if (gKnown[i].here) {
            list[found] = gKnown[i].info;

            if (gKnown[i].rate > 0.0) {
                list[found].sampleRate = gKnown[i].rate;
            }
            found++;
        }
    }

    pthread_mutex_unlock(&gLock);
    return found;
}

bool device_find(const char * needle, bool needInput, tDeviceInfo * found) {
    tDeviceInfo list[DEVICE_MAX];
    uint32_t    count = device_enumerate(list, DEVICE_MAX);

    for (uint32_t i = 0; i < count; i++) {
        uint32_t channels = needInput ? list[i].inputChannels : list[i].outputChannels;

        if ((channels > 0u) && ((strcasestr(list[i].name, needle) != NULL) || (strcasestr(list[i].uid, needle) != NULL))) {
            *found = list[i];
            return true;
        }
    }

    return false;
}

// ---- Rate and buffer: this process's own - notes §3 -------------------------------------------------------------------------

double device_sample_rate(AudioObjectID id) {
    double rate = 0.0;

    pthread_mutex_lock(&gLock);
    tKnown * k = known(id);

    if (k != NULL) {
        rate = (k->rate > 0.0) ? k->rate : k->info.sampleRate;
    }
    pthread_mutex_unlock(&gLock);
    return rate;
}

bool device_offers_rate(AudioObjectID id, double rate) {   // miniaudio converts to any
    (void)id;
    return (rate >= 8000.0) && (rate <= 384000.0);
}

bool device_set_sample_rate(AudioObjectID id, double rate) {
    bool ok = false;

    pthread_mutex_lock(&gLock);
    tKnown * k = known(id);

    if ((k != NULL) && (rate >= 8000.0) && (rate <= 384000.0)) {
        k->rate = (rate == k->info.sampleRate) ? 0.0 : rate;
        ok      = true;
    }
    pthread_mutex_unlock(&gLock);
    return ok;
}

bool device_set_sample_rate_and_wait(AudioObjectID id, double rate) {
    return device_set_sample_rate(id, rate);
}

uint32_t device_buffer_frames(AudioObjectID id) {
    pthread_mutex_lock(&gLock);
    tKnown * k      = known(id);
    uint32_t frames = (k != NULL) ? k->frames : 0u;

    pthread_mutex_unlock(&gLock);
    return frames;
}

bool device_set_buffer_frames(AudioObjectID id, uint32_t frames) {
    bool ok = false;

    pthread_mutex_lock(&gLock);
    tKnown * k = known(id);

    if ((k != NULL) && (frames >= FRAMES_LEAST) && (frames <= FRAMES_MOST)) {
        k->frames = frames;
        ok        = true;
    }
    pthread_mutex_unlock(&gLock);
    return ok;
}

bool device_buffer_frame_range(AudioObjectID id, uint32_t * minFrames, uint32_t * maxFrames) {
    (void)id;

    if (minFrames != NULL) {
        *minFrames = FRAMES_LEAST;
    }

    if (maxFrames != NULL) {
        *maxFrames = FRAMES_MOST;
    }
    return true;
}

bool device_is_running_somewhere(AudioObjectID id) {
    pthread_mutex_lock(&gLock);
    tKnown * k       = known(id);
    bool     running = (k != NULL) && (k->running > 0);

    pthread_mutex_unlock(&gLock);
    return running;
}

bool device_wait_until_idle(AudioObjectID id, unsigned timeoutMs) {
    for (unsigned waited = 0; waited < timeoutMs; waited += 5) {
        if (!device_is_running_somewhere(id)) {
            return true;
        }
        usleep(5000);
    }

    return !device_is_running_somewhere(id);
}

uint32_t device_latency_frames(AudioObjectID id, bool isInput) {      // notes §3: what is asked for, not measured
    (void)isInput;
    return device_buffer_frames(id) * PERIODS;
}

// ---- Streams ----------------------------------------------------------------------------------------------------------------

static void heard_or_asked(ma_device * device, void * output, const void * input, ma_uint32 frames) {
    tDeviceStream * s = (tDeviceStream *)device->pUserData;
    tOpened *       o = (tOpened *)s->procId;
    uint32_t        width = s->deviceChannels, wanted = s->channels;

    for (uint32_t done = 0; done < frames; ) {
        uint32_t n = ((frames - done) < s->scratchFrames) ? (frames - done) : s->scratchFrames;

        if (s->isInput) {
            const float * in = (const float *)input + ((size_t)done * width);

            for (uint32_t c = 0; c < wanted; c++) {
                uint32_t at = o->from[s->firstChannel + c];

                for (uint32_t f = 0; f < n; f++) {
                    s->scratch[((size_t)f * wanted) + c] = in[((size_t)f * width) + at];
                }
            }

            s->callback(s->user, s->scratch, NULL, n);
        } else {                                                     // miniaudio has silenced the rest
            float * out = (float *)output + ((size_t)done * width);

            s->callback(s->user, NULL, s->scratch, n);

            for (uint32_t c = 0; c < wanted; c++) {
                uint32_t at = o->from[s->firstChannel + c];

                for (uint32_t f = 0; f < n; f++) {
                    out[((size_t)f * width) + at] = s->scratch[((size_t)f * wanted) + c];
                }
            }
        }
        done += n;
    }
}

static void play_nothing(ma_device * device, void * output, const void * input, ma_uint32 frames) {
    (void)device;                                                    // miniaudio has silenced it
    (void)output;
    (void)input;
    (void)frames;
}

// notes §6
static void open_silence(tOpened * o, const ma_device_id * out, uint32_t rate) {
    ma_device_config config = ma_device_config_init(ma_device_type_playback);

    config.playback.pDeviceID = out;
    config.playback.format    = ma_format_f32;
    config.sampleRate         = rate;
    config.periodSizeInFrames = 1024;
    config.dataCallback       = play_nothing;
    o->silent                 = ma_device_init(&gContext, &config, &o->silence) == MA_SUCCESS;
}

// notes §4
static void set_order(tOpened * o, const ma_channel * map, uint32_t channels) {
    bool plain = false;

    for (uint32_t c = 0; c < channels; c++) {
        o->from[c] = c;
        plain      = plain || (map[c] < MA_CHANNEL_FRONT_LEFT) || (map[c] > MA_CHANNEL_SIDE_RIGHT);
    }

    for (uint32_t i = 1; !plain && (i < channels); i++) {
        for (uint32_t j = i; (j > 0u) && (map[o->from[j]] < map[o->from[j - 1u]]); j--) {
            uint32_t was = o->from[j];

            o->from[j]      = o->from[j - 1u];
            o->from[j - 1u] = was;
        }
    }
}

bool device_open(tDeviceStream * stream, AudioObjectID id, bool isInput,
                 uint32_t firstChannel, uint32_t channels,
                 uint32_t maxFrames, tDeviceCallback callback, void * user) {
    memset(stream, 0, sizeof(*stream));
    stream->id            = id;
    stream->isInput       = isInput;
    stream->firstChannel  = firstChannel;
    stream->channels      = channels;
    stream->callback      = callback;
    stream->user          = user;
    stream->scratchFrames = maxFrames;

    ma_device_config config = ma_device_config_init(isInput ? ma_device_type_capture : ma_device_type_playback);
    ma_device_id     which, out;
    bool             both   = false;

    pthread_mutex_lock(&gLock);
    look(false);
    tKnown *         k      = known(id);
    bool             ok     = (k != NULL) && k->here && (channels > 0u) && (maxFrames > 0u);

    if (ok) {
        which                     = isInput ? k->in : k->out;
        stream->deviceChannels    = isInput ? k->info.inputChannels : k->info.outputChannels;
        config.sampleRate         = (ma_uint32)((k->rate > 0.0) ? k->rate : k->info.sampleRate);
        config.periodSizeInFrames = k->frames;
        out                       = k->out;
        both                      = isInput && (k->info.outputChannels > 0u) && (gContext.backend == ma_backend_pulseaudio);
    }
    pthread_mutex_unlock(&gLock);

    if (!ok) {
        return false;
    }

    if (stream->deviceChannels < (firstChannel + channels)) {
        fprintf(stderr, "device has %u %s channels; %u from channel %u requested\n",
                stream->deviceChannels, isInput ? "input" : "output", channels, firstChannel + 1);
        return false;
    }
    config.periods            = PERIODS;
    config.performanceProfile = ma_performance_profile_low_latency;
    config.dataCallback       = heard_or_asked;
    config.pUserData          = stream;
    config.capture.pDeviceID  = isInput ? &which : NULL;
    config.playback.pDeviceID = isInput ? NULL : &which;
    config.capture.format     = ma_format_f32;                       // and its own channels, in its own order
    config.playback.format    = ma_format_f32;

    tOpened *        o      = (tOpened *)calloc(1, sizeof(tOpened));

    stream->scratch           = (float *)calloc((size_t)maxFrames * channels, sizeof(float));

    if ((o == NULL) || (stream->scratch == NULL)) {
        free(o);
        return false;
    }
    ma_result        result = ma_device_init(&gContext, &config, &o->device);

    if (result != MA_SUCCESS) {
        fprintf(stderr, "the audio device did not open: %s\n", ma_result_description(result));
        free(o);
        return false;
    }
    stream->procId            = o;
    pthread_mutex_lock(&gLock);
    gOpenCount++;
    pthread_mutex_unlock(&gLock);

    if ((isInput ? o->device.capture.channels : o->device.playback.channels) != stream->deviceChannels) {
        fprintf(stderr, "the audio device changed its channels while opening\n");
        device_close(stream);
        return false;
    }
    if (both) {
        open_silence(o, &out, config.sampleRate);
    }
    set_order(o, isInput ? o->device.capture.internalChannelMap : o->device.playback.internalChannelMap, stream->deviceChannels);
    return true;
}

static void count_running(AudioObjectID id, int by) {
    pthread_mutex_lock(&gLock);
    tKnown * k = known(id);

    if (k != NULL) {
        k->running += by;
    }
    pthread_mutex_unlock(&gLock);
}

bool device_start(tDeviceStream * stream) {
    tOpened * o      = (tOpened *)stream->procId;
    ma_result result = (o != NULL) ? ma_device_start(&o->device) : MA_INVALID_ARGS;

    if (result != MA_SUCCESS) {
        fprintf(stderr, "the audio device did not start: %s\n", ma_result_description(result));
        return false;
    }
    if (o->silent) {
        (void)ma_device_start(&o->silence);
    }
    stream->running = true;
    count_running(stream->id, 1);
    return true;
}

void device_stop(tDeviceStream * stream) {
    if (stream->running) {
        tOpened * o = (tOpened *)stream->procId;

        (void)ma_device_stop(&o->device);

        if (o->silent) {
            (void)ma_device_stop(&o->silence);
        }
        stream->running = false;
        count_running(stream->id, -1);
    }
}

void device_close(tDeviceStream * stream) {
    device_stop(stream);

    if (stream->procId != NULL) {
        tOpened * o = (tOpened *)stream->procId;

        ma_device_uninit(&o->device);

        if (o->silent) {
            ma_device_uninit(&o->silence);
        }
        free(o);
        stream->procId = NULL;
        pthread_mutex_lock(&gLock);
        gOpenCount--;
        pthread_mutex_unlock(&gLock);
    }
    free(stream->scratch);
    stream->scratch = NULL;
}

// ---- The list changing - notes §5 --------------------------------------------------------------------------------------------

static uint32_t list_sum(void) {
    uint32_t sum = 2166136261u;

    pthread_mutex_lock(&gLock);
    look(true);

    for (uint32_t i = 0; i < gKnownCount; i++) {
        uint32_t of[3] = {gKnown[i].here, gKnown[i].here ? gKnown[i].info.inputChannels : 0u, gKnown[i].here ? gKnown[i].info.outputChannels : 0u};

        for (uint32_t j = 0; j < 3u; j++) {
            sum = (sum ^ of[j]) * 16777619u;
        }
    }

    pthread_mutex_unlock(&gLock);
    return sum;
}

static void * watch(void * unused) {
    uint32_t was = list_sum();

    (void)unused;
    pthread_mutex_lock(&gWatchLock);

    while (!gWatchStop) {
        struct timespec until;

        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += 2;
        (void)pthread_cond_timedwait(&gWatchWake, &gWatchLock, &until);

        if (gWatchStop || (gWatchCount == 0u)) {
            continue;
        }
        pthread_mutex_unlock(&gWatchLock);
        uint32_t        now = list_sum();
        tWatcher        copy[WATCH_MAX];
        uint32_t        count = 0;

        pthread_mutex_lock(&gWatchLock);

        if (now != was) {
            count = gWatchCount;
            memcpy(copy, gWatchers, sizeof(copy));
        }
        was = now;
        pthread_mutex_unlock(&gWatchLock);

        for (uint32_t i = 0; i < count; i++) {       // outside the lock, as device.c does
            copy[i].callback(copy[i].user);
        }

        pthread_mutex_lock(&gWatchLock);
    }

    pthread_mutex_unlock(&gWatchLock);
    return NULL;
}

static void stop_watching(void) {
    pthread_mutex_lock(&gWatchLock);
    bool watching = gWatching;

    gWatchStop = true;
    pthread_cond_signal(&gWatchWake);
    pthread_mutex_unlock(&gWatchLock);

    if (watching) {
        pthread_join(gWatchThread, NULL);
    }
    pthread_mutex_lock(&gWatchLock);
    gWatching  = false;
    gWatchStop = false;
    pthread_mutex_unlock(&gWatchLock);
}

// Not to be called from a callback, which is on the thread the last device_unwatch_list() waits for
bool device_watch_list(tDeviceListChanged callback, void * user) {
    bool     ok = callback != NULL;
    uint32_t at = 0;

    pthread_mutex_lock(&gWatchEdit);
    pthread_mutex_lock(&gWatchLock);

    while ((at < gWatchCount) && (gWatchers[at].user != user)) {
        at++;
    }

    if (at == WATCH_MAX) {
        ok = false;
    }

    if (ok) {
        gWatchers[at] = (tWatcher){callback, user};
        gWatchCount  += (at == gWatchCount) ? 1u : 0u;

        if (!gWatching) {
            gWatching = pthread_create(&gWatchThread, NULL, watch, NULL) == 0;
            ok        = gWatching;
        }
    }
    pthread_mutex_unlock(&gWatchLock);
    pthread_mutex_unlock(&gWatchEdit);
    return ok;
}

// notes §5: the last one out ends the thread, here and not as the library is unloaded
void device_unwatch_list(void * user) {
    pthread_mutex_lock(&gWatchEdit);
    pthread_mutex_lock(&gWatchLock);

    for (uint32_t i = 0; i < gWatchCount; i++) {
        if (gWatchers[i].user == user) {
            gWatchers[i] = gWatchers[--gWatchCount];
            break;
        }
    }

    bool last = gWatching && (gWatchCount == 0u);

    pthread_mutex_unlock(&gWatchLock);

    if (last) {
        stop_watching();
    }
    pthread_mutex_unlock(&gWatchEdit);
}

// A host may unload the plug-in this is in: neither the thread nor the connection may outlive its code
__attribute__((destructor)) static void leave(void) {
    stop_watching();                                 // only if somebody never unwatched

    if (gReady && (gOpenCount == 0)) {               // a stream still open uses it
        ma_context_uninit(&gContext);
        gReady = false;
    }
}

#endif // __linux__
