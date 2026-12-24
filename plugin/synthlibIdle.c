/*
 * SynthLib - a plug-in's work on the main thread while no editor window is open.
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
// Notes: Docs/code-notes/synthlibIdle.md

#include "synthlibIdle.h"

#if defined (__APPLE__) && !defined (SYNTHLIB_NO_EDITOR)

#include <pthread.h>
#include <CoreFoundation/CoreFoundation.h>

#define MAX_IDLE    (256)
#define PERIOD_S    (1.0 / 30.0)

typedef struct {
    void * inst;
    void (*tick)(void * inst);
} tIdle;

static tIdle             gIdle[MAX_IDLE];
static int               gCount;
static CFRunLoopTimerRef gTimer;
static pthread_mutex_t   gLock;    // recursive: a tick may add or remove
static pthread_once_t    gOnce = PTHREAD_ONCE_INIT;

static void make_lock(void) {
    pthread_mutexattr_t a;

    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&gLock, &a);
    pthread_mutexattr_destroy(&a);
}

static void ticked(CFRunLoopTimerRef timer, void * info) {
    (void)timer;
    (void)info;
    pthread_mutex_lock(&gLock);

    for (int i = gCount - 1; i >= 0; i--) {
        if (i < gCount) {
            gIdle[i].tick(gIdle[i].inst);
        }
    }

    pthread_mutex_unlock(&gLock);
}

void synthlib_idle_add(void * inst, void (*tick)(void * inst)) {
    pthread_once(&gOnce, make_lock);
    pthread_mutex_lock(&gLock);

    if (gCount < MAX_IDLE) {
        gIdle[gCount++] = (tIdle){
            inst, tick
        };
    }

    if (gTimer == NULL) {
        gTimer = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + PERIOD_S, PERIOD_S, 0, 0, ticked, NULL);
        CFRunLoopAddTimer(CFRunLoopGetMain(), gTimer, kCFRunLoopCommonModes);
    }
    pthread_mutex_unlock(&gLock);
}

void synthlib_idle_remove(void * inst) {
    pthread_once(&gOnce, make_lock);
    pthread_mutex_lock(&gLock);

    for (int i = gCount - 1; i >= 0; i--) {
        if (gIdle[i].inst == inst) {
            gIdle[i] = gIdle[--gCount];
        }
    }

    if ((gCount == 0) && (gTimer != NULL)) {
        CFRunLoopTimerInvalidate(gTimer);
        CFRelease(gTimer);
        gTimer = NULL;
    }
    pthread_mutex_unlock(&gLock);
}

#else

void synthlib_idle_add(void * inst, void (*tick)(void * inst)) {
    (void)inst;
    (void)tick;
}

void synthlib_idle_remove(void * inst) {
    (void)inst;
}

#endif
