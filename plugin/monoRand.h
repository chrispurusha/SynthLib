/*
 * SynthLib - a randomizer for a mono step sequencer's pattern: GEN, MODIFY and a deep UNDO.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If not, see
 * <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/monoRand.c.md - "// notes §k" refers there.

#ifndef MONO_RAND_H
#define MONO_RAND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "monoSeq.h"

#define MRAND_UNDO_DEPTH    (64)
#define MRAND_SCALES        (10)

enum {   // notes §1: the parameters, in this order from the plug-in's first
    eMrandRoot,
    eMrandLow,
    eMrandHigh,
    eMrandDensity,
    eMrandAccent,
    eMrandSlide,
    eMrandTie,
    eMrandOctave,
    eMrandSpread,
    eMrandUsePitch,
    eMrandUseGate,
    eMrandUseAccent,
    eMrandUseSlide,
    eMrandScale0,   // twelve, C to B
    eMrandParams = eMrandScale0 + 12
};

// notes §1: the rows of a plug-in's parameter table, ids f + eMrand*; the scale opens E minor
#define MRAND_AMOUNT(id, t, s, d)    {id, "Rand " t, s, eSynthLibUnitPercent, 0.0, 100.0, (d) / 100.0, 100, SYNTHLIB_MIDI_NONE, 0}
#define MRAND_ON(id, t)              {id, "Rand " t " On", t, eSynthLibUnitIndexed, 0.0, 1.0, 1.0, 1, SYNTHLIB_MIDI_NONE, SYNTHLIB_PARAM_LIST}
#define MRAND_NOTE(id, t, d)         {id, "Rand " t, t, eSynthLibUnitGeneric, 0.0, 127.0, (d) / 127.0, 127, SYNTHLIB_MIDI_NONE, 0}
#define MRAND_KEY(f, n, t, d)        {(f) + eMrandScale0 + (n), "Rand Scale " t, t, eSynthLibUnitIndexed, 0.0, 1.0, d, 1, SYNTHLIB_MIDI_NONE, SYNTHLIB_PARAM_LIST}
#define MRAND_PARAM_ROWS(f)                                                                                                            \
   MRAND_NOTE((f) + eMrandRoot, "Root", 40), MRAND_NOTE((f) + eMrandLow, "Low Key", 28), MRAND_NOTE((f) + eMrandHigh, "High Key", 64), \
   MRAND_AMOUNT((f) + eMrandDensity, "Density", "Density", 70), MRAND_AMOUNT((f) + eMrandAccent, "Accent", "Accent", 25),              \
   MRAND_AMOUNT((f) + eMrandSlide, "Slide", "Slide", 20), MRAND_AMOUNT((f) + eMrandTie, "Ties", "Ties", 10),                           \
   MRAND_AMOUNT((f) + eMrandOctave, "Octave Jumps", "Octave", 15), MRAND_AMOUNT((f) + eMrandSpread, "Pitch Spread", "Spread", 40),     \
   MRAND_ON((f) + eMrandUsePitch, "Pitch"), MRAND_ON((f) + eMrandUseGate, "Gate"), MRAND_ON((f) + eMrandUseAccent, "Accent"),          \
   MRAND_ON((f) + eMrandUseSlide, "Slide"),                                                                                            \
   MRAND_KEY(f, 0, "C", 1.0), MRAND_KEY(f, 1, "C#", 0.0), MRAND_KEY(f, 2, "D", 1.0), MRAND_KEY(f, 3, "D#", 0.0),                       \
   MRAND_KEY(f, 4, "E", 1.0), MRAND_KEY(f, 5, "F", 0.0), MRAND_KEY(f, 6, "F#", 1.0), MRAND_KEY(f, 7, "G", 1.0),                        \
   MRAND_KEY(f, 8, "G#", 0.0), MRAND_KEY(f, 9, "A", 1.0), MRAND_KEY(f, 10, "A#", 0.0), MRAND_KEY(f, 11, "B", 1.0)

bool mrand_param_text(int which, double n, char * out, size_t len);   // which: eMrand*
void mrand_note_name(int note, char * out, size_t len);               // notes §1: C3 is note 60

typedef struct {                                          // notes §1
    int      root, low, high;                             // MIDI notes
    uint16_t scale;                                       // the pitch classes allowed, bit 0 C
    double   density, accent, slide, tie, octave, spread; // 0..1
    bool     usePitch, useGate, useAccent, useSlide;
} tMrandSettings;

typedef struct {
    uint64_t state;
} tMrandRng;

typedef struct {   // notes §4: one GEN or MODIFY, the variations it changed as they were
    tMseqPattern before;
    uint8_t      mask;
} tMrandUndo;

typedef struct {
    tMrandRng  rng;
    tMrandUndo undo[MRAND_UNDO_DEPTH];   // a ring
    int        undoTop, undoCount;
} tMrand;

void mrand_init(tMrand * r, uint64_t seed);
// notes §1: the settings from the plug-in's normalized values, eMrandParams of them from first
void mrand_settings(tMrandSettings * s, const double * values, uint32_t first);
// notes §2, §3: steps lo..hi of the pattern, v * 16 + step; lo -1 the whole of variation v. One undo each.
void mrand_generate(tMrand * r, tMseqPattern * p, const tMrandSettings * s, int v, int lo, int hi);
void mrand_modify(tMrand * r, tMseqPattern * p, const tMrandSettings * s, int v, int lo, int hi);
bool mrand_undo(tMrand * r, tMseqPattern * p);   // false: nothing to undo

const char * mrand_scale_name(int scale);
uint16_t mrand_scale_mask(int scale, int root);   // notes §5: its notes from the root's pitch class

#endif // MONO_RAND_H
