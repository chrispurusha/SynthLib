/*
 * SynthLib - aurecord: plays an Audio Unit from a score, off line, to a WAV and to pictures of its window.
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
// Notes: Docs/code-notes/aurecord.m.md - "// notes §k" refers there.

#import <Cocoa/Cocoa.h>
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#include <dlfcn.h>
#include <getopt.h>

#define RATE          48000.0
#define MAX_EVENTS    50000
#define MAX_PARAMS    8192
#define MAX_SPANS     16
#define MAX_BLOCK     4800    // notes §1: a block is a picture, and --fps is at least 10
#define PRE_ROLL      12      // blocks; notes §2

typedef enum {
    eNote,
    eParam,
    eControl,
    eBend
} tEventKind;

typedef struct {
    tEventKind           kind;
    double               start, end;   // seconds; the same for a note and a single setting
    double               from, to;
    int                  key;          // the note or the controller
    AudioUnitParameterID param;
} tEvent;

typedef struct {
    double start, end;
} tSpan;

typedef CGImageRef (*tWindowImage)(CGRect, uint32_t, uint32_t, uint32_t);

static AudioUnit              gUnit;
static AudioUnitParameterID   gIds[MAX_PARAMS];
static AudioUnitParameterInfo gInfos[MAX_PARAMS];
static uint32_t               gNumParams;
static tEvent                 gEvents[MAX_EVENTS];
static uint32_t               gNumEvents;
static tSpan                  gSpans[MAX_SPANS];
static uint32_t               gNumSpans;
static double                 gBpm      = 120.0;
static double                 gPosition = 0.0;   // samples since the score began
static double                 gClock    = 0.0;   // samples since the first block

static void fail(const char * what, const char * detail) {
    fprintf(stderr, "aurecord: %s%s%s\n", what, detail ? " " : "", detail ? detail : "");
    exit(1);
}

static OSStatus host_beat(void * user, Float64 * beat, Float64 * tempo) {
    if (beat) {
        *beat = gPosition / RATE * gBpm / 60.0;
    }

    if (tempo) {
        *tempo = gBpm;
    }
    return noErr;
}

static OSStatus host_transport(void * user, Boolean * playing, Boolean * changed, Float64 * sample, Boolean * cycling, Float64 * cycleStart,
                               Float64 * cycleEnd) {
    if (playing) {
        *playing = true;
    }

    if (changed) {
        *changed = false;
    }

    if (sample) {
        *sample = gPosition;
    }

    if (cycling) {
        *cycling = false;
    }
    return noErr;
}

static OSStatus host_bar(void * user, UInt32 * toNextBeat, Float32 * numerator, UInt32 * denominator, Float64 * downbeat) {
    if (toNextBeat) {
        *toNextBeat = 0;
    }

    if (numerator) {
        *numerator = 4.0f;
    }

    if (denominator) {
        *denominator = 4;
    }

    if (downbeat) {
        *downbeat = floor(gPosition / RATE * gBpm / 240.0) * 4.0;
    }
    return noErr;
}

static OSType four(const char * text) {
    if (strlen(text) != 4) {
        fail("not a four-letter code:", text);
    }
    return ((OSType)(uint8_t)text[0] << 24) | ((OSType)(uint8_t)text[1] << 16) | ((OSType)(uint8_t)text[2] << 8) | (uint8_t)text[3];
}

static NSString * param_name(uint32_t i) {
    return (gInfos[i].flags & kAudioUnitParameterFlag_HasCFNameString) ? (__bridge NSString *)gInfos[i].cfNameString : @(gInfos[i].name);
}

static AudioUnitParameterID param_find(const char * name) {   // by title, or #id
    for (uint32_t i = 0; i < gNumParams; i++) {
        if ((name[0] == '#') ? (gIds[i] == (AudioUnitParameterID)strtoul(name + 1, NULL, 10)) : [param_name(i) isEqualToString:@(name)]) {
            return gIds[i];
        }
    }

    fail("no parameter called", name);
    return 0;
}

static void param_set(AudioUnitParameterID id, double value) {
    AudioUnitParameter param = {gUnit, id, kAudioUnitScope_Global, 0};

    AUParameterSet(NULL, NULL, &param, (AudioUnitParameterValue)value, 0);
}

static void unit_open(OSType type, OSType subtype, OSType maker, uint32_t block) {
    AudioComponentDescription   wanted = {type, subtype, maker, 0, 0};
    AudioComponent              found  = AudioComponentFindNext(NULL, &wanted);
    AudioStreamBasicDescription format = {
        RATE, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved,
        4,                        1,                                                                     4,2, 32, 0
    };
    HostCallbackInfo            host   = {NULL, host_beat, host_bar, host_transport, NULL};
    UInt32                      size   = sizeof(gIds);

    if ((found == NULL) || (AudioComponentInstanceNew(found, &gUnit) != noErr)) {
        fail("no such Audio Unit", NULL);
    }
    AudioUnitSetProperty(gUnit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &format, sizeof(format));
    AudioUnitSetProperty(gUnit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &block, sizeof(block));
    AudioUnitSetProperty(gUnit, kAudioUnitProperty_HostCallbacks, kAudioUnitScope_Global, 0, &host, sizeof(host));

    if (AudioUnitInitialize(gUnit) != noErr) {
        fail("the Audio Unit would not start", NULL);
    }

    if (AudioUnitGetProperty(gUnit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, gIds, &size) == noErr) {
        gNumParams = size / sizeof(gIds[0]);
    }

    for (uint32_t i = 0; i < gNumParams; i++) {
        size = sizeof(gInfos[i]);
        AudioUnitGetProperty(gUnit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, gIds[i], &gInfos[i], &size);
    }
}

static void params_list(void) {   // id|title|range|now|the choices, where it has them
    for (uint32_t i = 0; i < gNumParams; i++) {
        AudioUnitParameterValue now     = 0.0f;
        CFArrayRef              choices = NULL;
        UInt32                  size    = sizeof(choices);

        AudioUnitGetParameter(gUnit, gIds[i], kAudioUnitScope_Global, 0, &now);
        printf("%u|%s|%g..%g|%g", (unsigned)gIds[i], param_name(i).UTF8String, gInfos[i].minValue, gInfos[i].maxValue, now);

        if (  (gInfos[i].unit == kAudioUnitParameterUnit_Indexed)
           && (AudioUnitGetProperty(gUnit, kAudioUnitProperty_ParameterValueStrings, kAudioUnitScope_Global, gIds[i], &choices, &size) == noErr)
           && (choices != NULL)) {
            printf("|%s", [(__bridge NSArray *)choices componentsJoinedByString:@","].UTF8String);
            CFRelease(choices);
        }
        printf("\n");
    }
}

static void event_add(tEvent event) {
    if (gNumEvents >= MAX_EVENTS) {
        fail("the score is too long", NULL);
    }
    gEvents[gNumEvents++] = event;
}

static void score_read(const char * path) {   // the lines are in Docs/aurecord.md
    FILE * file = fopen(path, "r");
    char   line[512];

    if (file == NULL) {
        fail("cannot read", path);
    }

    while (fgets(line, sizeof(line), file) != NULL) {
        char   name[256];
        double start, end, from, to;
        int    key, velocity;

        line[strcspn(line, "\r\n")] = 0;

        if ((line[0] == 0) || (line[0] == '#')) {
            continue;
        } else if (sscanf(line, "n %lf %lf %d %d", &start, &end, &key, &velocity) == 4) {
            event_add((tEvent){eNote, start, start, velocity, velocity, key, 0});
            event_add((tEvent){eNote, end, end, 0.0, 0.0, key, 0});
        } else if (sscanf(line, "p %lf|%255[^|]|%lf", &start, name, &from) == 3) {
            event_add((tEvent){eParam, start, start, from, from, 0, param_find(name)});
        } else if (sscanf(line, "r %lf %lf|%255[^|]|%lf %lf", &start, &end, name, &from, &to) == 5) {
            event_add((tEvent){eParam, start, end, from, to, 0, param_find(name)});
        } else if (sscanf(line, "m %lf %lf %d %lf %lf", &start, &end, &key, &from, &to) == 5) {
            event_add((tEvent){eControl, start, end, from, to, key, 0});
        } else if (sscanf(line, "w %lf %lf %lf %lf", &start, &end, &from, &to) == 4) {
            event_add((tEvent){eBend, start, end, from, to, 0, 0});
        } else if (sscanf(line, "b %lf", &gBpm) != 1) {
            fail("cannot read this line of the score:", line);
        }
    }
    fclose(file);
}

static double event_value(const tEvent * event, double now) {
    double along = (event->end > event->start) ? ((now - event->start) / (event->end - event->start)) : 0.0;

    return event->from + (event->to - event->from) * fmin(1.0, fmax(0.0, along));
}

static void events_play(double start, double end) {   // the ones in one block
    for (uint32_t i = 0; i < gNumEvents; i++) {
        const tEvent * event = &gEvents[i];
        bool           once  = event->end <= event->start;
        double         value = event_value(event, start);

        if (once ? ((event->start < start) || (event->start >= end)) : ((event->start >= end) || (event->end < start))) {
            continue;
        }

        switch (event->kind) {
            case eNote:
                MusicDeviceMIDIEvent(gUnit, (value > 0.0) ? 0x90 : 0x80, (UInt32)event->key, (UInt32)value, (UInt32)((event->start - start) * RATE));
                break;

            case eParam:
                param_set(event->param, value);
                break;

            case eControl:
                MusicDeviceMIDIEvent(gUnit, 0xB0, (UInt32)event->key, (UInt32)lround(value), 0);
                break;

            case eBend:
            {
                UInt32 bend = (UInt32)lround(8192.0 + value * 8191.0);

                MusicDeviceMIDIEvent(gUnit, 0xE0, bend & 0x7F, bend >> 7, 0);
                break;
            }
        }
    }
}

static const float * render(uint32_t frames) {   // interleaved stereo
    static float               left[MAX_BLOCK], right[MAX_BLOCK], both[2 * MAX_BLOCK];
    AudioUnitRenderActionFlags flags = 0;
    AudioTimeStamp             when  = {0};

    struct {
        AudioBufferList list;
        AudioBuffer     second;
    }                          out = {{2, {{1, frames * 4, left}}}, {1, frames * 4, right}};

    when.mFlags                    = kAudioTimeStampSampleTimeValid;
    when.mSampleTime               = gClock;
    gClock                        += frames;

    if (AudioUnitRender(gUnit, &flags, &when, 0, frames, &out.list) != noErr) {   // an effect with nothing at its input
        memset(both, 0, sizeof(both));
        return both;
    }
    const float *              l     = out.list.mBuffers[0].mData;
    const float *              r     = out.second.mData;

    for (uint32_t i = 0; i < frames; i++) {
        both[2 * i]     = l[i];
        both[2 * i + 1] = r[i];
    }

    return both;
}

static void pump(double seconds) {   // notes §3
    NSDate * end = [NSDate dateWithTimeIntervalSinceNow:seconds];

    while (end.timeIntervalSinceNow > 0.0) {
        NSEvent * event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:end inMode:NSDefaultRunLoopMode dequeue:YES];

        if (event != nil) {
            [NSApp sendEvent:event];
        }
    }
}

static NSWindow * window_open(double x, double y) {
    char                     space[4096];
    AudioUnitCocoaViewInfo * info    = (AudioUnitCocoaViewInfo *)space;
    UInt32                   size    = sizeof(space);

    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    [NSApp finishLaunching];

    if (AudioUnitGetProperty(gUnit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, info, &size) != noErr) {
        fail("the Audio Unit has no window", NULL);
    }
    NSBundle *               bundle  = [NSBundle bundleWithURL:(__bridge NSURL *)info->mCocoaAUViewBundleLocation];
    id<AUCocoaUIBase>        factory = [[[bundle classNamed:(__bridge NSString *)info->mCocoaAUViewClass[0]] alloc] init];
    NSView *                 view    = [factory uiViewForAudioUnit:gUnit withSize:NSZeroSize];
    NSWindow *               window  = [[NSWindow alloc] initWithContentRect:NSMakeRect(x, y, view.frame.size.width, view.frame.size.height)
                                        styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];

    window.contentView        = view;
    window.level              = NSFloatingWindowLevel;
    window.ignoresMouseEvents = YES;
    [window orderFrontRegardless];
    pump(1.5);
    return window;
}

static void window_click(NSWindow * window, double x, double y) {   // 0..1 across and down
    NSPoint  point = NSMakePoint(x * window.frame.size.width, (1.0 - y) * window.frame.size.height);
    NSView * view  = [window.contentView hitTest:point] ?: window.contentView;

    for (int up = 0; up < 2; up++) {
        NSEvent * event = [NSEvent mouseEventWithType:up ? NSEventTypeLeftMouseUp : NSEventTypeLeftMouseDown location:point modifierFlags:0
                           timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil
                           eventNumber:1 clickCount:1 pressure:up ? 0.0f : 1.0f];

        if (up) {
            [view mouseUp:event];
        } else {
            [view mouseDown:event];
        }
        pump(0.2);
    }

    pump(0.6);
}

static void window_write(NSWindow * window, FILE * file) {   // notes §4
    static tWindowImage take    = NULL;
    static uint8_t *    pixels  = NULL;
    static size_t       wide, high;
    const uint32_t      onlyThis = 1 << 3, noFrame = 1 << 0;

    if (take == NULL) {
        take = (tWindowImage)dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
    }
    CGImageRef          image   = take ? take(CGRectNull, onlyThis, (uint32_t)window.windowNumber, noFrame | (1 << 3)) : NULL;

    if (image == NULL) {
        fail("no picture of the window: does this terminal have Screen Recording permission?", NULL);
    }

    if (pixels == NULL) {
        wide   = CGImageGetWidth(image);
        high   = CGImageGetHeight(image);
        pixels = malloc(wide * high * 4);
        fprintf(stderr, "%zux%zu\n", wide, high);
    }
    CGColorSpaceRef     space   = CGColorSpaceCreateDeviceRGB();
    CGContextRef        context = CGBitmapContextCreate(pixels, wide, high, 8, wide * 4, space,
                                                        (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);

    CGContextDrawImage(context, CGRectMake(0, 0, wide, high), image);
    CGContextRelease(context);
    CGColorSpaceRelease(space);
    CGImageRelease(image);
    fwrite(pixels, 4, wide * high, file);
}

static bool filmed(double now) {
    for (uint32_t i = 0; i < gNumSpans; i++) {
        if ((now >= gSpans[i].start) && (now < gSpans[i].end)) {
            return true;
        }
    }

    return gNumSpans == 0;
}

static void usage(void) {
    fprintf(stderr,
            "aurecord [options] <subtype> list\n"
            "aurecord [options] <subtype> <score> <out.wav> <seconds>\n"
            "  --type aumu        the Audio Unit's type (aufx for an effect)\n"
            "  --maker CPur       its maker\n"
            "  --frames <file>    also film its window: raw BGRA pictures, their size on stderr\n"
            "  --fps 30           pictures a second, and blocks: 10 to 100, dividing 48000\n"
            "  --span <a>,<b>     film only these seconds; may be given again\n"
            "  --click <x>,<y>    click the window first, 0 to 1 across and down\n"
            "  --at <x>,<y>       where the window goes on the screen\n");
    exit(2);
}

int main(int argc, char ** argv) {
    static const struct option options[] = {
        {"type", required_argument, NULL, 't'}, {"maker", required_argument, NULL, 'm'}, {"frames", required_argument, NULL, 'f'},
        {"fps",  required_argument, NULL, 'r'}, {"span",  required_argument, NULL, 's'}, {"click",  required_argument, NULL, 'c'},
        {"at",   required_argument, NULL, 'a'}, {NULL,                    0, NULL,   0}
    };
    OSType                     type      = kAudioUnitType_MusicDevice;
    OSType                     maker     = 'CPur';
    const char *               frames    = NULL;
    int                        fps       = 30;
    double                     clickX = -1.0, clickY = -1.0, atX = 60.0, atY = 60.0;
    int                        option;

    while ((option = getopt_long(argc, argv, "", options, NULL)) != -1) {
        bool good = true;

        switch (option) {
            case 't': type   = four(optarg);
                break;
            case 'm': maker  = four(optarg);
                break;
            case 'f': frames = optarg;
                break;
            case 'r': fps    = atoi(optarg);
                break;
            case 'c': good   = sscanf(optarg, "%lf,%lf", &clickX, &clickY) == 2;
                break;
            case 'a': good   = sscanf(optarg, "%lf,%lf", &atX, &atY) == 2;
                break;
            case 's':
                good         = (gNumSpans < MAX_SPANS) && (sscanf(optarg, "%lf,%lf", &gSpans[gNumSpans].start, &gSpans[gNumSpans].end) == 2);
                gNumSpans++;
                break;
            default:  good   = false;
                break;
        }

        if (!good) {
            usage();
        }
    }
    argc -= optind;
    argv += optind;

    if ((argc < 2) || (fps < 10) || (fps > 100) || (48000 % fps != 0)) {
        usage();
    }
    @autoreleasepool {
        uint32_t block = 48000u / (uint32_t)fps;

        unit_open(type, four(argv[0]), maker, block);

        if (strcmp(argv[1], "list") == 0) {
            params_list();
            return 0;
        }

        if (argc != 4) {
            usage();
        }
        score_read(argv[1]);

        FILE * film       = frames ? fopen(frames, "wb") : NULL;
        NSWindow * window = film ? window_open(atX, atY) : nil;

        if (frames && (film == NULL)) {
            fail("cannot write", frames);
        }

        if (window && (clickX >= 0.0)) {
            window_click(window, clickX, clickY);
        }
        ExtAudioFileRef             wav;
        AudioStreamBasicDescription format = {RATE, kAudioFormatLinearPCM, kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked, 8, 1, 8, 2, 32, 0};

        if (ExtAudioFileCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:@(argv[2])], kAudioFileWAVEType, &format, NULL,
                                      kAudioFileFlags_EraseFile, &wav) != noErr) {
            fail("cannot write", argv[2]);
        }

        for (int i = 0; i < PRE_ROLL; i++) {   // notes §2
            render(block);
        }

        uint32_t                    blocks = (uint32_t)lround(atof(argv[3]) * fps);

        for (uint32_t i = 0; i < blocks; i++) {
            @autoreleasepool {
                double          now = (double)i / fps;

                events_play(now, (double)(i + 1) / fps);

                AudioBufferList out = {1, {{2, block * 8, (void *)render(block)}}};

                ExtAudioFileWrite(wav, block, &out);
                gPosition += block;

                if (window && filmed(now)) {
                    pump(0.036);   // notes §3
                    window_write(window, film);
                }
            }
        }

        ExtAudioFileDispose(wav);

        if (film) {
            fclose(film);
        }
        fflush(NULL);
        _exit(0);   // notes §5
    }
}
