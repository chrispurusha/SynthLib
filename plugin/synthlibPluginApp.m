/*
 * SynthLib - shared code for Chris Purusha's applications and plug-ins.
 *
 * Copyright (C) 2026 Chris Turner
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
// Notes: Docs/code-notes/synthlibPluginApp.md - "// notes §k" refers there.

#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AudioUnit.h>
#import <Cocoa/Cocoa.h>
#import <CoreMIDI/CoreMIDI.h>
#include <mach/mach_time.h>
#include <stdatomic.h>

#include "device.h"
#include "prefs.h"
#include "synthlibAuViewFactory.h"
#include "synthlibGlobals.h"
#include "synthlibHardwareNotes.h"
#include "synthlibPlugin.h"
#include "synthlibPluginApp.h"
#include "synthlibPluginAu.h"
#include "synthlibPluginFiles.h"
#include "synthlibUpdate.h"

#define MAX_FRAMES         (4096)
#define DEFAULT_TEMPO      (120.0)
#define TEMPO_MIN          (20.0)
#define TEMPO_MAX          (300.0)
#define DEFAULT_BUFFER     (256)
#define SAVE_EVERY_S       (30.0)
#define STATE_FILE         "App.state"
#define ALL_INPUTS         "*"

static const tSynthLibPluginDesc *    gDesc;
static const tSynthLibLibrarianDesc * gLibrarian;
static AudioUnit                      gUnit;          // the plug-in
static AudioUnit                      gOutput;

// ---- the transport the plug-in is told of - notes §2 ----------------------------------------------------------

static _Atomic double gTempo = DEFAULT_TEMPO;
static atomic_bool    gPlaying;
static atomic_bool    gRewind;
static double         gBeat;                          // the audio thread's, as are the rest
static double         gSamples;
static bool           gWasPlaying;
static bool           gChanged;
static double         gRate = 48000.0;

static void transport_begin(void) {
    bool playing = atomic_load(&gPlaying);

    gChanged    = (playing != gWasPlaying);
    gWasPlaying = playing;

    if (atomic_exchange(&gRewind, false)) {
        gBeat    = 0.0;
        gSamples = 0.0;
    }
}

static void transport_end(UInt32 frames) {
    if (gWasPlaying) {
        gBeat    += ((double)frames / gRate) * (atomic_load(&gTempo) / 60.0);
        gSamples += frames;
    }
}

static OSStatus beat_and_tempo(void * user, Float64 * beat, Float64 * tempo) {
    (void)user;

    if (beat != NULL) {
        *beat = gBeat;
    }

    if (tempo != NULL) {
        *tempo = atomic_load(&gTempo);
    }
    return noErr;
}

static OSStatus time_location(void * user, UInt32 * toNextBeat, Float32 * numerator, UInt32 * denominator, Float64 * downBeat) {
    (void)user;

    if (toNextBeat != NULL) {
        *toNextBeat = (UInt32)((ceil(gBeat) - gBeat) * 60.0 / atomic_load(&gTempo) * gRate);
    }

    if (numerator != NULL) {
        *numerator = 4.0f;
    }

    if (denominator != NULL) {
        *denominator = 4;
    }

    if (downBeat != NULL) {
        *downBeat = floor(gBeat / 4.0) * 4.0;
    }
    return noErr;
}

static OSStatus transport_state2(void * user, Boolean * playing, Boolean * recording, Boolean * changed, Float64 * sample, Boolean * cycling,
                                 Float64 * cycleStart, Float64 * cycleEnd) {
    (void)user;

    if (playing != NULL) {
        *playing = gWasPlaying;
    }

    if (recording != NULL) {
        *recording = false;
    }

    if (changed != NULL) {
        *changed = gChanged;
    }

    if (sample != NULL) {
        *sample = gSamples;
    }

    if (cycling != NULL) {
        *cycling = false;
    }

    if (cycleStart != NULL) {
        *cycleStart = 0.0;
    }

    if (cycleEnd != NULL) {
        *cycleEnd = 0.0;
    }
    return noErr;
}

static OSStatus transport_state(void * user, Boolean * playing, Boolean * changed, Float64 * sample, Boolean * cycling, Float64 * cycleStart,
                                Float64 * cycleEnd) {
    return transport_state2(user, playing, NULL, changed, sample, cycling, cycleStart, cycleEnd);
}

// ---- settings - notes §3 --------------------------------------------------------------------------------------

static const char * setting(const char * key, const char * otherwise) {
    return prefs_get_string_from(gDesc->name, key, otherwise);
}

static void set_setting(const char * key, const char * value) {
    prefs_set_string_in(gDesc->name, key, value);
}

static void set_setting_number(const char * key, double value) {
    char text[32];

    snprintf(text, sizeof(text), "%g", value);
    set_setting(key, text);
}

// ---- audio - notes §4 -----------------------------------------------------------------------------------------

static AudioStreamBasicDescription stereo_format(double rate) {
    return (AudioStreamBasicDescription){
               .mSampleRate       = rate,
               .mFormatID         = kAudioFormatLinearPCM,
               .mFormatFlags      = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved,
               .mBytesPerPacket   = sizeof(float),
               .mFramesPerPacket  = 1,
               .mBytesPerFrame    = sizeof(float),
               .mChannelsPerFrame = 2,
               .mBitsPerChannel   = 32,
    };
}

// notes §4: a drum sent to an output of its own, on top of the main mix; the wrapper has them all from the one block
static void add_other_outputs(const AudioTimeStamp * when, UInt32 frames, AudioBufferList * out) {
    struct {
        AudioBufferList list;
        AudioBuffer     second;
    } own;

    for (UInt32 bus = 1; bus < gDesc->numOutputs; bus++) {
        AudioUnitRenderActionFlags flags    = 0;
        UInt32                     channels = gDesc->outputs[bus].channels;

        if ((channels < 1) || (channels > 2)) {
            continue;
        }
        memset(&own, 0, sizeof(own));
        own.list.mNumberBuffers = channels;

        for (UInt32 c = 0; c < channels; c++) {      // no buffer given: the wrapper lends its own
            own.list.mBuffers[c].mNumberChannels = 1;
            own.list.mBuffers[c].mDataByteSize   = frames * (UInt32)sizeof(float);
        }

        if (AudioUnitRender(gUnit, &flags, when, bus, frames, &own.list) != noErr) {
            continue;
        }

        for (UInt32 c = 0; c < out->mNumberBuffers; c++) {
            const float * from = own.list.mBuffers[(c < channels) ? c : 0].mData;
            float *       to   = out->mBuffers[c].mData;

            for (UInt32 i = 0; i < frames; i++) {
                to[i] += from[i];
            }
        }
    }
}

static OSStatus render(void * user, AudioUnitRenderActionFlags * flags, const AudioTimeStamp * when, UInt32 bus, UInt32 frames, AudioBufferList * out) {
    (void)user;
    (void)flags;
    (void)bus;

    AudioUnitRenderActionFlags own = 0;

    transport_begin();

    if (AudioUnitRender(gUnit, &own, when, 0, frames, out) != noErr) {
        for (UInt32 i = 0; i < out->mNumberBuffers; i++) {
            memset(out->mBuffers[i].mData, 0, out->mBuffers[i].mDataByteSize);
        }
    } else {
        add_other_outputs(when, frames, out);
    }
    transport_end(frames);
    return noErr;
}

static void audio_stop(void) {
    if (gOutput != NULL) {
        (void)AudioOutputUnitStop(gOutput);
        (void)AudioUnitUninitialize(gOutput);
        (void)AudioComponentInstanceDispose(gOutput);
        gOutput = NULL;
    }
}

// The device its settings name, or the system's
static AudioObjectID chosen_device(void) {
    tDeviceInfo                found;
    AudioObjectID              id   = kAudioObjectUnknown;
    UInt32                     size = sizeof(id);
    AudioObjectPropertyAddress at   = {kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    char                       uid[DEVICE_UID_LEN];

    snprintf(uid, sizeof(uid), "%s", setting("appOutput", ""));

    if ((uid[0] != '\0') && device_find(uid, false, &found)) {
        return found.id;
    }
    (void)AudioObjectGetPropertyData(kAudioObjectSystemObject, &at, 0, NULL, &size, &id);
    return id;
}

static NSString * audio_start(void) {
    AudioComponentDescription   hal     = {kAudioUnitType_Output, kAudioUnitSubType_HALOutput, kAudioUnitManufacturer_Apple, 0, 0};
    AudioComponent              found   = AudioComponentFindNext(NULL, &hal);
    AudioObjectID               device  = chosen_device();
    AURenderCallbackStruct      call    = {render, NULL};
    UInt32                      buffer  = (UInt32)atoi(setting("appBuffer", "0"));
    UInt32                      frames  = MAX_FRAMES;
    double                      rate    = device_sample_rate(device);
    AudioStreamBasicDescription format  = stereo_format(rate);

    audio_stop();

    if ((device == kAudioObjectUnknown) || (rate <= 0.0) || (found == NULL) || (AudioComponentInstanceNew(found, &gOutput) != noErr)) {
        return @"There is no audio output.";
    }
    (void)AudioUnitUninitialize(gUnit);
    gRate = rate;
    buffer = ((buffer >= 32) && (buffer <= MAX_FRAMES)) ? buffer : DEFAULT_BUFFER;

    bool ok = (AudioUnitSetProperty(gUnit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &format, sizeof(format)) == noErr)
              && (AudioUnitSetProperty(gUnit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &frames, sizeof(frames)) == noErr)
              && (AudioUnitInitialize(gUnit) == noErr);

    if (!ok) {
        audio_stop();
        return [NSString stringWithFormat:@"%s cannot run at the output's sample rate, %.0f Hz.", gDesc->name, rate];
    }
    ok = (AudioUnitSetProperty(gOutput, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &device, sizeof(device)) == noErr)
         && (AudioUnitSetProperty(gOutput, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format, sizeof(format)) == noErr)
         && (AudioUnitSetProperty(gOutput, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &frames, sizeof(frames)) == noErr)
         && (AudioUnitSetProperty(gOutput, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &call, sizeof(call)) == noErr);
    (void)AudioUnitSetProperty(gOutput, kAudioDevicePropertyBufferFrameSize, kAudioUnitScope_Global, 0, &buffer, sizeof(buffer));   // its own, if it takes it

    if (!ok || (AudioUnitInitialize(gOutput) != noErr) || (AudioOutputUnitStart(gOutput) != noErr)) {
        audio_stop();
        return @"The audio output could not be started.";
    }
    return nil;
}

// ---- MIDI in - notes §5 ---------------------------------------------------------------------------------------

static MIDIClientRef gMidi;
static MIDIPortRef   gMidiIn;
static atomic_int    gChannel;                        // 0 all, or 1-16
static atomic_uint   gInstrument;                     // the source the linked instrument is on

static uint32_t message_length(uint8_t status) {
    uint8_t kind = status & 0xF0;

    return ((kind == 0xC0) || (kind == 0xD0)) ? 2 : 3;
}

// notes §5: MIDI 1 bytes; running status does not cross a packet, and SysEx is hardwareLink's own to hear
static void midi_bytes(const uint8_t * m, uint32_t length, bool instrument) {
    uint8_t status  = 0;
    uint8_t data[2] = {0, 0};
    uint32_t have   = 0;
    int     channel = atomic_load(&gChannel);

    for (uint32_t i = 0; i < length; i++) {
        if (m[i] >= 0xF8) {
            continue;
        }

        if (m[i] >= 0x80) {
            status = (m[i] < 0xF0) ? m[i] : 0;
            have   = 0;
            continue;
        }

        if (status == 0) {
            continue;
        }
        data[have++] = m[i];

        if (have < (message_length(status) - 1)) {
            continue;
        }

        if (((channel == 0) || (channel == ((status & 0x0F) + 1))) && !(instrument && synthlib_hardware_notes_playing())) {
            (void)MusicDeviceMIDIEvent(gUnit, status, data[0], (have > 1) ? data[1] : 0, 0);
        }
        have    = 0;
        data[1] = 0;
    }
}

static void midi_received(const MIDIPacketList * list, void * user, void * source) {
    const MIDIPacket * packet = &list->packet[0];

    (void)user;

    for (UInt32 i = 0; i < list->numPackets; i++) {
        midi_bytes(packet->data, packet->length, (source != NULL) && ((uint32_t)(uintptr_t)source == atomic_load(&gInstrument)));
        packet = MIDIPacketNext(packet);
    }
}

static NSString * endpoint_name(MIDIEndpointRef end) {
    CFStringRef name = NULL;

    (void)MIDIObjectGetStringProperty(end, kMIDIPropertyDisplayName, &name);
    return (name != NULL) ? (__bridge_transfer NSString *)name : @"";
}

// Every source, or the one chosen, connected; safe to call again when the system's list changes
static void midi_connect(void) {
    NSString * wanted     = [NSString stringWithUTF8String:setting("appMidiInput", ALL_INPUTS)];
    int        instrument = (gLibrarian != NULL) ? hardware_link_input_index() : -1;

    atomic_store(&gInstrument, (instrument >= 0) ? (unsigned)MIDIGetSource((ItemCount)instrument) : 0u);

    for (ItemCount i = 0; i < MIDIGetNumberOfSources(); i++) {
        MIDIEndpointRef source = MIDIGetSource(i);
        NSString *      name   = endpoint_name(source);

        (void)MIDIPortDisconnectSource(gMidiIn, source);

        if ([wanted isEqualToString:@ALL_INPUTS] || [wanted isEqualToString:name]) {
            (void)MIDIPortConnectSource(gMidiIn, source, (void *)(uintptr_t)source);
        }
    }
}

static void midi_start(void) {
    MIDIEndpointRef own  = 0;
    NSString *      name = [NSString stringWithUTF8String:gDesc->name];

    (void)MIDIClientCreateWithBlock((__bridge CFStringRef)[name stringByAppendingString:@" app"], &gMidi, ^(const MIDINotification * what) {
        if (what->messageID == kMIDIMsgSetupChanged) {
            midi_connect();
        }
    });
    (void)MIDIInputPortCreate(gMidi, CFSTR("In"), midi_received, NULL, &gMidiIn);
    (void)MIDIDestinationCreate(gMidi, (__bridge CFStringRef)name, midi_received, NULL, &own);   // for another program to play it
    midi_connect();
}

static void all_notes_off(void) {
    for (UInt32 channel = 0; channel < 16; channel++) {
        (void)MusicDeviceMIDIEvent(gUnit, 0xB0 | channel, 64, 0, 0);
        (void)MusicDeviceMIDIEvent(gUnit, 0xB0 | channel, 123, 0, 0);
    }
}

// ---- the sound it was left with - notes §6 --------------------------------------------------------------------

static NSString * state_path(void) {
    char path[1024];

    return [NSString stringWithUTF8String:synthlib_plugin_settings_path(gDesc->name, STATE_FILE, path, sizeof(path))];
}

static void save_state(void) {
    static NSData * saved;
    CFPropertyListRef info = NULL;
    UInt32            size = sizeof(info);

    if ((AudioUnitGetProperty(gUnit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &info, &size) != noErr) || (info == NULL)) {
        return;
    }
    NSData * data = [NSPropertyListSerialization dataWithPropertyList:(__bridge_transfer id)info format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil];

    if ((data == nil) || [data isEqualToData:saved]) {
        return;
    }
    [[NSFileManager defaultManager] createDirectoryAtPath:[state_path() stringByDeletingLastPathComponent] withIntermediateDirectories:YES attributes:nil error:nil];

    if ([data writeToFile:state_path() atomically:YES]) {
        saved = data;
    }
}

static void restore_state(void) {
    NSData * data = [NSData dataWithContentsOfFile:state_path()];
    id       info = (data != nil) ? [NSPropertyListSerialization propertyListWithData:data options:0 format:NULL error:nil] : nil;

    if ([info isKindOfClass:[NSDictionary class]]) {
        CFPropertyListRef list = (__bridge CFPropertyListRef)info;

        (void)AudioUnitSetProperty(gUnit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &list, sizeof(list));
    }
}

// ---- the plug-in - notes §1 -----------------------------------------------------------------------------------

static bool make_unit(void) {
    AudioComponentDescription d    = {gDesc->isInstrument ? kAudioUnitType_MusicDevice : kAudioUnitType_Effect, gDesc->auSubType, gDesc->auManufacturer, 0, 0};
    NSString *                name = [NSString stringWithFormat:@"%s: %s (app)", gDesc->vendor, gDesc->name];
    AudioComponent            own  = AudioComponentRegister(&d, (__bridge CFStringRef)name, 1, SynthLibAUFactory);
    HostCallbackInfo          host = {NULL, beat_and_tempo, time_location, transport_state, transport_state2};

    if ((own == NULL) || (AudioComponentInstanceNew(own, &gUnit) != noErr)) {
        return false;
    }
    (void)AudioUnitSetProperty(gUnit, kAudioUnitProperty_HostCallbacks, kAudioUnitScope_Global, 0, &host, sizeof(host));
    return true;
}

static void * unit_instance(void) {
    tSynthLibAuHandle handle = {NULL, NULL};
    UInt32            size   = sizeof(handle);

    (void)AudioUnitGetProperty(gUnit, kSynthLibAuProperty_Instance, kAudioUnitScope_Global, 0, &handle, &size);
    return handle.inst;
}

// ---- the application ------------------------------------------------------------------------------------------

@interface SynthLibAppDelegate : NSObject<NSApplicationDelegate, NSWindowDelegate, NSMenuDelegate, NSTextFieldDelegate>
@property (strong) NSWindow *    window;
@property (strong) NSWindow *    librarianWindow;
@property (strong) NSButton *    playButton;
@property (strong) NSTextField * tempoField;
@property (strong) NSTimer *     saver;
@property (strong) NSMenu *      outputMenu;
@property (strong) NSMenu *      inputMenu;
@property (assign) double        openedRate;
@property (assign) AudioObjectID openedDevice;
@end

@implementation SynthLibAppDelegate

- (void)say:(NSString *)message {
    synthlib_update_native_dialog(gDesc->name, [message UTF8String], "OK", NULL, NULL, NULL);
}

- (void)startAudio {
    NSString * problem = audio_start();

    self.openedDevice = chosen_device();
    self.openedRate   = device_sample_rate(self.openedDevice);

    if (problem != nil) {
        [self say:[problem stringByAppendingString:@" Choose another in the Audio menu."]];
    }
}

// notes §4: the system's output changed, or its rate
- (void)audioMayHaveChanged {
    AudioObjectID device = chosen_device();
    double        rate   = device_sample_rate(device);

    if (((device != self.openedDevice) || (rate != self.openedRate)) && (device != kAudioObjectUnknown)) {
        self.openedDevice = device;
        self.openedRate   = rate;
        (void)audio_start();
    }
}

- (void)setPlaying:(BOOL)playing {
    if (playing) {
        atomic_store(&gRewind, true);
    }
    atomic_store(&gPlaying, playing);
    self.playButton.title = playing ? @"Stop" : @"Play";
}

- (void)togglePlay:(id)sender {
    (void)sender;
    [self setPlaying:!atomic_load(&gPlaying)];
}

- (void)panic:(id)sender {
    (void)sender;
    [self setPlaying:NO];
    all_notes_off();
}

- (void)tempoEntered:(id)sender {
    (void)sender;
    [self takeTempo:[self.tempoField doubleValue]];
    [self.window makeFirstResponder:nil];
}

- (void)takeTempo:(double)tempo {
    if (tempo > 0.0) {
        tempo = fmin(fmax(tempo, TEMPO_MIN), TEMPO_MAX);
        atomic_store(&gTempo, tempo);
        set_setting_number("appTempo", tempo);
    }
    self.tempoField.stringValue = [NSString stringWithFormat:@"%g", atomic_load(&gTempo)];
}

- (void)editTempo:(id)sender {
    (void)sender;
    [self.window makeKeyAndOrderFront:nil];
    [self.window makeFirstResponder:self.tempoField];
}

- (void)chooseOutput:(NSMenuItem *)item {
    set_setting("appOutput", [item.representedObject UTF8String]);
    [self startAudio];
}

- (void)chooseBuffer:(NSMenuItem *)item {
    set_setting_number("appBuffer", (double)item.tag);
    [self startAudio];
}

- (void)chooseInput:(NSMenuItem *)item {
    set_setting("appMidiInput", [item.representedObject UTF8String]);
    all_notes_off();
    midi_connect();
}

- (void)chooseChannel:(NSMenuItem *)item {
    atomic_store(&gChannel, (int)item.tag);
    set_setting_number("appMidiChannel", (double)item.tag);
    all_notes_off();
}

- (void)showLibrarian:(id)sender {
    (void)sender;

    if (self.librarianWindow == nil) {
        NSRect frame = NSMakeRect(0, 0, SYNTHLIB_LIBRARIAN_W, SYNTHLIB_LIBRARIAN_H);

        self.librarianWindow                    = [[NSWindow alloc] initWithContentRect:frame
                                                   styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
                                                              | NSWindowStyleMaskResizable)
                                                   backing:NSBackingStoreBuffered
                                                   defer:NO];
        self.librarianWindow.releasedWhenClosed = NO;
        self.librarianWindow.title              = [NSString stringWithFormat:@"%s Librarian", gDesc->name];
        self.librarianWindow.contentAspectRatio = frame.size;
        self.librarianWindow.contentMinSize     = NSMakeSize(frame.size.width * 0.7, frame.size.height * 0.7);
        self.librarianWindow.contentView        = (__bridge_transfer NSView *)synthlib_librarian_view_create(gLibrarian, gDesc, unit_instance());
        [self.librarianWindow center];
        [self.librarianWindow setFrameAutosaveName:@"Librarian"];
    }
    [self.librarianWindow makeKeyAndOrderFront:nil];
}

- (void)librarianHelp:(id)sender {
    (void)sender;
    synthlib_update_native_dialog("Using the Librarian",
                                  "Left: the sounds in the instrument's memory. Right: the presets on this computer. MIDI has to run both ways, on the "
                                  "port chosen in the main window's menu.\n\n"
                                  "Read Bank or Read All shows what the instrument holds. Drag sounds across, or use Copy; drag one place onto another to "
                                  "change them over. Double-click a sound to load it in the editor.\n\n"
                                  "Nothing you do on the left reaches the instrument until you press Write. That reads the places again, saves what is there "
                                  "to a file, asks you, writes, and reads back to check. Turn the instrument's Memory Protect off first.\n\n"
                                  "To undo a write, open the newest file in the Backups folder, beside the presets, with Open File, and write again.",
                                  "OK", NULL, NULL, NULL);
}

- (void)checkForUpdates:(id)sender {
    (void)sender;
    synthlib_update_check_now();
}

// ---- the menus that follow what is plugged in

- (NSMenuItem *)add:(NSString *)title to:(NSMenu *)menu action:(SEL)action value:(NSString *)value tag:(NSInteger)tag on:(BOOL)on {
    NSMenuItem * item = [menu addItemWithTitle:title action:action keyEquivalent:@""];

    item.target            = self;
    item.representedObject = value;
    item.tag               = tag;
    item.state             = on ? NSControlStateValueOn : NSControlStateValueOff;
    return item;
}

- (NSMenu *)flyout:(NSString *)title in:(NSMenu *)menu {
    NSMenu * out = [[NSMenu alloc] initWithTitle:title];

    [menu addItemWithTitle:title action:nil keyEquivalent:@""].submenu = out;
    return out;
}

- (void)fillOutput:(NSMenu *)menu {
    static tDeviceInfo list[DEVICE_MAX];
    static const int   kBuffers[] = {64, 128, 256, 512, 1024};
    NSString *         chosen     = [NSString stringWithUTF8String:setting("appOutput", "")];
    int                buffer     = atoi(setting("appBuffer", "0"));
    uint32_t           count      = device_enumerate(list, DEVICE_MAX);

    buffer = (buffer > 0) ? buffer : DEFAULT_BUFFER;
    [self add:@"System Output" to:menu action:@selector(chooseOutput:) value:@"" tag:0 on:[chosen length] == 0];
    [menu addItem:[NSMenuItem separatorItem]];

    for (uint32_t i = 0; i < count; i++) {
        if (list[i].outputChannels > 0) {
            NSString * uid = [NSString stringWithUTF8String:list[i].uid];

            [self add:[NSString stringWithUTF8String:list[i].name] to:menu action:@selector(chooseOutput:) value:uid tag:0 on:[uid isEqualToString:chosen]];
        }
    }

    [menu addItem:[NSMenuItem separatorItem]];
    NSMenu * sizes = [self flyout:@"Buffer Size" in:menu];

    for (size_t i = 0; i < (sizeof(kBuffers) / sizeof(kBuffers[0])); i++) {
        [self add:[NSString stringWithFormat:@"%d samples", kBuffers[i]] to:sizes action:@selector(chooseBuffer:) value:nil tag:kBuffers[i] on:kBuffers[i] == buffer];
    }
}

- (void)fillInput:(NSMenu *)menu {
    NSString * chosen   = [NSString stringWithUTF8String:setting("appMidiInput", ALL_INPUTS)];
    NSMenu *   channels = nil;

    [self add:@"All Inputs" to:menu action:@selector(chooseInput:) value:@ALL_INPUTS tag:0 on:[chosen isEqualToString:@ALL_INPUTS]];
    [menu addItem:[NSMenuItem separatorItem]];

    for (ItemCount i = 0; i < MIDIGetNumberOfSources(); i++) {
        NSString * name = endpoint_name(MIDIGetSource(i));

        [self add:name to:menu action:@selector(chooseInput:) value:name tag:0 on:[name isEqualToString:chosen]];
    }

    [menu addItem:[NSMenuItem separatorItem]];
    channels = [self flyout:@"Channel" in:menu];

    for (int i = 0; i <= 16; i++) {
        [self add:(i == 0) ? @"All" : [NSString stringWithFormat:@"%d", i] to:channels action:@selector(chooseChannel:) value:nil tag:i on:i == atomic_load(&gChannel)];
    }
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
    [menu removeAllItems];

    if (menu == self.outputMenu) {
        [self fillOutput:menu];
    } else {
        [self fillInput:menu];
    }
}

- (void)buildMenus {
    NSMenu * (^add)(NSString *) = ^(NSString * title) {
        NSMenuItem * item = [NSApp.mainMenu addItemWithTitle:title action:nil keyEquivalent:@""];

        item.submenu = [[NSMenu alloc] initWithTitle:title];
        return item.submenu;
    };
    NSString * name             = [NSString stringWithUTF8String:gDesc->name];

    NSApp.mainMenu            = [[NSMenu alloc] init];
    NSMenu *   menu             = add(@"");

    [menu addItemWithTitle:[@"About " stringByAppendingString:name] action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
    [menu addItemWithTitle:@"Check for Updates..." action:@selector(checkForUpdates:) keyEquivalent:@""].target = self;
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:[@"Hide " stringByAppendingString:name] action:@selector(hide:) keyEquivalent:@"h"];
    [menu addItemWithTitle:[@"Quit " stringByAppendingString:name] action:@selector(terminate:) keyEquivalent:@"q"];

    self.outputMenu           = add(@"Audio");
    self.outputMenu.delegate  = self;
    self.inputMenu            = add(@"MIDI");
    self.inputMenu.delegate   = self;

    menu                      = add(@"Play");

    if (gDesc->wantsTransport) {
        [menu addItemWithTitle:@"Play / Stop" action:@selector(togglePlay:) keyEquivalent:@"p"].target = self;
        [menu addItemWithTitle:@"Tempo" action:@selector(editTempo:) keyEquivalent:@"t"].target        = self;
        [menu addItem:[NSMenuItem separatorItem]];
    }
    [menu addItemWithTitle:@"All Notes Off" action:@selector(panic:) keyEquivalent:@"."].target = self;

    menu                      = add(@"Window");

    if (gLibrarian != NULL) {
        [menu addItemWithTitle:@"Librarian" action:@selector(showLibrarian:) keyEquivalent:@"l"].target = self;
        [menu addItemWithTitle:@"Using the Librarian" action:@selector(librarianHelp:) keyEquivalent:@""].target = self;
        [menu addItem:[NSMenuItem separatorItem]];
    }
    [menu addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [menu addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
}

// Play, the tempo and the librarian, at the right of the title bar
- (void)addTitleControls {
    NSStackView *                         row  = [[NSStackView alloc] init];
    NSTitlebarAccessoryViewController *   side = [[NSTitlebarAccessoryViewController alloc] init];

    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.spacing     = 8.0;
    row.edgeInsets  = NSEdgeInsetsMake(0.0, 0.0, 0.0, 10.0);

    if (gDesc->wantsTransport) {
        self.playButton                 = [NSButton buttonWithTitle:@"Play" target:self action:@selector(togglePlay:)];
        self.tempoField                 = [NSTextField textFieldWithString:[NSString stringWithFormat:@"%g", atomic_load(&gTempo)]];
        self.tempoField.target          = self;
        self.tempoField.action          = @selector(tempoEntered:);
        self.tempoField.alignment       = NSTextAlignmentRight;
        self.tempoField.controlSize     = NSControlSizeSmall;
        self.tempoField.refusesFirstResponder = NO;
        [self.tempoField.widthAnchor constraintEqualToConstant:52.0].active = YES;
        self.playButton.controlSize     = NSControlSizeSmall;
        [self.playButton.widthAnchor constraintEqualToConstant:54.0].active = YES;
        [row addArrangedSubview:self.playButton];
        [row addArrangedSubview:self.tempoField];
        [row addArrangedSubview:[NSTextField labelWithString:@"BPM"]];
    }

    if (gLibrarian != NULL) {
        NSButton * open = [NSButton buttonWithTitle:@"Librarian" target:self action:@selector(showLibrarian:)];

        open.controlSize = NSControlSizeSmall;
        [row addArrangedSubview:open];
    }

    if (row.arrangedSubviews.count == 0) {
        return;
    }
    [row setFrameSize:NSMakeSize(row.fittingSize.width, 28.0)];
    side.view            = row;
    side.layoutAttribute = NSLayoutAttributeRight;
    [self.window addTitlebarAccessoryViewController:side];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    NSView * editor = nil;

    (void)notification;

    if (!make_unit()) {
        [self say:@"The instrument could not be started."];
        return;
    }
    restore_state();
    editor           = synthlib_au_view_create(gUnit, NSZeroSize);
    self.window      = [[NSWindow alloc] initWithContentRect:(editor != nil) ? editor.frame : NSMakeRect(0, 0, 600, 400)
                        styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                        backing:NSBackingStoreBuffered
                        defer:NO];
    self.window.releasedWhenClosed = NO;
    self.window.title              = [NSString stringWithUTF8String:gDesc->name];
    self.window.delegate           = self;

    if (editor != nil) {
        [self limitsFrom:editor];
        self.window.contentView = editor;
        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(editorResized:) name:NSViewFrameDidChangeNotification object:editor];
        editor.postsFrameChangedNotifications = YES;
    }
    [self addTitleControls];
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
    [self.window makeFirstResponder:self.window.contentView];

    midi_start();
    [self startAudio];

    self.saver = [NSTimer scheduledTimerWithTimeInterval:1.0 repeats:YES block:^(NSTimer * timer) {
                      static int seconds;

                      (void)timer;
                      if (synthlib_quit_requested()) {   // Relaunch Now, after an update
                          [NSApp terminate:nil];
                          return;
                      }
                      [self audioMayHaveChanged];

                      if ((++seconds % (int)SAVE_EVERY_S) == 0) {
                          save_state();
                          midi_connect();     // the instrument's port may have been chosen since
                      }
                  }];
    [NSApp activateIgnoringOtherApps:YES];
}

// synthlibPlugin.h notes §25b: the window's shape and smallest size, the editor's as it is now
- (void)limitsFrom:(NSView *)editor {
    tSynthLibEditorShape shape;

    if (!synthlib_au_view_shape(editor, &shape)) {
        return;
    }

    if (!shape.freeAspect && (shape.aspect > 0.0)) {
        self.window.contentAspectRatio = editor.frame.size;
    }
    self.window.contentMinSize = NSMakeSize(shape.minWidth, (shape.aspect > 0.0) ? (shape.minWidth / shape.aspect) : shape.minWidth);
}

// The editor sized itself (its own menu, or the grip): the window follows
- (void)editorResized:(NSNotification *)notification {
    NSView * editor = notification.object;
    NSRect   frame  = self.window.frame;
    NSSize   outer  = [self.window frameRectForContentRect:NSMakeRect(0, 0, editor.frame.size.width, editor.frame.size.height)].size;

    if (self.window.inLiveResize || ((fabs(frame.size.width - outer.width) < 1.0) && (fabs(frame.size.height - outer.height) < 1.0))) {
        return;
    }
    [self limitsFrom:editor];
    frame.origin.y += frame.size.height - outer.height;
    frame.size      = outer;

    if (self.window.screen != nil) {   // a wider layout opened near an edge stays on the screen
        NSRect room = self.window.screen.visibleFrame;

        frame.origin.x = fmax(NSMinX(room), fmin(frame.origin.x, NSMaxX(room) - outer.width));
    }
    // the editor has its size already: were it to stretch with the window it would grow again, and the window after it
    NSAutoresizingMaskOptions stretch = editor.autoresizingMask;

    editor.autoresizingMask = NSViewNotSizable;
    [self.window setFrame:frame display:YES];
    editor.autoresizingMask = stretch;
}

- (void)windowWillClose:(NSNotification *)notification {
    (void)notification;
    [NSApp terminate:nil];
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender {
    (void)sender;
    return ((gLibrarian != NULL) && !synthlib_librarian_may_close()) ? NSTerminateCancel : NSTerminateNow;
}

- (void)applicationWillTerminate:(NSNotification *)notification {
    (void)notification;

    if (gUnit != NULL) {
        save_state();
        audio_stop();
        (void)AudioUnitUninitialize(gUnit);
        self.window.contentView = nil;
        (void)AudioComponentInstanceDispose(gUnit);   // lets its keys go on a linked instrument, and the instrument itself
    }
}

@end

static void take_tempo(double bpm) {   // from the panel
    [(SynthLibAppDelegate *)NSApp.delegate takeTempo:bpm];
}

int synthlib_app_main(const tSynthLibLibrarianDesc * librarian) {
    @autoreleasepool {
        SynthLibAppDelegate * delegate = [[SynthLibAppDelegate alloc] init];
        double                tempo;

        gDesc      = &synthlib_plugin_variants()->variants[0];
        gLibrarian = librarian;
        tempo      = atof(setting("appTempo", "120"));
        atomic_store(&gTempo, ((tempo >= TEMPO_MIN) && (tempo <= TEMPO_MAX)) ? tempo : DEFAULT_TEMPO);
        atomic_store(&gChannel, atoi(setting("appMidiChannel", "0")));

        for (NSRunningApplication * other in [NSRunningApplication runningApplicationsWithBundleIdentifier:[[NSBundle mainBundle] bundleIdentifier]]) {
            if (other.processIdentifier != [[NSProcessInfo processInfo] processIdentifier]) {    // two would share one state file
                [other activateWithOptions:0];
                return 0;
            }
        }

        [[NSApplication sharedApplication] setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSApp.delegate = delegate;
        synthlib_plugin_set_tempo_owner(take_tempo);
        [delegate buildMenus];
        [NSApp run];
    }
    return 0;
}
