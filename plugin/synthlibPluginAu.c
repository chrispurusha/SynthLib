/*
 * SynthLib - the Audio Unit wrapper, written once for every plug-in in these projects.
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
// Notes: Docs/code-notes/synthlibPluginAu.c.md - "// notes §k" refers there.

// notes §1

#include <AudioToolbox/AudioToolbox.h>
#include <AudioUnit/AudioUnit.h>
#include <CoreAudio/HostTime.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/MIDIServices.h>

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "synthlibFpu.h"
#include "synthlibLog.h"
#include "synthlibOnOff.h"
#include "synthlibPlugin.h"
#include "synthlibUndo.h"
#include "synthlibPluginAu.h"
#include "synthlibPluginState.h"

#define MAX_LISTENERS        (32)
#define MAX_RENDER_NOTIFY    (8)
#define MAX_INSTANCES        (64)
#define MAX_IN_BUSES         (8)

// A host must tell us its slice size before rendering, but auval and a few hosts render before
// setting it. This is what MaximumFramesPerSlice reports until then.
#define DEFAULT_MAX_FRAMES    (4096)

// Events that arrived between one render and the next, waiting for the render they belong to. Sized
// for a burst - a chord, a controller sweep, a host scheduling automation ahead - not for a backlog:
// every render empties it.
#define EVENT_QUEUE_SIZE    (1024)

// notes §17: what one block can send by MIDI
#define MIDI_OUT_SIZE       (512)

// How many consecutive points for one parameter go to paramPoints() in one call - see the VST3
// wrapper's MAX_POINTS, which this matches.
#define MAX_POINTS    (64)

typedef struct {
    AudioUnitPropertyID           id;
    AudioUnitPropertyListenerProc proc;
    void *                        userData;
} tPropertyListener;

typedef struct {
    AURenderCallback proc;
    void *           userData;
} tRenderNotify;

// ONE THING THAT HAPPENED BEFORE A RENDER, to be delivered inside it: a MIDI message, or a scheduled
// parameter value.
typedef struct {
    bool     isParam;
    uint8_t  status;
    uint8_t  data1;
    uint8_t  data2;
    uint32_t id;
    double   value;             // normalized
    uint32_t offset;            // frames into the render it belongs to
} tQueuedEvent;

typedef struct {
    uint32_t offset;
    uint8_t  bytes[3];
    uint8_t  length;
} tMidiOut;

// How a host feeds an input. Either it hands over a callback to pull from, or it connects another unit's output to ours;
// both are stored and neither is assumed.
typedef struct {
    AURenderCallbackStruct callback;
    bool                   haveCallback;
    AudioUnit              sourceUnit;
    UInt32                 sourceBus;
} tInputFeed;

typedef struct {
    // FIRST, AND IT MUST STAY FIRST. The pointer the factory returns is the address of this member,
    // and every method the host calls is handed that same pointer back as `self`.
    AudioComponentPlugInInterface iface;

    AudioComponentInstance        ci;
    const tSynthLibPluginDesc *   desc;
    void *                        inst;

    tInputFeed                    feed[MAX_IN_BUSES];   // one an input bus

    // The host's transport, such as it is. See tSynthLibTransport: an Audio Unit host installs
    // these or does not, and answers from whatever it feels like rather than from the block being
    // rendered - which is why `valid` is false far more often here than on the VST3 side.
    HostCallbackInfo    hostCallbacks;
    bool                haveHostCallbacks;

    // The buffer an input is pulled into, and the AudioBufferList that describes it.
    float *             inputSamples;
    UInt32              inputFrames;
    AudioBufferList *   inputList;
    const float **      inputChannels;

    double              sampleRate;
    UInt32              maxFrames;
    bool                offline;
    bool                bypassed;           // an effect's input handed straight through - see au_render()
    bool                initialized;
    tSynthLibOnOff      onOff;              // notes §16: the fades of a bypass and of a host's pause

    tSynthLibParamStore params;

    tPropertyListener   listeners[MAX_LISTENERS];
    UInt32              listenerCount;

    tRenderNotify       renderNotify[MAX_RENDER_NOTIFY];
    UInt32              renderNotifyCount;

    OSStatus            lastRenderError;

    // Channel pointers handed to the plug-in's render(), and the buffer used when the host asks us
    // to supply our own - see au_render().
    float ** channels;
    float *  ownedSamples;
    UInt32   ownedFrames;

    // notes §13: with more than one output bus, every bus is rendered at the first pull of a
    // timestamp and the others are served from here
    float ** busChannels;
    float *  busSamples;
    UInt32   busCapacity;
    UInt32   busFrames;
    Float64  busTime;
    bool     busValid;

    AUPreset currentPreset;

    // THE EVENT QUEUE. One consumer, the render; producers are whoever the host calls MIDIEvent and
    // ScheduleParameters from, usually the render thread itself and occasionally a MIDI or UI thread
    // - so producers take a spin flag against EACH OTHER and the render never waits on anything.
    tQueuedEvent     events[EVENT_QUEUE_SIZE];
    _Atomic uint32_t eventWrite;
    _Atomic uint32_t eventRead;
    atomic_flag      eventProducer;

    // notes §17: this block's MIDI, for the host once the plug-in has run. The render's alone but for the callback
    AUMIDIOutputCallbackStruct midiOutTo;
    tMidiOut                   midiOut[MIDI_OUT_SIZE];
    uint32_t                   midiOutCount;
} tSynthLibAu;

static _Thread_local tSynthLibAu * tMidiOutAu;    // the instance whose block this thread is running

// ------------------------------------------------------------------------------------------------
// The live instances
// ------------------------------------------------------------------------------------------------

// For the calls a plug-in makes back into the wrapper, which name an instance - see the foot of this
// file. Replaces a single "sole instance" pointer that went NULL the moment a second copy loaded, so
// that with two tracks neither editor's moves reached its host.
static pthread_mutex_t gInstanceLock = PTHREAD_MUTEX_INITIALIZER;
static tSynthLibAu *   gInstances[MAX_INSTANCES];

static void register_au(tSynthLibAu * au) {
    pthread_mutex_lock(&gInstanceLock);

    for (int i = 0; i < MAX_INSTANCES; i++) {
        if (gInstances[i] == NULL) {
            gInstances[i] = au;
            break;
        }
    }

    pthread_mutex_unlock(&gInstanceLock);
}

static void unregister_au(tSynthLibAu * au) {
    pthread_mutex_lock(&gInstanceLock);

    for (int i = 0; i < MAX_INSTANCES; i++) {
        if (gInstances[i] == au) {
            gInstances[i] = NULL;
        }
    }

    pthread_mutex_unlock(&gInstanceLock);
}

// The unit an instance belongs to. Used on the main thread, which is also where a host disposes of a
// unit, so what is found here cannot be closed while it is being used.
static tSynthLibAu * au_for(void * inst) {
    tSynthLibAu * found = NULL;

    if (inst == NULL) {
        return NULL;
    }
    pthread_mutex_lock(&gInstanceLock);

    for (int i = 0; i < MAX_INSTANCES; i++) {
        if ((gInstances[i] != NULL) && (gInstances[i]->inst == inst)) {
            found = gInstances[i];
            break;
        }
    }

    pthread_mutex_unlock(&gInstanceLock);
    return found;
}

static const tSynthLibPluginSet * variants(void) {
    static const tSynthLibPluginSet * v = NULL;

    if (v == NULL) {
        v = synthlib_plugin_variants();
    }
    return v;
}

// notes §2
static const tSynthLibPluginDesc * variant_for(OSType subType) {
    const tSynthLibPluginSet * set = variants();

    for (uint32_t i = 0; i < set->count; i++) {
        if (set->variants[i].auSubType == (uint32_t)subType) {
            return &set->variants[i];
        }
    }

    return &set->variants[0];
}

static uint32_t output_channels(const tSynthLibPluginDesc * d) {
    return (d->numOutputs > 0u) ? d->outputs[0].channels : 0u;
}

static uint32_t input_channels(const tSynthLibPluginDesc * d) {
    return (d->numInputs > 0u) ? d->inputs[0].channels : 0u;
}

static uint32_t all_input_channels(const tSynthLibPluginDesc * d) {
    uint32_t total = 0;

    for (uint32_t b = 0; b < d->numInputs; b++) {
        total += d->inputs[b].channels;
    }

    return total;
}

static uint32_t all_output_channels(const tSynthLibPluginDesc * d) {
    uint32_t total = 0;

    for (uint32_t b = 0; b < d->numOutputs; b++) {
        total += d->outputs[b].channels;
    }

    return total;
}

static uint32_t first_channel_of(const tSynthLibPluginDesc * d, uint32_t bus) {
    uint32_t first = 0;

    for (uint32_t b = 0; b < bus; b++) {
        first += d->outputs[b].channels;
    }

    return first;
}

// The channels of one element
static uint32_t element_channels(const tSynthLibPluginDesc * d, AudioUnitScope scope, AudioUnitElement element) {
    if (scope == kAudioUnitScope_Input) {
        return (element < d->numInputs) ? d->inputs[element].channels : 0u;
    }

    return (element < d->numOutputs) ? d->outputs[element].channels : 0u;
}

// An output's always; an input's only where there is more than one to tell apart
static const char * element_name(const tSynthLibPluginDesc * d, AudioUnitScope scope, AudioUnitElement element) {
    if ((scope == kAudioUnitScope_Input) && (d->numInputs > 1u) && (element < d->numInputs)) {
        return d->inputs[element].name;
    }

    return ((scope == kAudioUnitScope_Output) && (element < d->numOutputs)) ? d->outputs[element].name : NULL;
}

// ------------------------------------------------------------------------------------------------
// Small conversions
// ------------------------------------------------------------------------------------------------

static bool is_list(const tSynthLibParamDesc * p) {
    return ((p->flags & SYNTHLIB_PARAM_LIST) != 0u) && (p->stepCount > 0);
}

static AudioUnitParameterUnit au_unit_of(const tSynthLibParamDesc * p) {
    // A LIST IS INDEXED, whatever unit it was given - that is what makes a host draw a menu and ask
    // for the ParameterValueStrings rather than a knob.
    if (is_list(p) == true) {
        return kAudioUnitParameterUnit_Indexed;
    }

    switch (p->unit) {
        case eSynthLibUnitPercent:      return kAudioUnitParameterUnit_Percent;

        case eSynthLibUnitDecibels:     return kAudioUnitParameterUnit_Decibels;

        case eSynthLibUnitHertz:        return kAudioUnitParameterUnit_Hertz;

        case eSynthLibUnitSeconds:      return kAudioUnitParameterUnit_Seconds;

        case eSynthLibUnitMilliseconds: return kAudioUnitParameterUnit_Milliseconds;

        case eSynthLibUnitSemitones:    return kAudioUnitParameterUnit_RelativeSemiTones;

        case eSynthLibUnitIndexed:      return kAudioUnitParameterUnit_Indexed;

        case eSynthLibUnitBoolean:      return kAudioUnitParameterUnit_Boolean;

        case eSynthLibUnitGeneric:
        default:                        return kAudioUnitParameterUnit_Generic;
    }
}

// THE RANGE AN AUDIO UNIT HOST SEES. An Audio Unit's values are PLAIN, in the range declared in its
// ParameterInfo - where VST3's are always 0..1 - so the table's plainMin/plainMax apply, except for a
// list, which an Indexed parameter must count from 0 to its last entry.
static double au_min(const tSynthLibParamDesc * p) {
    return is_list(p) ? 0.0 : p->plainMin;
}

static double au_max(const tSynthLibParamDesc * p) {
    return is_list(p) ? (double)p->stepCount : p->plainMax;
}

static double au_to_plain(const tSynthLibParamDesc * p, double normalized) {
    return au_min(p) + (normalized * (au_max(p) - au_min(p)));
}

static double au_to_normalized(const tSynthLibParamDesc * p, double plain) {
    double span = au_max(p) - au_min(p);

    return (span == 0.0) ? 0.0 : synthlib_param_clamp((plain - au_min(p)) / span);
}

// THE FORMAT THIS WRAPPER RENDERS, AND THE ONLY ONE IT ACCEPTS. De-interleaved 32-bit float, one
// channel per buffer, which is both the Audio Unit canonical format and the shape the plug-in's
// render() already wants - so nothing is repacked between the host's buffers and the engine.
static void fill_stream_format(AudioStreamBasicDescription * asbd, double sampleRate, UInt32 channels) {
    memset(asbd, 0, sizeof(*asbd));
    asbd->mSampleRate       = sampleRate;
    asbd->mFormatID         = kAudioFormatLinearPCM;
    asbd->mFormatFlags      = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
    asbd->mBytesPerPacket   = sizeof(float);
    asbd->mFramesPerPacket  = 1;
    asbd->mBytesPerFrame    = sizeof(float);
    asbd->mChannelsPerFrame = channels;
    asbd->mBitsPerChannel   = 32;
}

static void notify_listeners(tSynthLibAu * au, AudioUnitPropertyID id,
                             AudioUnitScope scope, AudioUnitElement element) {
    for (UInt32 i = 0; i < au->listenerCount; i++) {
        if ((au->listeners[i].id == id) && (au->listeners[i].proc != NULL)) {
            au->listeners[i].proc(au->listeners[i].userData, au->ci, id, scope, element);
        }
    }
}

// ------------------------------------------------------------------------------------------------
// Parameters
// ------------------------------------------------------------------------------------------------

static void apply_param(tSynthLibAu * au, AudioUnitParameterID id, double normalized) {
    const tSynthLibPluginDesc * d       = au->desc;
    double                      clamped = synthlib_param_clamp(normalized);

    if (synthlib_params_set(&au->params, (uint32_t)id, clamped) == false) {
        return;
    }

    if ((au->inst != NULL) && (d->cb.setParam != NULL) && !synthlib_param_is_wrapper((uint32_t)id)) {
        d->cb.setParam(au->inst, (uint32_t)id, clamped);
    }
}

static void restore_defaults(tSynthLibAu * au) {
    const tSynthLibPluginDesc * d = au->desc;

    for (uint32_t i = 0; i < au->params.count; i++) {
        tSynthLibParamDesc p;

        if (synthlib_param_describe(d, au->inst, i, &p) == true) {
            apply_param(au, (AudioUnitParameterID)p.id, p.defaultNormalized);
        }
    }
}

// THE PLUG-IN'S OWN VALUES, read back into the store - after a state restore that may have set
// parameters the wrapper never saved, which is every NO_SAVE one and all of them in an old project.
static void sync_from_plugin(tSynthLibAu * au) {
    const tSynthLibPluginDesc * d = au->desc;

    if ((au->inst == NULL) || (d->cb.getParam == NULL)) {
        return;
    }

    for (uint32_t i = 0; i < au->params.count; i++) {
        if (!synthlib_param_is_wrapper(au->params.ids[i])) {
            synthlib_params_set(&au->params, au->params.ids[i], d->cb.getParam(au->inst, au->params.ids[i]));
        }
    }
}

// ------------------------------------------------------------------------------------------------
// State - the same bytes the VST3 wrapper writes, wrapped in the dictionary a host expects
// ------------------------------------------------------------------------------------------------

static CFDictionaryRef copy_class_info(tSynthLibAu * au) {
    const tSynthLibPluginDesc * d            = au->desc;
    CFMutableDictionaryRef      dict         = CFDictionaryCreateMutable(NULL, 0,
                                                                         &kCFTypeDictionaryKeyCallBacks,
                                                                         &kCFTypeDictionaryValueCallBacks);

    if (dict == NULL) {
        return NULL;
    }
    SInt32                      version      = (SInt32)d->auVersion;
    SInt32                      type         = (SInt32)d->auType;
    SInt32                      subtype      = (SInt32)d->auSubType;
    SInt32                      manufacturer = (SInt32)d->auManufacturer;

#define PUT_INT(key, value)                                                 \
   do {                                                                     \
       CFNumberRef n = CFNumberCreate(NULL, kCFNumberSInt32Type, &(value)); \
       if (n != NULL) {                                                     \
           CFDictionarySetValue(dict, CFSTR(key), n);                       \
           CFRelease(n);                                                    \
       }                                                                    \
   } while (0)

    PUT_INT(kAUPresetVersionKey, version);
    PUT_INT(kAUPresetTypeKey, type);
    PUT_INT(kAUPresetSubtypeKey, subtype);
    PUT_INT(kAUPresetManufacturerKey, manufacturer);
#undef PUT_INT

    if (au->currentPreset.presetName != NULL) {
        CFDictionarySetValue(dict, CFSTR(kAUPresetNameKey), au->currentPreset.presetName);
    }
    // OUR OWN BLOB, BYTE FOR BYTE THE ONE THE VST3 SIDE WRITES. That is what lets a patch saved in
    // one format be read back by the other, and stops the two from drifting over what a saved
    // plug-in means - see synthlibPluginState.h.
    size_t need = synthlib_state_write(d, au->inst, &au->params, NULL, 0);

    if (need > 0) {
        uint8_t * bytes = (uint8_t *)malloc(need);

        if (bytes != NULL) {
            size_t    wrote = synthlib_state_write(d, au->inst, &au->params, bytes, need);
            CFDataRef data  = CFDataCreate(NULL, bytes, (CFIndex)wrote);

            if (data != NULL) {
                CFDictionarySetValue(dict, CFSTR(kAUPresetDataKey), data);
                CFRelease(data);
            }
            free(bytes);
        }
    }
    return dict;
}

static OSStatus apply_class_info(tSynthLibAu * au, CFDictionaryRef dict) {
    const tSynthLibPluginDesc * d          = au->desc;

    if (dict == NULL) {
        return kAudioUnitErr_InvalidPropertyValue;
    }
    CFDataRef                   data       = (CFDataRef)CFDictionaryGetValue(dict, CFSTR(kAUPresetDataKey));

    if ((data == NULL) || (CFGetTypeID(data) != CFDataGetTypeID())) {
        return noErr;       // a dictionary with no data of ours in it is not an error, just nothing to do
    }
    uint32_t                    capacity   = (au->params.count > 0u) ? au->params.count : 1u;
    tSynthLibParamValue *       values     = (tSynthLibParamValue *)calloc(capacity, sizeof(tSynthLibParamValue));
    uint32_t                    got        = 0;
    const void *                pluginData = NULL;
    size_t                      pluginLen  = 0;

    if (values == NULL) {
        return kAudioUnitErr_FailedInitialization;
    }

    if (synthlib_state_read(&au->params, CFDataGetBytePtr(data), (size_t)CFDataGetLength(data),
                            values, au->params.count, &got, &pluginData, &pluginLen) == true) {
        got = synthlib_state_fill(d, au->inst, &au->params, values, au->params.count, got);

        for (uint32_t i = 0; i < got; i++) {
            apply_param(au, (AudioUnitParameterID)values[i].id, values[i].value);
        }

        // THE PLUG-IN'S OWN STATE LAST, for the reason the VST3 wrapper gives: loading it rebuilds
        // whatever the parameters feed into, so they have to already be where the project left them.
        if ((au->inst != NULL) && (d->cb.setState != NULL)) {
            d->cb.setState(au->inst, pluginData, pluginLen);
        }

        // notes §12: the wheel, bend and pedals back to rest - a project never opens with the wheel up
        for (uint32_t i = 0, n = synthlib_param_count(d, au->inst); i < n; i++) {
            tSynthLibParamDesc p;

            if (synthlib_param_describe(d, au->inst, i, &p) && synthlib_params_reset_on_load(&au->params, d, au->inst, &p)) {
                apply_param(au, (AudioUnitParameterID)p.id, p.defaultNormalized);
            }
        }
        sync_from_plugin(au);
        synthlib_params_arm_pickup(&au->params, d, au->inst);   // state notes §7: the wheel where it was, until it is moved there
    }
    free(values);

    CFStringRef name = (CFStringRef)CFDictionaryGetValue(dict, CFSTR(kAUPresetNameKey));

    if ((name != NULL) && (CFGetTypeID(name) == CFStringGetTypeID())) {
        if (au->currentPreset.presetName != NULL) {
            CFRelease(au->currentPreset.presetName);
        }
        au->currentPreset.presetName   = CFStringCreateCopy(NULL, name);
        au->currentPreset.presetNumber = -1;         // a restored state is a user preset, not a factory one
    }
    notify_listeners(au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0);
    notify_listeners(au, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0);
    return noErr;
}

// ------------------------------------------------------------------------------------------------
// Lifecycle helpers
// ------------------------------------------------------------------------------------------------

static void send_prepare(tSynthLibAu * au) {
    const tSynthLibPluginDesc * d = au->desc;

    if ((au->inst == NULL) || (d->cb.prepare == NULL)) {
        return;
    }
    tSynthLibSetup              setup;

    setup.sampleRate = au->sampleRate;
    setup.maxFrames  = au->maxFrames;
    setup.offline    = au->offline;
    d->cb.prepare(au->inst, &setup);
}

// ------------------------------------------------------------------------------------------------
// Properties
// ------------------------------------------------------------------------------------------------

static UInt32 element_count(const tSynthLibPluginDesc * d, AudioUnitScope scope) {
    switch (scope) {
        case kAudioUnitScope_Global: return 1;

        case kAudioUnitScope_Input:  return d->numInputs;

        case kAudioUnitScope_Output: return d->numOutputs;   // notes §13

        case kAudioUnitScope_Group:  return d->isInstrument ? 1 : 0;

        default:                     return 0;
    }
}

// notes §3
static bool is_global_only(AudioUnitPropertyID id) {
    switch (id) {
        case kAudioUnitProperty_ParameterInfo:
        case kAudioUnitProperty_ParameterValueStrings:
        case kAudioUnitProperty_Latency:
        case kAudioUnitProperty_TailTime:
        case kAudioUnitProperty_SupportedNumChannels:
        case kAudioUnitProperty_MaximumFramesPerSlice:
        case kAudioUnitProperty_LastRenderError:
        case kAudioUnitProperty_FactoryPresets:
        case kAudioUnitProperty_PresentPreset:
        case kAudioUnitProperty_CocoaUI:
        case kAudioUnitProperty_ParameterStringFromValue:
        case kAudioUnitProperty_OfflineRender:
        case kAudioUnitProperty_BypassEffect:
        case kMusicDeviceProperty_InstrumentCount:
        case kSynthLibAuProperty_Instance:
            return true;

        default:
            return false;
    }
}

// The parameters a host is shown: all of them but the hidden ones, which exist only to be delivered
// to - a GenBridge pass-through arrives here as MIDI and is mapped by us, never set by a host.
// notes §16: not the wrapper's Bypass - a host has kAudioUnitProperty_BypassEffect for that
static bool is_visible(const tSynthLibAu * au, uint32_t index) {
    return ((au->params.flags[index] & SYNTHLIB_PARAM_HIDDEN) == 0u) && !synthlib_param_is_wrapper(au->params.ids[index]);
}

static uint32_t visible_count(const tSynthLibAu * au) {
    uint32_t count = 0;

    for (uint32_t i = 0; i < au->params.count; i++) {
        if (is_visible(au, i)) {
            count++;
        }
    }

    return count;
}

static OSStatus au_get_property_info(void * self, AudioUnitPropertyID id, AudioUnitScope scope,
                                     AudioUnitElement element, UInt32 * outSize, Boolean * outWritable) {
    tSynthLibAu *               au       = (tSynthLibAu *)self;
    const tSynthLibPluginDesc * d        = au->desc;
    UInt32                      size     = 0;
    Boolean                     writable = false;

    if ((is_global_only(id) == true) && (scope != kAudioUnitScope_Global)) {
        return kAudioUnitErr_InvalidScope;
    }

    switch (id) {
        case kAudioUnitProperty_ClassInfo:
            size     = sizeof(CFPropertyListRef);
            writable = true;
            break;

        case kAudioUnitProperty_SampleRate:
            size     = sizeof(Float64);
            writable = true;
            break;

        case kAudioUnitProperty_ParameterList:
            // notes §4
            size     = (scope == kAudioUnitScope_Global)
                   ? (UInt32)(visible_count(au) * sizeof(AudioUnitParameterID))
                   : 0;
            break;

        // THE ELEMENT IS THE PARAMETER ID, not its position - which only mattered once a plug-in's
        // ids stopped being their positions.
        case kAudioUnitProperty_ParameterInfo:

            if (synthlib_params_index(&au->params, (uint32_t)element) < 0) {
                return kAudioUnitErr_InvalidElement;
            }
            size     = sizeof(AudioUnitParameterInfo);
            break;

        case kAudioUnitProperty_ParameterValueStrings:
        {
            tSynthLibParamDesc p;

            if (  (synthlib_params_describe(&au->params, d, au->inst, (uint32_t)element, &p) == false)
               || (is_list(&p) == false)) {
                return kAudioUnitErr_InvalidProperty;
            }
            size = sizeof(CFArrayRef);
            break;
        }

        case kAudioUnitProperty_StreamFormat:

            if (element_count(d, scope) == 0) {
                return kAudioUnitErr_InvalidScope;
            }

            if (element >= element_count(d, scope)) {
                return kAudioUnitErr_InvalidElement;
            }
            size     = sizeof(AudioStreamBasicDescription);
            writable = true;
            break;

        case kAudioUnitProperty_ElementName:   // what a host calls each output: "BD", "Kick"

            if (element_name(d, scope, element) == NULL) {
                return kAudioUnitErr_InvalidProperty;
            }
            size = sizeof(CFStringRef);
            break;

        case kAudioUnitProperty_ElementCount:
            size     = sizeof(UInt32);
            break;

        case kAudioUnitProperty_Latency:
        case kAudioUnitProperty_TailTime:
            size     = sizeof(Float64);
            break;

        case kAudioUnitProperty_SupportedNumChannels:
            size     = sizeof(AUChannelInfo);
            break;

        case kAudioUnitProperty_MaximumFramesPerSlice:
            size     = sizeof(UInt32);
            writable = true;
            break;

        // A BOUNCE, which a host announces here. Accepted from any plug-in and passed on through
        // prepare(); what to DO about it is the plug-in's business.
        case kAudioUnitProperty_OfflineRender:
            size     = sizeof(UInt32);
            writable = true;
            break;

        // A HOST'S BYPASS BUTTON, which auval lists among the properties an effect should have. Only
        // an effect: an instrument has no input for a bypass to hand on.
        case kAudioUnitProperty_BypassEffect:

            if ((d->isInstrument == true) || (input_channels(d) == 0u)) {
                return kAudioUnitErr_InvalidProperty;
            }
            size     = sizeof(UInt32);
            writable = true;
            break;

        // WRITE ONLY, FROM THE HOST. These are how a host feeds an effect and how it offers its
        // transport; there is nothing to read back, so GetProperty refuses them and only the size
        // and the writable flag are meaningful here.
        case kAudioUnitProperty_HostCallbacks:

            if (d->wantsTransport == false) {
                return kAudioUnitErr_InvalidProperty;
            }
            size     = sizeof(HostCallbackInfo);
            writable = true;
            break;

        case kAudioUnitProperty_MIDIOutputCallbackInfo:    // notes §17
        case kAudioUnitProperty_MIDIOutputCallback:

            if (d->wantsMidiOut == false) {
                return kAudioUnitErr_InvalidProperty;
            }
            writable = (id == kAudioUnitProperty_MIDIOutputCallback);
            size     = writable ? (UInt32)sizeof(AUMIDIOutputCallbackStruct) : (UInt32)sizeof(CFArrayRef);
            break;

        case kAudioUnitProperty_MakeConnection:

            if (element_count(d, kAudioUnitScope_Input) == 0u) {
                return kAudioUnitErr_InvalidProperty;
            }
            size     = sizeof(AudioUnitConnection);
            writable = true;
            break;

        case kAudioUnitProperty_SetRenderCallback:

            if (element_count(d, kAudioUnitScope_Input) == 0u) {
                return kAudioUnitErr_InvalidProperty;
            }
            size     = sizeof(AURenderCallbackStruct);
            writable = true;
            break;

        case kAudioUnitProperty_LastRenderError:
            size     = sizeof(OSStatus);
            break;

        case kAudioUnitProperty_FactoryPresets:
            size     = sizeof(CFArrayRef);
            break;

        case kAudioUnitProperty_PresentPreset:
            size     = sizeof(AUPreset);
            writable = true;
            break;

        case kAudioUnitProperty_CocoaUI:

            if ((d->cb.createView == NULL) || (d->editorDefaultWidth <= 0.0)) {
                return kAudioUnitErr_InvalidProperty;
            }
            size     = sizeof(AudioUnitCocoaViewInfo);
            break;

        case kAudioUnitProperty_ParameterStringFromValue:
            size     = sizeof(AudioUnitParameterStringFromValue);
            break;

        // notes §5

        case kMusicDeviceProperty_InstrumentCount:

            if (d->isInstrument == false) {
                return kAudioUnitErr_InvalidProperty;
            }
            size     = sizeof(UInt32);
            break;

        case kSynthLibAuProperty_Instance:
            size     = sizeof(tSynthLibAuHandle);
            break;

        default:
            return kAudioUnitErr_InvalidProperty;
    }

    if (outSize != NULL) {
        *outSize = size;
    }

    if (outWritable != NULL) {
        *outWritable = writable;
    }
    return noErr;
}

static OSStatus au_get_property(void * self, AudioUnitPropertyID id, AudioUnitScope scope,
                                AudioUnitElement element, void * outData, UInt32 * ioDataSize) {
    tSynthLibAu *               au       = (tSynthLibAu *)self;
    const tSynthLibPluginDesc * d        = au->desc;
    UInt32                      size     = 0;
    Boolean                     writable = false;
    OSStatus                    err      = au_get_property_info(self, id, scope, element, &size, &writable);

    if (err != noErr) {
        return err;
    }

    if ((ioDataSize == NULL) || (*ioDataSize < size)) {
        return kAudioUnitErr_InvalidPropertyValue;
    }
    *ioDataSize = size;

    if (outData == NULL) {
        return noErr;
    }

    switch (id) {
        case kAudioUnitProperty_ClassInfo:
        {
            CFDictionaryRef dict = copy_class_info(au);

            if (dict == NULL) {
                return kAudioUnitErr_FailedInitialization;
            }
            *(CFPropertyListRef *)outData = dict;       // the caller releases it
            break;
        }

        case kAudioUnitProperty_SampleRate:
            *(Float64 *)outData = au->sampleRate;
            break;

        case kAudioUnitProperty_ParameterList:
        {
            AudioUnitParameterID * ids = (AudioUnitParameterID *)outData;
            uint32_t               n   = 0;

            for (uint32_t i = 0; i < au->params.count; i++) {
                if (is_visible(au, i)) {
                    ids[n++] = (AudioUnitParameterID)au->params.ids[i];
                }
            }

            break;
        }

        case kAudioUnitProperty_ParameterInfo:
        {
            tSynthLibParamDesc       p;
            AudioUnitParameterInfo * info = (AudioUnitParameterInfo *)outData;

            if (synthlib_params_describe(&au->params, d, au->inst, (uint32_t)element, &p) == false) {
                return kAudioUnitErr_InvalidElement;
            }
            memset(info, 0, sizeof(*info));
            info->unit         = au_unit_of(&p);
            info->minValue     = (AudioUnitParameterValue)au_min(&p);
            info->maxValue     = (AudioUnitParameterValue)au_max(&p);
            info->defaultValue = (AudioUnitParameterValue)au_to_plain(&p, p.defaultNormalized);
            info->cfNameString = CFStringCreateWithCString(NULL, p.title, kCFStringEncodingUTF8);

            // CFNameRelease says the caller owns the string we just made. Without it the host leaks
            // one CFString per parameter per query, and a host queries often.
            info->flags        = kAudioUnitParameterFlag_IsReadable |
                                 kAudioUnitParameterFlag_IsWritable |
                                 kAudioUnitParameterFlag_HasCFNameString |
                                 kAudioUnitParameterFlag_CFNameRelease |
                                 kAudioUnitParameterFlag_IsHighResolution;

            if (is_list(&p) == true) {
                info->flags |= kAudioUnitParameterFlag_ValuesHaveStrings;
            }

            if ((p.flags & SYNTHLIB_PARAM_META) != 0u) {
                info->flags |= kAudioUnitParameterFlag_IsGlobalMeta;
            }
            // The 52-byte name is the legacy field, filled as well as the CFString: some hosts and
            // every old one read only this.
            strncpy(info->name, p.title, sizeof(info->name) - 1);
            break;
        }

        case kAudioUnitProperty_ParameterValueStrings:
        {
            tSynthLibParamDesc p;
            CFMutableArrayRef  names;

            if (synthlib_params_describe(&au->params, d, au->inst, (uint32_t)element, &p) == false) {
                return kAudioUnitErr_InvalidElement;
            }
            names                  = CFArrayCreateMutable(NULL, p.stepCount + 1, &kCFTypeArrayCallBacks);

            if (names == NULL) {
                return kAudioUnitErr_FailedInitialization;
            }

            // THE SAME NAMES THE VST3 HOST GETS, from paramText(), entry by entry.
            for (int32_t i = 0; i <= p.stepCount; i++) {
                char        text[128];
                CFStringRef s;

                synthlib_param_text(d, au->inst, &p, (double)i / (double)p.stepCount, text, sizeof(text));
                s = CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);

                if (s != NULL) {
                    CFArrayAppendValue(names, s);
                    CFRelease(s);
                }
            }

            *(CFArrayRef *)outData = names;             // the caller releases it
            break;
        }

        case kAudioUnitProperty_StreamFormat:
            fill_stream_format((AudioStreamBasicDescription *)outData, au->sampleRate,
                               element_channels(d, scope, element));
            break;

        case kAudioUnitProperty_ElementName:   // the caller releases it
            *(CFStringRef *)outData = CFStringCreateWithCString(NULL, element_name(d, scope, element), kCFStringEncodingUTF8);
            break;

        case kAudioUnitProperty_ElementCount:
            *(UInt32 *)outData   = element_count(d, scope);
            break;

        case kAudioUnitProperty_Latency:
        {
            uint32_t samples = ((au->inst != NULL) && (d->cb.latencySamples != NULL))
                               ? d->cb.latencySamples(au->inst) : 0u;

            // SECONDS, where VST3 counts samples.
            *(Float64 *)outData = (au->sampleRate > 0.0) ? ((Float64)samples / au->sampleRate) : 0.0;
            break;
        }

        case kAudioUnitProperty_TailTime:
            // THE NEAREST AN AUDIO UNIT CAN COME TO VST3'S kInfiniteTail. There are reverbs and delays
            // in these engines, so a host must not decide the plug-in has finished the moment the
            // notes stop.
            *(Float64 *)outData  = 10.0;
            break;

        case kAudioUnitProperty_SupportedNumChannels:
        {
            AUChannelInfo * info = (AUChannelInfo *)outData;

            info->inChannels  = (SInt16)input_channels(d);
            info->outChannels = (SInt16)output_channels(d);
            break;
        }

        case kAudioUnitProperty_MaximumFramesPerSlice:
            *(UInt32 *)outData   = au->maxFrames;
            break;

        case kAudioUnitProperty_OfflineRender:
            *(UInt32 *)outData   = au->offline ? 1u : 0u;
            break;

        case kAudioUnitProperty_BypassEffect:
            *(UInt32 *)outData   = au->bypassed ? 1u : 0u;
            break;

        case kAudioUnitProperty_MIDIOutputCallbackInfo:    // notes §17: one output; the caller releases the list
        {
            const void * name = CFSTR("MIDI Out");

            *(CFArrayRef *)outData = CFArrayCreate(NULL, &name, 1, &kCFTypeArrayCallBacks);
            break;
        }

        case kAudioUnitProperty_HostCallbacks:
        case kAudioUnitProperty_MIDIOutputCallback:
        case kAudioUnitProperty_MakeConnection:
        case kAudioUnitProperty_SetRenderCallback:
            return kAudioUnitErr_InvalidPropertyValue;      // the host writes these; there is no read

        case kAudioUnitProperty_LastRenderError:
            *(OSStatus *)outData = au->lastRenderError;
            au->lastRenderError  = noErr;       // reading it clears it, as a host expects
            break;

        case kAudioUnitProperty_FactoryPresets:
        {
            // notes §6
            static const AUPreset kFactoryPresets[1] = {{0, CFSTR("Default")}};
            const void *          items[1]           = {&kFactoryPresets[0]};
            CFArrayRef            array              = CFArrayCreate(NULL, items, 1, NULL);

            if (array == NULL) {
                return kAudioUnitErr_FailedInitialization;
            }
            *(CFArrayRef *)outData = array;             // the caller releases it
            break;
        }

        case kAudioUnitProperty_PresentPreset:
        {
            AUPreset * preset = (AUPreset *)outData;

            *preset = au->currentPreset;

            if (preset->presetName != NULL) {
                CFRetain(preset->presetName);           // the caller releases it
            }
            break;
        }

        case kAudioUnitProperty_CocoaUI:
        {
            AudioUnitCocoaViewInfo * info = (AudioUnitCocoaViewInfo *)outData;
            CFStringRef              bundleId;
            CFBundleRef              bundle;

            memset(info, 0, sizeof(*info));

            if (d->auBundleId == NULL) {
                return kAudioUnitErr_InvalidProperty;
            }
            bundleId                         = CFStringCreateWithCString(NULL, d->auBundleId, kCFStringEncodingUTF8);

            if (bundleId == NULL) {
                return kAudioUnitErr_FailedInitialization;
            }
            // notes §7
            bundle                           = CFBundleGetBundleWithIdentifier(bundleId);
            CFRelease(bundleId);

            if (bundle == NULL) {
                return kAudioUnitErr_InvalidProperty;
            }
            info->mCocoaAUViewBundleLocation = CFBundleCopyBundleURL(bundle);
            info->mCocoaAUViewClass[0]       = CFStringCreateCopy(NULL, synthlib_au_view_class_name());
            break;
        }

        case kAudioUnitProperty_ParameterStringFromValue:
        {
            AudioUnitParameterStringFromValue * req = (AudioUnitParameterStringFromValue *)outData;
            char                                text[128];
            double                              normalized;

            tSynthLibParamDesc                  p;

            if (synthlib_params_describe(&au->params, d, au->inst, (uint32_t)req->inParamID, &p) == false) {
                return kAudioUnitErr_InvalidParameter;
            }
            normalized     = (req->inValue != NULL) ? au_to_normalized(&p, (double)(*req->inValue))
                                                : synthlib_params_get(&au->params, (uint32_t)req->inParamID);

            if (synthlib_param_text(d, au->inst, &p, normalized, text, sizeof(text)) == false) {
                return kAudioUnitErr_InvalidParameter;
            }
            req->outString = CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);
            break;
        }

        case kMusicDeviceProperty_InstrumentCount:
            // Zero means "not multitimbral", which is the honest answer for a one-voice engine.
            *(UInt32 *)outData = 0;
            break;

        case kSynthLibAuProperty_Instance:
        {
            tSynthLibAuHandle * handle = (tSynthLibAuHandle *)outData;

            handle->desc = au->desc;
            handle->inst = au->inst;
            break;
        }

        default:
            return kAudioUnitErr_InvalidProperty;
    }
    return noErr;
}

static OSStatus au_set_property(void * self, AudioUnitPropertyID id, AudioUnitScope scope,
                                AudioUnitElement element, const void * inData, UInt32 inDataSize) {
    tSynthLibAu *               au = (tSynthLibAu *)self;
    const tSynthLibPluginDesc * d  = au->desc;

    if ((is_global_only(id) == true) && (scope != kAudioUnitScope_Global)) {
        return kAudioUnitErr_InvalidScope;
    }

    switch (id) {
        case kAudioUnitProperty_ClassInfo:

            if ((inData == NULL) || (inDataSize < sizeof(CFPropertyListRef))) {
                return kAudioUnitErr_InvalidPropertyValue;
            }
            return apply_class_info(au, *(CFDictionaryRef *)inData);

        case kAudioUnitProperty_SampleRate:
        {
            if ((inData == NULL) || (inDataSize < sizeof(Float64))) {
                return kAudioUnitErr_InvalidPropertyValue;
            }
            Float64 rate = *(const Float64 *)inData;

            if (rate <= 0.0) {
                return kAudioUnitErr_InvalidPropertyValue;
            }
            au->sampleRate = rate;

            if ((au->inst != NULL) && (d->cb.setSampleRate != NULL)) {
                d->cb.setSampleRate(au->inst, au->sampleRate);
            }
            notify_listeners(au, kAudioUnitProperty_StreamFormat, scope, 0);
            return noErr;
        }

        case kAudioUnitProperty_StreamFormat:
        {
            if ((inData == NULL) || (inDataSize < sizeof(AudioStreamBasicDescription))) {
                return kAudioUnitErr_InvalidPropertyValue;
            }
            if ((element_count(d, scope) == 0) || (element >= element_count(d, scope))) {
                return kAudioUnitErr_InvalidElement;
            }
            const AudioStreamBasicDescription * asbd     = (const AudioStreamBasicDescription *)inData;
            UInt32                              channels = element_channels(d, scope, element);

            // ONLY THE ONE FORMAT, AND SAYING SO IS WHAT LETS au_render() TRUST ITS BUFFERS. A host
            // told "no" here picks another; a host allowed to set an interleaved or 16-bit format
            // would hand over buffers this wrapper would then have to repack at every block.
            if (  (asbd->mFormatID != kAudioFormatLinearPCM)
               || ((asbd->mFormatFlags & kAudioFormatFlagIsFloat) == 0)
               || ((asbd->mFormatFlags & kAudioFormatFlagIsNonInterleaved) == 0)
               || (asbd->mBitsPerChannel != 32)
               || (asbd->mChannelsPerFrame != channels)) {
                return kAudioUnitErr_FormatNotSupported;
            }

            if (asbd->mSampleRate > 0.0) {
                au->sampleRate = asbd->mSampleRate;

                if ((au->inst != NULL) && (d->cb.setSampleRate != NULL)) {
                    d->cb.setSampleRate(au->inst, au->sampleRate);
                }
            }
            return noErr;
        }

        case kAudioUnitProperty_MaximumFramesPerSlice:
        {
            if ((inData == NULL) || (inDataSize < sizeof(UInt32))) {
                return kAudioUnitErr_InvalidPropertyValue;
            }
            au->maxFrames = *(const UInt32 *)inData;

            // A HOST HAS TO BE TOLD. auval sets this and then waits for the notification - and so
            // does anything else that caches a buffer sized from it, which is the reason the test
            // exists at all.
            notify_listeners(au, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0);
            return noErr;
        }

        case kAudioUnitProperty_OfflineRender:
        {
            if ((inData == NULL) || (inDataSize < sizeof(UInt32))) {
                return kAudioUnitErr_InvalidPropertyValue;
            }
            bool offline = (*(const UInt32 *)inData != 0u);

            if (offline != au->offline) {
                au->offline = offline;

                if (au->initialized == true) {
                    send_prepare(au);
                }
            }
            return noErr;
        }

        case kAudioUnitProperty_BypassEffect:
        {
            if ((inData == NULL) || (inDataSize < sizeof(UInt32))) {
                return kAudioUnitErr_InvalidPropertyValue;
            }
            au->bypassed = (*(const UInt32 *)inData != 0u);
            notify_listeners(au, kAudioUnitProperty_BypassEffect, kAudioUnitScope_Global, 0);
            return noErr;
        }

        case kAudioUnitProperty_PresentPreset:
        {
            if ((inData == NULL) || (inDataSize < sizeof(AUPreset))) {
                return kAudioUnitErr_InvalidPropertyValue;
            }
            const AUPreset * preset = (const AUPreset *)inData;

            if (au->currentPreset.presetName != NULL) {
                CFRelease(au->currentPreset.presetName);
                au->currentPreset.presetName = NULL;
            }
            au->currentPreset.presetNumber = preset->presetNumber;
            au->currentPreset.presetName   = (preset->presetName != NULL)
                                             ? CFStringCreateCopy(NULL, preset->presetName)
                                             : CFStringCreateCopy(NULL, CFSTR("Untitled"));

            // The one factory preset is "everything back to its default".
            if (preset->presetNumber == 0) {
                restore_defaults(au);
                notify_listeners(au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0);
            }
            notify_listeners(au, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0);
            return noErr;
        }

        // WHERE THE HOST'S TRANSPORT COMES FROM, and it is a set of function pointers we CALL rather
        // than a block of facts we are given - see fill_transport() for what that costs.
        case kAudioUnitProperty_HostCallbacks:
        {
            if (d->wantsTransport == false) {
                return kAudioUnitErr_InvalidProperty;
            }
            memset(&au->hostCallbacks, 0, sizeof(au->hostCallbacks));

            // A HOST MAY SEND A SHORTER STRUCT THAN THE ONE WE COMPILED AGAINST, which is the whole
            // reason this copies inDataSize bytes rather than sizeof(). Reading past what it sent
            // would call a function pointer it never wrote.
            UInt32 copy = (inDataSize < (UInt32)sizeof(au->hostCallbacks))
                          ? inDataSize : (UInt32)sizeof(au->hostCallbacks);

            if ((inData != NULL) && (copy > 0u)) {
                memcpy(&au->hostCallbacks, inData, copy);
                au->haveHostCallbacks = true;
            } else {
                au->haveHostCallbacks = false;      // a host clearing them, which is legal
            }
            return noErr;
        }

        case kAudioUnitProperty_MIDIOutputCallback:    // notes §17
        {
            if (d->wantsMidiOut == false) {
                return kAudioUnitErr_InvalidProperty;
            }
            memset(&au->midiOutTo, 0, sizeof(au->midiOutTo));

            if ((inData != NULL) && (inDataSize >= (UInt32)sizeof(au->midiOutTo))) {
                memcpy(&au->midiOutTo, inData, sizeof(au->midiOutTo));
            }
            return noErr;
        }

        // The two ways a host feeds an effect. An instrument declares no input bus, and then both
        // are refused above by the element count.
        case kAudioUnitProperty_MakeConnection:
        {
            if ((inData == NULL) || (inDataSize < sizeof(AudioUnitConnection))) {
                return kAudioUnitErr_InvalidPropertyValue;
            }
            const AudioUnitConnection * conn = (const AudioUnitConnection *)inData;

            if (element >= MAX_IN_BUSES) {
                return kAudioUnitErr_InvalidElement;
            }
            au->feed[element].sourceUnit   = conn->sourceAudioUnit;
            au->feed[element].sourceBus    = conn->sourceOutputNumber;
            au->feed[element].haveCallback = false; // a connection replaces a callback
            return noErr;
        }

        case kAudioUnitProperty_SetRenderCallback:
        {
            if ((inData == NULL) || (inDataSize < sizeof(AURenderCallbackStruct))) {
                return kAudioUnitErr_InvalidPropertyValue;
            }

            if (element >= MAX_IN_BUSES) {
                return kAudioUnitErr_InvalidElement;
            }
            memcpy(&au->feed[element].callback, inData, sizeof(au->feed[element].callback));
            au->feed[element].haveCallback = (au->feed[element].callback.inputProc != NULL);
            au->feed[element].sourceUnit   = NULL;  // and a callback replaces a connection
            return noErr;
        }

        default:
            return kAudioUnitErr_InvalidProperty;
    }
}

// ------------------------------------------------------------------------------------------------
// Listeners
// ------------------------------------------------------------------------------------------------

static OSStatus au_add_property_listener(void * self, AudioUnitPropertyID id,
                                         AudioUnitPropertyListenerProc proc, void * userData) {
    tSynthLibAu * au = (tSynthLibAu *)self;

    if (au->listenerCount >= MAX_LISTENERS) {
        return kAudioUnitErr_FailedInitialization;
    }
    au->listeners[au->listenerCount].id       = id;
    au->listeners[au->listenerCount].proc     = proc;
    au->listeners[au->listenerCount].userData = userData;
    au->listenerCount++;
    return noErr;
}

static OSStatus au_remove_property_listener_with_user_data(void * self, AudioUnitPropertyID id,
                                                           AudioUnitPropertyListenerProc proc,
                                                           void * userData) {
    tSynthLibAu * au = (tSynthLibAu *)self;

    for (UInt32 i = 0; i < au->listenerCount;) {
        if (  (au->listeners[i].id == id) && (au->listeners[i].proc == proc)
           && (au->listeners[i].userData == userData)) {
            au->listeners[i] = au->listeners[au->listenerCount - 1];
            au->listenerCount--;
        } else {
            i++;
        }
    }

    return noErr;
}

static OSStatus au_remove_property_listener(void * self, AudioUnitPropertyID id,
                                            AudioUnitPropertyListenerProc proc) {
    tSynthLibAu * au = (tSynthLibAu *)self;

    for (UInt32 i = 0; i < au->listenerCount;) {
        if ((au->listeners[i].id == id) && (au->listeners[i].proc == proc)) {
            au->listeners[i] = au->listeners[au->listenerCount - 1];
            au->listenerCount--;
        } else {
            i++;
        }
    }

    return noErr;
}

static OSStatus au_add_render_notify(void * self, AURenderCallback proc, void * userData) {
    tSynthLibAu * au = (tSynthLibAu *)self;

    if (au->renderNotifyCount >= MAX_RENDER_NOTIFY) {
        return kAudioUnitErr_FailedInitialization;
    }
    au->renderNotify[au->renderNotifyCount].proc     = proc;
    au->renderNotify[au->renderNotifyCount].userData = userData;
    au->renderNotifyCount++;
    return noErr;
}

static OSStatus au_remove_render_notify(void * self, AURenderCallback proc, void * userData) {
    tSynthLibAu * au = (tSynthLibAu *)self;

    for (UInt32 i = 0; i < au->renderNotifyCount;) {
        if ((au->renderNotify[i].proc == proc) && (au->renderNotify[i].userData == userData)) {
            au->renderNotify[i] = au->renderNotify[au->renderNotifyCount - 1];
            au->renderNotifyCount--;
        } else {
            i++;
        }
    }

    return noErr;
}

// ------------------------------------------------------------------------------------------------
// The event queue
// ------------------------------------------------------------------------------------------------

// FALSE WHEN FULL, and the event is dropped - which a render that empties the queue every time makes
// a matter of a host scheduling a thousand events between two renders.
static bool enqueue(tSynthLibAu * au, const tQueuedEvent * event) {
    bool     queued = false;

    while (atomic_flag_test_and_set_explicit(&au->eventProducer, memory_order_acquire) == true) {
        // Another producer, for the handful of instructions below. Never the render.
    }
    uint32_t write  = atomic_load_explicit(&au->eventWrite, memory_order_relaxed);
    uint32_t read   = atomic_load_explicit(&au->eventRead, memory_order_acquire);

    if ((write - read) < (uint32_t)EVENT_QUEUE_SIZE) {
        au->events[write % EVENT_QUEUE_SIZE] = *event;
        atomic_store_explicit(&au->eventWrite, write + 1u, memory_order_release);
        queued                               = true;
    }
    atomic_flag_clear_explicit(&au->eventProducer, memory_order_release);
    return queued;
}

static OSStatus queue_midi(tSynthLibAu * au, uint8_t status, uint8_t data1, uint8_t data2, UInt32 offset) {
    tQueuedEvent event;

    memset(&event, 0, sizeof(event));
    event.status = status;
    event.data1  = data1 & 0x7Fu;
    event.data2  = data2 & 0x7Fu;
    event.offset = offset;
    return (enqueue(au, &event) == true) ? noErr : kAudioUnitErr_TooManyFramesToProcess;
}

static void queue_param(tSynthLibAu * au, uint32_t id, double normalized, uint32_t offset) {
    tQueuedEvent event;

    memset(&event, 0, sizeof(event));
    event.isParam = true;
    event.id      = id;
    event.value   = synthlib_param_clamp(normalized);
    event.offset  = offset;
    (void)enqueue(au, &event);
}

// ------------------------------------------------------------------------------------------------
// Parameters, as the host sees them
// ------------------------------------------------------------------------------------------------

static OSStatus au_get_parameter(void * self, AudioUnitParameterID id, AudioUnitScope scope,
                                 AudioUnitElement element, AudioUnitParameterValue * outValue) {
    tSynthLibAu *      au = (tSynthLibAu *)self;

    (void)element;

    if (scope != kAudioUnitScope_Global) {
        return kAudioUnitErr_InvalidScope;
    }
    tSynthLibParamDesc p;

    if (  (outValue == NULL)
       || (synthlib_params_describe(&au->params, au->desc, au->inst, (uint32_t)id, &p) == false)) {
        return kAudioUnitErr_InvalidParameter;
    }
    // PLAIN, not normalized. An Audio Unit's parameter values are in the range it declared in
    // AudioUnitParameterInfo, where VST3's are always 0..1 - the one real difference between the two
    // formats' parameter models, and the reason the table carries plainMin and plainMax at all.
    *outValue = (AudioUnitParameterValue)au_to_plain(&p, synthlib_params_get(&au->params, (uint32_t)id));
    return noErr;
}

// FROM ANY THREAD, AND APPLIED AT ONCE - see the threading note in synthlibPlugin.h. A host moving a
// knob in its own generic panel calls this from its UI thread with no render in sight, so there is no
// block to queue it for; the offset only means something to ScheduleParameters, below.
static OSStatus au_set_parameter(void * self, AudioUnitParameterID id, AudioUnitScope scope,
                                 AudioUnitElement element, AudioUnitParameterValue value,
                                 UInt32 inBufferOffsetInFrames) {
    tSynthLibAu *      au = (tSynthLibAu *)self;

    (void)element;
    (void)inBufferOffsetInFrames;

    if (scope != kAudioUnitScope_Global) {
        return kAudioUnitErr_InvalidScope;
    }
    tSynthLibParamDesc p;

    if (synthlib_params_describe(&au->params, au->desc, au->inst, (uint32_t)id, &p) == false) {
        return kAudioUnitErr_InvalidParameter;
    }
    double normalized = au_to_normalized(&p, (double)value);

    if (synthlib_params_pick_up(&au->params, (uint32_t)id, normalized)) {   // state notes §7
        apply_param(au, id, normalized);
    }
    return noErr;
}

// AUTOMATION FOR THE NEXT RENDER, from a host that schedules it - so it is queued and delivered inside
// that render, at its offset, exactly as a VST3 host's parameter queue is walked inside process().
static OSStatus au_schedule_parameters(void * self, const AudioUnitParameterEvent * events,
                                       UInt32 numEvents) {
    tSynthLibAu * au = (tSynthLibAu *)self;

    if (events == NULL) {
        return kAudioUnitErr_InvalidParameterValue;
    }

    for (UInt32 i = 0; i < numEvents; i++) {
        const AudioUnitParameterEvent * e = &events[i];
        tSynthLibParamDesc              p;

        if (  (e->scope != kAudioUnitScope_Global)
           || (synthlib_params_describe(&au->params, au->desc, au->inst, (uint32_t)e->parameter, &p) == false)) {
            continue;
        }

        // A RAMP IS ITS TWO ENDS. The engines have no notion of a parameter moving within a block,
        // so interpolating would be inventing a resolution they cannot use - a plug-in with
        // paramPoints() sees both ends, one without sees the end it settles at.
        if (e->eventType == kParameterEvent_Ramped) {
            SInt32   start    = e->eventValues.ramp.startBufferOffset;
            uint32_t startAt  = (start > 0) ? (uint32_t)start : 0u;
            uint32_t duration = e->eventValues.ramp.durationInFrames;

            queue_param(au, e->parameter, au_to_normalized(&p, (double)e->eventValues.ramp.startValue),
                        startAt);
            queue_param(au, e->parameter, au_to_normalized(&p, (double)e->eventValues.ramp.endValue),
                        startAt + ((duration > 0u) ? (duration - 1u) : 0u));
        } else {
            queue_param(au, e->parameter, au_to_normalized(&p, (double)e->eventValues.immediate.value),
                        e->eventValues.immediate.bufferOffset);
        }
    }

    return noErr;
}

// ------------------------------------------------------------------------------------------------
// MIDI
// ------------------------------------------------------------------------------------------------

// ALL OF THESE QUEUE, and the render delivers. An Audio Unit host hands over its MIDI BEFORE the
// render it belongs to - that is what inOffsetSampleFrame is measured from - so delivering it on the
// spot would reach a plug-in that has not yet been told where the block it belongs to begins.

static OSStatus au_midi_event(void * self, UInt32 inStatus, UInt32 inData1, UInt32 inData2,
                              UInt32 inOffsetSampleFrame) {
    return queue_midi((tSynthLibAu *)self, (uint8_t)inStatus, (uint8_t)inData1, (uint8_t)inData2,
                      inOffsetSampleFrame);
}

// THE GROUP IS THE CHANNEL, by convention - which is all a MusicDevice that is not multitimbral
// makes of it.
static OSStatus au_start_note(void * self, MusicDeviceInstrumentID inInstrument,
                              MusicDeviceGroupID inGroupID, NoteInstanceID * outNoteInstanceID,
                              UInt32 inOffsetSampleFrame, const MusicDeviceNoteParams * inParams) {
    (void)inInstrument;

    if (inParams == NULL) {
        return kAudioUnitErr_InvalidParameter;
    }
    // mPitch is a FLOAT here, so a host may ask for a fractional note. The engines are note-number
    // driven, so it is rounded - and the note instance id is the rounded number, which is what
    // StopNote will hand back.
    uint8_t note     = (uint8_t)(inParams->mPitch + 0.5f);
    uint8_t velocity = (uint8_t)(inParams->mVelocity + 0.5f);

    if (outNoteInstanceID != NULL) {
        *outNoteInstanceID = (NoteInstanceID)note;
    }
    return queue_midi((tSynthLibAu *)self, (uint8_t)(0x90u | (inGroupID & 0x0Fu)), note,
                      (velocity > 0u) ? velocity : 1u, inOffsetSampleFrame);
}

static OSStatus au_stop_note(void * self, MusicDeviceGroupID inGroupID, NoteInstanceID inNoteInstanceID,
                             UInt32 inOffsetSampleFrame) {
    return queue_midi((tSynthLibAu *)self, (uint8_t)(0x80u | (inGroupID & 0x0Fu)),
                      (uint8_t)inNoteInstanceID, 0u, inOffsetSampleFrame);
}

// notes §8
static bool map_control(tSynthLibAu * au, uint8_t channel, int16_t control, uint32_t * idOut) {
    const tSynthLibPluginDesc * d = au->desc;

    if (d->cb.midiMapping != NULL) {
        return (d->cb.midiMapping(d, au->inst, channel, control, idOut) == true)
               && (synthlib_params_index(&au->params, *idOut) >= 0);
    }

    for (uint32_t i = 0; i < au->params.count; i++) {
        tSynthLibParamDesc p;

        if ((synthlib_param_describe(d, au->inst, i, &p) == true) && (p.midiControl == control)) {
            *idOut = p.id;
            return true;
        }
    }

    return false;
}

// ------------------------------------------------------------------------------------------------
// Render
// ------------------------------------------------------------------------------------------------

// Parameter points for one id, delivered as a run - the same shape paramPoints() gets on VST3.
static void deliver_points(tSynthLibAu * au, uint32_t id, const tSynthLibParamPoint * given, uint32_t count) {
    const tSynthLibPluginDesc * d = au->desc;
    tSynthLibParamPoint         points[MAX_POINTS];

    count = (count > MAX_POINTS) ? MAX_POINTS : count;
    memcpy(points, given, count * sizeof(points[0]));
    count = synthlib_params_pick_up_points(&au->params, id, points, count);   // state notes §7: a controller waiting to be picked up

    if ((count == 0u) || (synthlib_params_set(&au->params, id, points[count - 1].value) == false) || synthlib_param_is_wrapper(id)) {
        return;
    }

    if (d->cb.paramPoints != NULL) {
        d->cb.paramPoints(au->inst, id, points, count);
    } else if (d->cb.setParam != NULL) {
        d->cb.setParam(au->inst, id, points[count - 1].value);
    }
}

static void deliver_midi(tSynthLibAu * au, const tQueuedEvent * e, uint32_t offset) {
    const tSynthLibPluginDesc * d       = au->desc;
    uint8_t                     channel = e->status & 0x0Fu;
    uint32_t                    id      = 0;
    tSynthLibParamPoint         point;

    point.sampleOffset = offset;

    // notes §16: bypassed and faded out, notes are not kept for later, as in the VST3
    if (d->wantsBypass && au->bypassed && au->onOff.settled && (au->onOff.wet <= 0.0f) && ((e->status & 0xF0u) < 0xB0u)) {
        return;
    }

    switch (e->status & 0xF0u) {
        case 0x90:      // note on - and a note on at zero velocity is a note off, as it is on the wire

            if ((e->data2 > 0u) && (d->cb.noteOn != NULL)) {
                d->cb.noteOn(au->inst, channel, e->data1, (float)e->data2 / 127.0f, offset);
            } else if (d->cb.noteOff != NULL) {
                d->cb.noteOff(au->inst, channel, e->data1, 0.0f, offset);
            }
            break;

        case 0x80:      // note off

            if (d->cb.noteOff != NULL) {
                d->cb.noteOff(au->inst, channel, e->data1, (float)e->data2 / 127.0f, offset);
            }
            break;

        case 0xA0:      // POLYPHONIC key pressure, which is not channel pressure and not a controller

            if (d->cb.polyPressure != NULL) {
                d->cb.polyPressure(au->inst, channel, e->data1, (float)e->data2 / 127.0f, offset);
            }
            break;

        case 0xB0:      // continuous controller

            if (map_control(au, channel, (int16_t)e->data1, &id) == true) {
                point.value = (double)e->data2 / 127.0;
                deliver_points(au, id, &point, 1u);
            }

            // ALL NOTES OFF and ALL SOUND OFF, which a host sends on a transport stop and which a
            // plug-in that ignores them leaves droning.
            if (((e->data1 == 120u) || (e->data1 == 123u)) && (d->cb.reset != NULL)) {
                d->cb.reset(au->inst);
            }
            break;

        case 0xC0:      // program change, onto the parameter flagged SYNTHLIB_PARAM_PROGRAM, as a VST3 host does it

            for (uint32_t i = 0; i < au->params.count; i++) {
                tSynthLibParamDesc p;

                if ((synthlib_param_describe(d, au->inst, i, &p) == true) && ((p.flags & SYNTHLIB_PARAM_PROGRAM) != 0u)) {
                    point.value = (double)e->data1 / 127.0;
                    deliver_points(au, p.id, &point, 1u);
                    break;
                }
            }

            break;

        case 0xD0:      // channel pressure

            if (map_control(au, channel, SYNTHLIB_MIDI_AFTERTOUCH, &id) == true) {
                point.value = (double)e->data1 / 127.0;
                deliver_points(au, id, &point, 1u);
            }
            break;

        case 0xE0:      // pitch bend, 14 bits across the two data bytes, 0x2000 at rest

            if (map_control(au, channel, SYNTHLIB_MIDI_PITCH_BEND, &id) == true) {
                point.value = (double)((uint32_t)e->data1 | ((uint32_t)e->data2 << 7)) / 16383.0;
                deliver_points(au, id, &point, 1u);
            }
            break;

        default:
            break;
    }
}

// EVERYTHING QUEUED SINCE THE LAST RENDER, in order, now that this one's position is known. Offsets
// past the end of the block are pulled back to its last frame: a host scheduling for the next render
// has already missed this one, and early is better than dropped.
static void drain_events(tSynthLibAu * au, uint32_t frames) {
    uint32_t read  = atomic_load_explicit(&au->eventRead, memory_order_relaxed);
    uint32_t write = atomic_load_explicit(&au->eventWrite, memory_order_acquire);
    uint32_t last  = (frames > 0u) ? (frames - 1u) : 0u;

    while (read != write) {
        const tQueuedEvent * e     = &au->events[read % EVENT_QUEUE_SIZE];

        if (e->isParam == false) {
            deliver_midi(au, e, (e->offset < last) ? e->offset : last);
            read++;
            continue;
        }
        // A RUN OF ONE PARAMETER'S POINTS goes over as one call, so a plug-in that looks for a press
        // among a block's points - GenBridge's Measure - sees a press and its release together.
        tSynthLibParamPoint  points[MAX_POINTS];
        uint32_t             count = 0;
        uint32_t             id    = e->id;

        while (  (read != write) && au->events[read % EVENT_QUEUE_SIZE].isParam
              && (au->events[read % EVENT_QUEUE_SIZE].id == id)) {
            const tQueuedEvent * p = &au->events[read % EVENT_QUEUE_SIZE];

            if (count == MAX_POINTS) {
                count = MAX_POINTS - 1u;
            }
            points[count].sampleOffset = (p->offset < last) ? p->offset : last;
            points[count].value        = p->value;
            count++;
            read++;
        }
        deliver_points(au, id, points, count);
    }
    atomic_store_explicit(&au->eventRead, read, memory_order_release);
}

static OSStatus ensure_owned_buffer(tSynthLibAu * au, UInt32 frames) {
    uint32_t channels = output_channels(au->desc);

    if (au->ownedFrames >= frames) {
        return noErr;
    }
    float *  block    = (float *)realloc(au->ownedSamples, (size_t)frames * channels * sizeof(float));

    if (block == NULL) {
        return kAudioUnitErr_FailedInitialization;
    }
    au->ownedSamples = block;
    au->ownedFrames  = frames;
    return noErr;
}

static bool is_fed(const tInputFeed * f) {
    return f->haveCallback || (f->sourceUnit != NULL);
}

// PULLING AN INPUT BUS. A host either installs a render callback or connects another
// unit's output to ours, and either way the samples do not arrive - they are fetched, from here,
// during our own render. `first` is where its channels go in inputChannels; they stay NULL if nothing came.
static bool pull_input(tSynthLibAu * au, AudioUnitRenderActionFlags * flags, const AudioTimeStamp * ts,
                       UInt32 frames, uint32_t bus, uint32_t first) {
    tInputFeed *               f        = &au->feed[bus];
    uint32_t                   channels = au->desc->inputs[bus].channels;
    AudioUnitRenderActionFlags inFlags  = (flags != NULL) ? *flags : 0;
    OSStatus                   err;

    for (uint32_t c = 0; c < channels; c++) {
        au->inputChannels[first + c] = NULL;
    }

    if ((channels == 0u) || !is_fed(f)) {
        return false;       // nothing connected, which is legal and common
    }

    for (UInt32 c = 0; c < channels; c++) {
        au->inputList->mBuffers[c].mNumberChannels = 1;
        au->inputList->mBuffers[c].mDataByteSize   = frames * (UInt32)sizeof(float);
        au->inputList->mBuffers[c].mData           = au->inputSamples + ((size_t)(first + c) * au->inputFrames);
    }

    au->inputList->mNumberBuffers = channels;

    if (f->haveCallback) {
        err = f->callback.inputProc(f->callback.inputProcRefCon, &inFlags, ts, bus, frames, au->inputList);
    } else {
        err = AudioUnitRender(f->sourceUnit, &inFlags, ts, f->sourceBus, frames, au->inputList);
    }

    if (err != noErr) {
        return false;
    }

    for (UInt32 c = 0; c < channels; c++) {
        au->inputChannels[first + c] = (const float *)au->inputList->mBuffers[c].mData;
    }

    return true;
}

// notes §14. How many channels the plug-in is given, 0 when no bus brought anything
static uint32_t pull_inputs(tSynthLibAu * au, AudioUnitRenderActionFlags * flags, const AudioTimeStamp * ts, UInt32 frames) {
    uint32_t total = all_input_channels(au->desc), first = 0;
    bool     fed   = false, any = false;

    for (uint32_t b = 0; b < au->desc->numInputs; b++) {
        fed = fed || is_fed(&au->feed[b]);
    }

    if ((total == 0u) || !fed) {
        return 0u;
    }

    if (au->inputFrames < frames) {
        float * block = (float *)realloc(au->inputSamples, (size_t)frames * total * sizeof(float));

        if (block == NULL) {
            return 0u;
        }
        au->inputSamples = block;
        au->inputFrames  = frames;
    }

    for (uint32_t b = 0; b < au->desc->numInputs; b++) {
        any    = pull_input(au, flags, ts, frames, b, first) || any;
        first += au->desc->inputs[b].channels;
    }

    return any ? total : 0u;
}

// notes §9
static void fill_transport(tSynthLibAu * au, const AudioTimeStamp * ts, tSynthLibTransport * out) {
    memset(out, 0, sizeof(*out));
    out->sampleRate = au->sampleRate;

    // THE TIMESTAMP IS THE ONE THING EVERY HOST HANDS OVER, with the render itself - and its host
    // time is exactly the field VST3's Live never fills in.
    if (ts != NULL) {
        if ((ts->mFlags & kAudioTimeStampHostTimeValid) != 0u) {
            out->systemTimeValid = true;
            out->systemTime      = AudioConvertHostTimeToNanos(ts->mHostTime);
        }

        if ((ts->mFlags & kAudioTimeStampSampleTimeValid) != 0u) {
            out->continuousTimeValid   = true;
            out->continuousTimeSamples = (int64_t)ts->mSampleTime;
        }
    }

    if ((au->desc->wantsTransport == false) || (au->haveHostCallbacks == false)) {
        return;             // valid stays false, which is the whole point of the flag
    }
    HostCallbackInfo * cb = &au->hostCallbacks;

    if (cb->beatAndTempoProc != NULL) {
        Float64 beat  = 0.0;
        Float64 tempo = 0.0;

        if (cb->beatAndTempoProc(cb->hostUserData, &beat, &tempo) == noErr) {
            out->valid            = true;
            out->musicTimeValid   = true;
            out->projectTimeMusic = (double)beat;
            out->tempoValid       = (tempo > 0.0);
            out->tempo            = (double)tempo;
        }
    }

    if (cb->transportStateProc2 != NULL) {
        Boolean playing    = false;
        Boolean recording  = false;
        Boolean changed    = false;
        Float64 sample     = 0.0;
        Boolean cycling    = false;
        Float64 cycleStart = 0.0;
        Float64 cycleEnd   = 0.0;

        if (cb->transportStateProc2(cb->hostUserData, &playing, &recording, &changed,
                                    &sample, &cycling, &cycleStart, &cycleEnd) == noErr) {
            out->valid              = true;
            out->playing            = (playing != false);
            out->recording          = (recording != false);
            out->cycleActive        = (cycling != false);
            out->cycleValid         = true;
            out->cycleStartMusic    = (double)cycleStart;
            out->cycleEndMusic      = (double)cycleEnd;
            out->projectTimeSamples = (int64_t)sample;
        }
    } else if (cb->transportStateProc != NULL) {
        Boolean playing    = false;
        Boolean changed    = false;
        Float64 sample     = 0.0;
        Boolean cycling    = false;
        Float64 cycleStart = 0.0;
        Float64 cycleEnd   = 0.0;

        if (cb->transportStateProc(cb->hostUserData, &playing, &changed, &sample,
                                   &cycling, &cycleStart, &cycleEnd) == noErr) {
            out->valid              = true;
            out->playing            = (playing != false);
            out->cycleActive        = (cycling != false);
            out->cycleValid         = true;
            out->cycleStartMusic    = (double)cycleStart;
            out->cycleEndMusic      = (double)cycleEnd;
            out->projectTimeSamples = (int64_t)sample;
        }
    }

    if (cb->musicalTimeLocationProc != NULL) {
        UInt32  offset      = 0;
        Float32 numerator   = 0.0f;    // a time signature's top half is a FLOAT here, its bottom an int
        UInt32  denominator = 0;
        Float64 downBeat    = 0.0;

        if (cb->musicalTimeLocationProc(cb->hostUserData, &offset, &numerator,
                                        &denominator, &downBeat) == noErr) {
            out->valid              = true;
            out->barPositionValid   = true;
            out->barPositionMusic   = (double)downBeat;
            out->timeSigValid       = (numerator > 0.0f) && (denominator > 0u);
            out->timeSigNumerator   = (int32_t)(numerator + 0.5f);
            out->timeSigDenominator = (int32_t)denominator;
        }
    }
}

// ONE BLOCK OF THE PLUG-IN into the channels given: the input pulled, then where the block is, what
// happened in it, and the audio - the same order as the VST3 wrapper's process().
static uint32_t latency_samples(const tSynthLibAu * au) {
    return ((au->inst != NULL) && (au->desc->cb.latencySamples != NULL)) ? au->desc->cb.latencySamples(au->inst) : 0u;
}

static bool offline_render(const tSynthLibAu * au, const AudioUnitRenderActionFlags * flags) {
    return au->offline || ((flags != NULL) && ((*flags & kAudioOfflineUnitRenderAction_Render) != 0u));
}

// notes §17: the block's MIDI to the host, in the one list its callback takes
static void send_midi_out(tSynthLibAu * au, const AudioTimeStamp * inTimeStamp) {
    static _Thread_local union {
        MIDIPacketList list;
        uint8_t        room[sizeof(MIDIPacketList) + (MIDI_OUT_SIZE * 24u)];    // a packet of three bytes takes 16
    }            to;
    MIDIPacket * packet = &to.list.packet[0];

    if ((au->midiOutCount == 0u) || (au->midiOutTo.midiOutputCallback == NULL)) {
        au->midiOutCount = 0u;
        return;
    }
    to.list.numPackets = au->midiOutCount;

    for (uint32_t i = 0; i < au->midiOutCount; i++) {
        packet->timeStamp = au->midiOut[i].offset;    // frames into the block, not a time
        packet->length    = au->midiOut[i].length;
        memcpy(packet->data, au->midiOut[i].bytes, au->midiOut[i].length);
        packet            = MIDIPacketNext(packet);
    }

    au->midiOutCount   = 0u;
    (void)au->midiOutTo.midiOutputCallback(au->midiOutTo.userData, inTimeStamp, 0, &to.list);
}

static void run_block(tSynthLibAu * au, AudioUnitRenderActionFlags * ioActionFlags, const AudioTimeStamp * inTimeStamp,
                      UInt32 inNumberFrames, float ** channels, uint32_t numChannels) {
    const tSynthLibPluginDesc * d        = au->desc;
    // A FAILED PULL IS NOT A FAILED RENDER. The plug-in is told nothing arrived - numIn stays 0 -
    // and produces whatever it produces with no input, which for every plug-in here
    // is exactly what it produces anyway.
    uint32_t                    numIn    = pull_inputs(au, ioActionFlags, inTimeStamp, inNumberFrames);
    tSynthLibTransport          transport;

    fill_transport(au, inTimeStamp, &transport);
    tMidiOutAu       = (d->wantsMidiOut == true) ? au : NULL;
    au->midiOutCount = 0u;

    if (d->cb.blockBegin != NULL) {
        d->cb.blockBegin(au->inst, inNumberFrames, &transport);
    }
    drain_events(au, inNumberFrames);

    // notes §16: bypassed, an effect's input goes through and every other output bus is silent. The plug-in still hears
    // where the block is and what changed in it, above
    bool                        bypassed = au->bypassed;
    double                      now      = (double)AudioConvertHostTimeToNanos(AudioGetCurrentHostTime()) * 1e-9;
    bool                        placed   = (inTimeStamp != NULL) && ((inTimeStamp->mFlags & kAudioTimeStampSampleTimeValid) != 0u);
    const float * const *       in       = (numIn > 0u) ? au->inputChannels : NULL;

    if (synthlib_on_off_called(&au->onOff, now, inNumberFrames, offline_render(au, ioActionFlags), placed, placed ? inTimeStamp->mSampleTime : 0.0)) {
        synthlib_log_line("au render again after a pause: fading in\n");
    }
    bool                        runs     = synthlib_on_off_runs(&au->onOff, bypassed, in, numIn, inNumberFrames);

    if (runs && (d->cb.process != NULL)) {
        d->cb.process(au->inst, synthlib_on_off_input(&au->onOff, bypassed, in, numIn, inNumberFrames), numIn, channels, numChannels, inNumberFrames, &transport);
    }

    if (synthlib_on_off_apply(&au->onOff, bypassed, runs, channels, numChannels, output_channels(d), inNumberFrames, latency_samples(au))
        && d->wantsBypass) {
        synthlib_plugin_silence(d, au->inst);
    }
    tMidiOutAu = NULL;
    send_midi_out(au, inTimeStamp);
}

static OSStatus ensure_bus_buffer(tSynthLibAu * au, UInt32 frames) {
    const tSynthLibPluginDesc * d     = au->desc;
    uint32_t                    total = all_output_channels(d);

    if (au->busCapacity >= frames) {
        return noErr;
    }
    float *                     block = (float *)realloc(au->busSamples, (size_t)frames * total * sizeof(float));

    if (block == NULL) {
        return kAudioUnitErr_FailedInitialization;
    }
    au->busSamples  = block;
    au->busCapacity = frames;

    for (uint32_t c = 0; c < total; c++) {
        au->busChannels[c] = au->busSamples + ((size_t)c * frames);
    }

    return noErr;
}

// notes §13
static OSStatus render_bus(tSynthLibAu * au, AudioUnitRenderActionFlags * ioActionFlags,
                           const AudioTimeStamp * inTimeStamp, UInt32 inBusNumber,
                           UInt32 inNumberFrames, AudioBufferList * ioData) {
    const tSynthLibPluginDesc * d         = au->desc;
    bool                        timeValid = (inTimeStamp != NULL) && ((inTimeStamp->mFlags & kAudioTimeStampSampleTimeValid) != 0u);
    bool                        fresh     = (au->busValid == false) || (au->busFrames != inNumberFrames)
                                            || (timeValid ? (au->busTime != inTimeStamp->mSampleTime) : (inBusNumber == 0u));

    if (fresh) {
        OSStatus err = ensure_bus_buffer(au, inNumberFrames);

        if (err != noErr) {
            return err;
        }
        run_block(au, ioActionFlags, inTimeStamp, inNumberFrames, au->busChannels, all_output_channels(d));
        au->busValid  = true;
        au->busFrames = inNumberFrames;
        au->busTime   = timeValid ? inTimeStamp->mSampleTime : 0.0;
    }
    uint32_t                    first     = first_channel_of(d, inBusNumber);

    for (uint32_t c = 0; c < d->outputs[inBusNumber].channels; c++) {
        AudioBuffer * buffer = &ioData->mBuffers[c];

        if (buffer->mData == NULL) {   // the host wants ours: it reads the block where it lies
            buffer->mData = au->busChannels[first + c];
        } else {
            memcpy(buffer->mData, au->busChannels[first + c], (size_t)inNumberFrames * sizeof(float));
        }
        buffer->mDataByteSize   = inNumberFrames * (UInt32)sizeof(float);
        buffer->mNumberChannels = 1;
    }

    return noErr;
}

static OSStatus render(void * self, AudioUnitRenderActionFlags * ioActionFlags,
                       const AudioTimeStamp * inTimeStamp, UInt32 inBusNumber,
                       UInt32 inNumberFrames, AudioBufferList * ioData) {
    tSynthLibAu *               au       = (tSynthLibAu *)self;
    const tSynthLibPluginDesc * d        = au->desc;
    AudioUnitRenderActionFlags  flags    = (ioActionFlags != NULL) ? *ioActionFlags : 0;
    uint32_t                    channels = (inBusNumber < d->numOutputs) ? d->outputs[inBusNumber].channels : 0u;
    OSStatus                    err      = noErr;

    if (au->initialized == false) {
        au->lastRenderError = kAudioUnitErr_Uninitialized;
        return kAudioUnitErr_Uninitialized;
    }

    if ((ioData == NULL) || (inBusNumber >= d->numOutputs)) {
        au->lastRenderError = kAudioUnitErr_InvalidElement;
        return kAudioUnitErr_InvalidElement;
    }

    if (inNumberFrames > au->maxFrames) {
        au->lastRenderError = kAudioUnitErr_TooManyFramesToProcess;
        return kAudioUnitErr_TooManyFramesToProcess;
    }

    if (ioData->mNumberBuffers < channels) {
        au->lastRenderError = kAudioUnitErr_FormatNotSupported;
        return kAudioUnitErr_FormatNotSupported;
    }

    // Pre-render notifications, which is how a host taps the signal ahead of us.
    for (UInt32 i = 0; i < au->renderNotifyCount; i++) {
        AudioUnitRenderActionFlags f = flags | kAudioUnitRenderAction_PreRender;

        au->renderNotify[i].proc(au->renderNotify[i].userData, &f, inTimeStamp,
                                 inBusNumber, inNumberFrames, ioData);
    }

    if (d->numOutputs > 1u) {
        err = render_bus(au, ioActionFlags, inTimeStamp, inBusNumber, inNumberFrames, ioData);

        if (err != noErr) {
            au->lastRenderError = err;
            return err;
        }
    } else {
        // A HOST MAY HAND OVER NULL BUFFERS and expect us to supply our own. That is legal, and a
        // plug-in that dereferences them crashes the host rather than the other way round - so an
        // internal block stands in and the pointers are written back for the host to read.
        for (UInt32 c = 0; c < channels; c++) {
            if (ioData->mBuffers[c].mData == NULL) {
                err                                 = ensure_owned_buffer(au, inNumberFrames);

                if (err != noErr) {
                    au->lastRenderError = err;
                    return err;
                }
                ioData->mBuffers[c].mData           = au->ownedSamples + ((size_t)c * au->ownedFrames);
                ioData->mBuffers[c].mDataByteSize   = inNumberFrames * (UInt32)sizeof(float);
                ioData->mBuffers[c].mNumberChannels = 1;
            }
            au->channels[c] = (float *)ioData->mBuffers[c].mData;
        }
        run_block(au, ioActionFlags, inTimeStamp, inNumberFrames, au->channels, channels);
    }

    // NOT SILENT, and saying so matters: the flag arrives set on some hosts, and leaving it set
    // tells the host it may skip everything downstream of us.
    if (ioActionFlags != NULL) {
        *ioActionFlags &= (AudioUnitRenderActionFlags) ~kAudioUnitRenderAction_OutputIsSilence;
    }

    for (UInt32 i = 0; i < au->renderNotifyCount; i++) {
        AudioUnitRenderActionFlags f = flags | kAudioUnitRenderAction_PostRender;

        au->renderNotify[i].proc(au->renderNotify[i].userData, &f, inTimeStamp,
                                 inBusNumber, inNumberFrames, ioData);
    }

    au->lastRenderError = noErr;
    return noErr;
}

// synthlibFpu.h notes §1
static OSStatus au_render(void * self, AudioUnitRenderActionFlags * ioActionFlags,
                          const AudioTimeStamp * inTimeStamp, UInt32 inBusNumber,
                          UInt32 inNumberFrames, AudioBufferList * ioData) {
    uintptr_t fp  = synthlib_fpu_flush_denormals();
    OSStatus  err = render(self, ioActionFlags, inTimeStamp, inBusNumber, inNumberFrames, ioData);

    synthlib_fpu_restore(fp);
    return err;
}

static OSStatus au_reset(void * self, AudioUnitScope scope, AudioUnitElement element) {
    tSynthLibAu *               au = (tSynthLibAu *)self;
    const tSynthLibPluginDesc * d  = au->desc;

    (void)scope;
    (void)element;

    au->busValid = false;

    if ((au->inst != NULL) && (d->cb.reset != NULL)) {
        d->cb.reset(au->inst);
    }
    return noErr;
}

// ------------------------------------------------------------------------------------------------
// Lifecycle
// ------------------------------------------------------------------------------------------------

static OSStatus au_initialize(void * self) {
    tSynthLibAu *               au = (tSynthLibAu *)self;
    const tSynthLibPluginDesc * d  = au->desc;

    if (au->inst == NULL) {
        return kAudioUnitErr_FailedInitialization;
    }
    au->busValid = false;

    if (d->cb.setSampleRate != NULL) {
        d->cb.setSampleRate(au->inst, au->sampleRate);
    }
    send_prepare(au);
    synthlib_on_off_prepare(&au->onOff, au->sampleRate, d->isInstrument ? 0u : input_channels(d), latency_samples(au), au->maxFrames);

    // GOING ACTIVE IS WHERE THE ENGINE STARTS, not where the instance was made - see the note on
    // setActive in synthlibPlugin.h. Doing this at construction time is the mistake that had the
    // VST3 build render silence from a perfectly good patch.
    if (d->cb.setActive != NULL) {
        d->cb.setActive(au->inst, true);
    }

    // AN AUDIO UNIT HAS NO setProcessing(): a host keeps a unit initialised for as long as it may
    // render, so initialisation is the nearest thing to "blocks are about to start arriving".
    if (d->cb.setProcessing != NULL) {
        d->cb.setProcessing(au->inst, true);
    } else if (d->cb.reset != NULL) {
        d->cb.reset(au->inst);
    }
    au->initialized = true;
    return noErr;
}

static OSStatus au_uninitialize(void * self) {
    tSynthLibAu *               au = (tSynthLibAu *)self;
    const tSynthLibPluginDesc * d  = au->desc;

    au->initialized = false;

    if ((au->inst != NULL) && (d->cb.setProcessing != NULL)) {
        d->cb.setProcessing(au->inst, false);
    }

    if ((au->inst != NULL) && (d->cb.setActive != NULL)) {
        d->cb.setActive(au->inst, false);
    }
    return noErr;
}

static AudioComponentMethod au_lookup_common(SInt16 selector) {
    switch (selector) {
        case kAudioUnitInitializeSelect:            return (AudioComponentMethod)au_initialize;

        case kAudioUnitUninitializeSelect:          return (AudioComponentMethod)au_uninitialize;

        case kAudioUnitGetPropertyInfoSelect:       return (AudioComponentMethod)au_get_property_info;

        case kAudioUnitGetPropertySelect:           return (AudioComponentMethod)au_get_property;

        case kAudioUnitSetPropertySelect:           return (AudioComponentMethod)au_set_property;

        case kAudioUnitAddPropertyListenerSelect:   return (AudioComponentMethod)au_add_property_listener;

        case kAudioUnitRemovePropertyListenerSelect: return (AudioComponentMethod)au_remove_property_listener;

        case kAudioUnitRemovePropertyListenerWithUserDataSelect:
            return (AudioComponentMethod)au_remove_property_listener_with_user_data;

        case kAudioUnitAddRenderNotifySelect:       return (AudioComponentMethod)au_add_render_notify;

        case kAudioUnitRemoveRenderNotifySelect:    return (AudioComponentMethod)au_remove_render_notify;

        case kAudioUnitGetParameterSelect:          return (AudioComponentMethod)au_get_parameter;

        case kAudioUnitSetParameterSelect:          return (AudioComponentMethod)au_set_parameter;

        case kAudioUnitScheduleParametersSelect:    return (AudioComponentMethod)au_schedule_parameters;

        case kAudioUnitRenderSelect:                return (AudioComponentMethod)au_render;

        case kAudioUnitResetSelect:                 return (AudioComponentMethod)au_reset;

        default:                                    return NULL;
    }
}

// notes §10
static AudioComponentMethod au_lookup_effect(SInt16 selector) {
    return au_lookup_common(selector);
}

static AudioComponentMethod au_lookup_music(SInt16 selector) {
    switch (selector) {
        case kMusicDeviceMIDIEventSelect: return (AudioComponentMethod)au_midi_event;

        case kMusicDeviceStartNoteSelect: return (AudioComponentMethod)au_start_note;

        case kMusicDeviceStopNoteSelect:  return (AudioComponentMethod)au_stop_note;

        default:                          return au_lookup_common(selector);
    }
}

static OSStatus au_open(void * self, AudioComponentInstance ci) {
    tSynthLibAu *               au = (tSynthLibAu *)self;
    const tSynthLibPluginDesc * d  = au->desc;

    au->ci = ci;

    if (d->cb.create != NULL) {
        au->inst = d->cb.create(d);
        synthlib_undo_attach(au->inst, d->cb.getState, d->cb.setState);   // synthlibUndo notes §6
    }

    if (au->inst == NULL) {
        return kAudioUnitErr_FailedInitialization;
    }

    if (d->cb.initialize != NULL) {
        d->cb.initialize(au->inst);
    }

    // THE PARAMETER STORE IS BUILT NOW, with an instance to ask, and every value starts at its
    // default - a parameter left at zero that means "full bend down" is a plug-in reporting a state
    // it is not in.
    if (synthlib_params_init(&au->params, d, au->inst) == false) {
        return kAudioUnitErr_FailedInitialization;
    }
    register_au(au);
    return noErr;
}

static OSStatus au_close(void * self) {
    tSynthLibAu *               au = (tSynthLibAu *)self;
    const tSynthLibPluginDesc * d  = au->desc;

    // OUT OF THE TABLE FIRST, so nothing the plug-in posted to the main thread finds a unit that is
    // going.
    unregister_au(au);

    if (au->inst != NULL) {
        if (d->cb.terminate != NULL) {
            d->cb.terminate(au->inst);
        }

        synthlib_undo_forget(au->inst);

        if (d->cb.destroy != NULL) {
            d->cb.destroy(au->inst);
        }
        au->inst = NULL;
    }

    if (au->currentPreset.presetName != NULL) {
        CFRelease(au->currentPreset.presetName);
    }
    synthlib_params_free(&au->params);
    synthlib_on_off_free(&au->onOff);
    free(au->channels);
    free(au->ownedSamples);
    free(au->busChannels);
    free(au->busSamples);
    free(au->inputSamples);
    free(au->inputList);
    free(au->inputChannels);

    // THE FACTORY'S ALLOCATION IS FREED HERE AND NOWHERE ELSE. `self` IS that allocation - the
    // interface is its first member - so this is the last line that may touch it.
    free(au);
    return noErr;
}

// ------------------------------------------------------------------------------------------------
// What the plug-in may ask of us
// ------------------------------------------------------------------------------------------------

typedef struct {
    void *   inst;
    uint32_t id;
    double   value;
    int      kind;         // what to tell the host - see deliver_to_host()
} tHostPost;

enum {
    eHostPostEdit,
    eHostPostLatency,
    eHostPostTitles
};

// ON THE MAIN THREAD, and possibly some time after the plug-in asked - so the unit is found again
// here, from scratch. If it has been closed in the meantime there is nobody left to tell.
static void deliver_to_host(void * ctx) {
    tHostPost *   post = (tHostPost *)ctx;
    tSynthLibAu * au   = au_for(post->inst);

    if (au != NULL) {
        if (post->kind == eHostPostLatency) {
            notify_listeners(au, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0);
        } else if (post->kind == eHostPostTitles) {
            notify_listeners(au, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0);
        } else {
            apply_param(au, (AudioUnitParameterID)post->id, post->value);

            // BEGIN, CHANGE, END, as one gesture - the Audio Unit spelling of VST3's
            // beginEdit/performEdit/endEdit, and what lets a host record the move as automation
            // rather than watch a value appear from nowhere.
            AudioUnitEvent event;

            memset(&event, 0, sizeof(event));
            event.mArgument.mParameter.mAudioUnit   = au->ci;
            event.mArgument.mParameter.mParameterID = (AudioUnitParameterID)post->id;
            event.mArgument.mParameter.mScope       = kAudioUnitScope_Global;
            event.mArgument.mParameter.mElement     = 0;

            event.mEventType                        = kAudioUnitEvent_BeginParameterChangeGesture;
            AUEventListenerNotify(NULL, NULL, &event);

            event.mEventType                        = kAudioUnitEvent_ParameterValueChange;
            AUEventListenerNotify(NULL, NULL, &event);

            event.mEventType                        = kAudioUnitEvent_EndParameterChangeGesture;
            AUEventListenerNotify(NULL, NULL, &event);
        }
    }
    free(post);
}

static void post_to_host(void * inst, uint32_t id, double value, int kind) {
    tHostPost * post;

    if (inst == NULL) {
        return;
    }
    post        = (tHostPost *)malloc(sizeof(tHostPost));

    if (post == NULL) {
        return;
    }
    post->inst  = inst;
    post->id    = id;
    post->value = synthlib_param_clamp(value);
    post->kind  = kind;
    synthlib_run_on_main(deliver_to_host, post);
}

void synthlib_au_param_edited(void * inst, uint32_t id, double normalized) {
    post_to_host(inst, id, normalized, eHostPostEdit);
}

void synthlib_au_latency_changed(void * inst) {
    post_to_host(inst, 0u, 0.0, eHostPostLatency);
}

static void synthlib_au_param_titles_changed(void * inst) {
    post_to_host(inst, 0u, 0.0, eHostPostTitles);
}

double synthlib_au_param_value(void * inst, uint32_t id) {
    tSynthLibAu * au = au_for(inst);

    return (au != NULL) ? synthlib_params_get(&au->params, id) : 0.0;
}

// AN AUDIO UNIT IS ONE OBJECT, so there is no channel to cross - the message goes straight to the
// callback. VST3 needs IConnectionPoint and an IMessage the host has to allocate; here the two
// halves the message was invented to join are the same pointer.
bool synthlib_au_send_message(void * inst, const char * id, int64_t value) {
    tSynthLibAu * au = au_for(inst);

    if ((au == NULL) || (au->desc->cb.message == NULL) || (id == NULL)) {
        return false;
    }
    au->desc->cb.message(inst, id, value);
    return true;
}

// notes §11
bool synthlib_au_view_resize(void * inst, double width, double height);   // synthlibPluginAuView.m

bool synthlib_au_request_resize(void * inst, double width, double height) {
    return synthlib_au_view_resize(inst, width, height);
}

// ------------------------------------------------------------------------------------------------
// The factory - the one exported symbol, named in the .component's Info.plist
// ------------------------------------------------------------------------------------------------

static const tSynthLibPluginFormat gAuFormat;

__attribute__((visibility("default")))

AudioComponentPlugInInterface * SynthLibAUFactory(const AudioComponentDescription * inDesc) {
    synthlib_plugin_set_format(&gAuFormat);

    // WHICH OF OUR PLUG-INS THIS IS. macOS names it by subtype, out of our own Info.plist.
    const tSynthLibPluginDesc * d           = (inDesc != NULL) ? variant_for(inDesc->componentSubType)
                                                     : &variants()->variants[0];

    if (d == NULL) {
        return NULL;
    }
    uint32_t                    outChannels = output_channels(d);
    uint32_t                    inChannels  = all_input_channels(d);

    if ((outChannels == 0u) || (d->numInputs > MAX_IN_BUSES)) {
        return NULL;
    }
    tSynthLibAu *               au          = (tSynthLibAu *)calloc(1, sizeof(tSynthLibAu));

    if (au == NULL) {
        return NULL;
    }
    au->iface.Open     = au_open;
    au->iface.Close    = au_close;
    au->iface.Lookup   = ((d->isInstrument == true) || (d->wantsMidiIn == true)) ? au_lookup_music
                                                                               : au_lookup_effect;
    au->iface.reserved = NULL;

    au->desc           = d;
    au->sampleRate     = 44100.0;
    au->maxFrames      = DEFAULT_MAX_FRAMES;
    au->channels       = (float **)calloc(outChannels, sizeof(float *));
    au->busChannels    = (float **)calloc(all_output_channels(d), sizeof(float *));
    atomic_init(&au->eventWrite, 0u);
    atomic_init(&au->eventRead, 0u);
    atomic_flag_clear(&au->eventProducer);

    if ((au->channels == NULL) || (au->busChannels == NULL)) {
        free(au->channels);
        free(au->busChannels);
        free(au);
        return NULL;
    }

    if (inChannels > 0u) {
        // One AudioBuffer more than the struct declares, per extra channel.
        size_t listBytes = sizeof(AudioBufferList) + ((size_t)(inChannels - 1u) * sizeof(AudioBuffer));

        au->inputList     = (AudioBufferList *)calloc(1, listBytes);
        au->inputChannels = (const float **)calloc(inChannels, sizeof(const float *));

        if ((au->inputList == NULL) || (au->inputChannels == NULL)) {
            free(au->inputList);
            free(au->inputChannels);
            free(au->channels);
            free(au->busChannels);
            free(au);
            return NULL;
        }
    }
    au->currentPreset.presetNumber = 0;
    au->currentPreset.presetName   = CFStringCreateCopy(NULL, CFSTR("Default"));

    // THE ADDRESS OF THE INTERFACE IS THE ADDRESS OF THE STRUCT, because it is the first member -
    // which is what lets every method cast its `self` straight back to a tSynthLibAu *.
    return &au->iface;
}

// notes §17: kept in offset order, which is how a host reads a packet list
bool synthlib_au_midi_out(void * inst, uint8_t status, uint8_t data1, uint8_t data2, uint32_t sampleOffset) {
    tSynthLibAu * au      = tMidiOutAu;

    if (  (au == NULL) || (au->inst != inst) || (au->midiOutTo.midiOutputCallback == NULL) || (au->midiOutCount >= MIDI_OUT_SIZE)
       || (status < 0x80u) || (status >= 0xF0u)) {
        return false;
    }
    tMidiOut      message = {sampleOffset, {status, data1 & 0x7Fu, data2 & 0x7Fu}, ((status & 0xE0u) == 0xC0u) ? 2u : 3u};
    uint32_t      at      = au->midiOutCount++;

    for ( ; (at > 0u) && (au->midiOut[at - 1u].offset > sampleOffset); at--) {
        au->midiOut[at] = au->midiOut[at - 1u];
    }

    au->midiOut[at] = message;
    return true;
}

static const tSynthLibPluginFormat gAuFormat = {
    .paramEdited        = synthlib_au_param_edited,
    .paramValue         = synthlib_au_param_value,
    .latencyChanged     = synthlib_au_latency_changed,
    .requestResize      = synthlib_au_request_resize,
    .sendMessage        = synthlib_au_send_message,
    .midiOut            = synthlib_au_midi_out,
    .paramTitlesChanged = synthlib_au_param_titles_changed
};
