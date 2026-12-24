/*
 * SynthLib - what a hand types over a dial: the box it is typed into, and what it means.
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
// Notes: Docs/code-notes/typedValue.md - "// notes §k" refers there.

#ifndef TYPED_VALUE_H
#define TYPED_VALUE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    double value;
    char   unit[8];       // what follows the number, in small letters, no spaces
    bool   least, most;   // -inf, inf
} tTypedNumber;

bool synthlib_typed_number(const char * text, tTypedNumber * n);        // false where it does not begin with one
bool synthlib_typed_gain(const char * text, double most, float * gain); // decibels to a factor, no more than `most` dB
bool synthlib_typed_pan(const char * text, double * pan);               // 20L, C, 35R or -50 .. 50, to -1 .. 1
bool synthlib_typed_key(const char * text, int * key);                  // C3 is 60; or a number
bool synthlib_typed_ratio(const char * text, double * ratio);           // 4, 4:1 or 1:4 are all 4; inf is INFINITY
bool synthlib_typed_place(const char * text, int part[3]);              // 5.2.1: bars, beats, sixteenths as written; -1 for one not said

// notes §2: the place on a dial, 0 .. 1, whose text says what was typed. Steps: how many it has, less one, or 0
typedef void (*tTypedShow)(void * user, double along, char * out, size_t len);
bool synthlib_typed_match(const char * text, double now, int steps, tTypedShow show, void * user, double * along);

// notes §1: what a field may hold, and so which characters it takes
typedef enum {
    eTypedNumber,         // no unit
    eTypedWhole,
    eTypedPercent,
    eTypedDb,             // -inf too
    eTypedHz,             // Hz, kHz or k
    eTypedTime,           // ms or s
    eTypedPan,
    eTypedKey,            // the one kind a letter may begin
    eTypedRatio,
    eTypedPlace,          // 5.2.1
    eTypedAny,            // a dial of a hosted plug-in: a number, and any unit above
} tTypedKind;

bool synthlib_typed_may(tTypedKind kind, bool negative, const char * text);   // whether it is one, or could still become one

typedef struct {
    char       text[24];
    bool       on;
    tTypedKind kind;
    bool       negative;  // whether it may be below 0
} tTyping;

typedef enum {
    eTypingGoesOn,
    eTypingGive,          // Return: text is to be read
    eTypingLeave,         // Escape
} tTypingKey;

void synthlib_typing_aim(tTyping * t, tTypedKind kind, bool negative); // a dial was chosen: off, and ready for that
bool synthlib_typing_char(tTyping * t, unsigned int codepoint);        // starts it, if it is not on; false for one the field does not take
tTypingKey synthlib_typing_key(tTyping * t, int key);                  // while it is on every key is its own. GLFW's numbers

#ifdef __cplusplus
}
#endif

#endif // TYPED_VALUE_H
