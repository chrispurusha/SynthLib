/*
 * SynthLib - the key releases macOS drops while a plug-in's window is moved.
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

// Notes: Docs/code-notes/synthlibLostKeys.m.md - "// notes §k" refers there.

#import <Cocoa/Cocoa.h>

#include "synthlibLog.h"
#include "synthlibLostKeys.h"

#define KEYS    (128)

static NSHashTable * gViews  = nil;      // the open editors, weakly
static id            gMonitor;
static id            gObserver;
static NSEvent *     gDown[KEYS];        // the press of each key not yet let go
static BOOL          gMoving = NO;       // one of our windows is being dragged

// notes §2
static void let_go(void) {
    for (int k = 0; k < KEYS; k++) {
        NSEvent * press = gDown[k];

        gDown[k] = nil;

        if (press == nil) {
            continue;
        }
        NSEvent * up    = [NSEvent keyEventWithType:NSEventTypeKeyUp
                           location:[press locationInWindow]
                           modifierFlags:[press modifierFlags]
                           timestamp:[[NSProcessInfo processInfo] systemUptime]
                           windowNumber:[press windowNumber]
                           context:nil
                           characters:[press characters]
                           charactersIgnoringModifiers:[press charactersIgnoringModifiers]
                           isARepeat:NO
                           keyCode:(unsigned short)k];

        synthlib_log_line("window moved: key %d let go\n", k);
        [NSApp postEvent:up atStart:NO];
    }
}

static void saw(NSEvent * event) {
    if ([event type] == NSEventTypeLeftMouseUp) {
        if (gMoving) {
            gMoving = NO;
            let_go();
        }
        return;
    }
    unsigned short k = [event keyCode];

    if (k >= KEYS) {
        return;
    }

    if ([event type] == NSEventTypeKeyUp) {
        gDown[k] = nil;
    } else if (([event isARepeat] == NO) && (([event modifierFlags] & NSEventModifierFlagCommand) == 0)) {   // no release comes with Command held
        gDown[k] = event;
    }
}

static void window_moves(NSWindow * window) {
    for (NSView * view in [gViews allObjects]) {
        gMoving = gMoving || ((window != nil) && ([view window] == window));
    }
}

void synthlib_lost_keys_watch(void * nsView) {
    if (gViews == nil) {
        gViews = [NSHashTable weakObjectsHashTable];
    }
    [gViews addObject:(__bridge NSView *)nsView];

    if (gMonitor == nil) {
        gMonitor  = [NSEvent addLocalMonitorForEventsMatchingMask:(NSEventMaskKeyDown | NSEventMaskKeyUp | NSEventMaskLeftMouseUp)
                     handler:^NSEvent * (NSEvent * event) {
            saw(event);
            return event;
        }];
        gObserver = [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowWillMoveNotification
                     object:nil
                     queue:nil
                     usingBlock:^(NSNotification * note) {
            window_moves([note object]);
        }];
    }
}

void synthlib_lost_keys_unwatch(void * nsView) {
    if (nsView != NULL) {
        [gViews removeObject:(__bridge NSView *)nsView];
    }

    if (([[gViews allObjects] count] == 0) && (gMonitor != nil)) {
        [NSEvent removeMonitor:gMonitor];
        [[NSNotificationCenter defaultCenter] removeObserver:gObserver];
        gMonitor  = nil;
        gObserver = nil;
        gMoving   = NO;

        for (int k = 0; k < KEYS; k++) {
            gDown[k] = nil;
        }
    }
}
