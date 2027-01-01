/*
 * SynthLib - a mono step sequencer locked to the host's position: the pattern, its timing, and the plug-in's side.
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
// Notes: Docs/code-notes/monoSeq.c.md - "// notes §k" refers there.

#ifndef MONO_SEQ_H
#define MONO_SEQ_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "synthlibPlugin.h"

#define MSEQ_STEPS         (16)
#define MSEQ_VARIATIONS    (8)
#define MSEQ_EVENTS        (128)    // a block's
#define MSEQ_NOTE_CLEAR    (40)     // notes §1: a cleared step's note, E1
#define MSEQ_VEL_NORMAL    (90)     // notes §8: a step's velocity, in a clip and to a voice that takes velocity
#define MSEQ_VEL_ACCENT    (120)

enum {   // notes §1: a step's gate
    eMseqRest,
    eMseqNote,
    eMseqTie
};

enum {   // notes §4
    eMseqForward,
    eMseqReverse,
    eMseqPingPong,
    eMseqRandom,
    eMseqModes
};

enum {   // notes §3: a step's length
    eMseqStep8,
    eMseqStep8T,
    eMseqStep16,
    eMseqStep16T,
    eMseqStep32,
    eMseqStepCount
};

enum {   // notes §9: the sequencer's parameters, in this order from the plug-in's first
    eMseqPSync,
    eMseqPStep,
    eMseqPSwing,
    eMseqPMode,
    eMseqPKeys,
    eMseqPControl,
    eMseqPTranspose,
    eMseqParams
};

extern const char *const kMseqOffOn[2];
extern const char *const kMseqStepNames[eMseqStepCount];
extern const char *const kMseqModeNames[eMseqModes];
extern const char *const kMseqKeysNames[2];

// notes §9: the rows of a plug-in's parameter table, ids f + eMseqP*
#define MSEQ_PARAM_ROWS(f)                                                                                                                  \
   {(f) + eMseqPSync, "Seq Sync", "Sync", eSynthLibUnitIndexed, 0.0, 1.0, 1.0, 1, SYNTHLIB_MIDI_NONE, SYNTHLIB_PARAM_LIST},                 \
   {(f) + eMseqPStep, "Seq Step", "Step", eSynthLibUnitIndexed, 0.0, 4.0, 0.5, 4, SYNTHLIB_MIDI_NONE, SYNTHLIB_PARAM_LIST},                 \
   {(f) + eMseqPSwing, "Seq Swing", "Swing", eSynthLibUnitPercent, 50.0, 75.0, 0.0, 25, SYNTHLIB_MIDI_NONE, 0},                             \
   {(f) + eMseqPMode, "Seq Mode", "Mode", eSynthLibUnitIndexed, 0.0, 3.0, 0.0, 3, SYNTHLIB_MIDI_NONE, SYNTHLIB_PARAM_LIST},                 \
   {(f) + eMseqPKeys, "Seq Keys", "Keys", eSynthLibUnitIndexed, 0.0, 1.0, 0.0, 1, SYNTHLIB_MIDI_NONE, SYNTHLIB_PARAM_LIST},                 \
   {(f) + eMseqPControl, "Seq Control Keys", "Ctrl Keys", eSynthLibUnitIndexed, 0.0, 1.0, 1.0, 1, SYNTHLIB_MIDI_NONE, SYNTHLIB_PARAM_LIST}, \
   {(f) + eMseqPTranspose, "Seq Transpose", "Transp", eSynthLibUnitSemitones, -24.0, 24.0, 0.5, 48, SYNTHLIB_MIDI_NONE, 0}

bool mseq_param_text(int which, double n, char * out, size_t len);   // which: eMseqP*

typedef struct {   // notes §1
    uint8_t note;  // MIDI note
    uint8_t gate;  // eMseqRest, eMseqNote, eMseqTie
    uint8_t accent, slide;
} tMseqStep;

typedef struct {
    tMseqStep step[MSEQ_STEPS];
    uint8_t   last;   // steps played, 1..16
    uint8_t   pad[3];
} tMseqVar;

typedef struct {
    tMseqVar var[MSEQ_VARIATIONS];
    uint8_t  chain;    // the variations played in turn, a bit each; never 0
    uint8_t  pad[3];
} tMseqPattern;

void mseq_var_clear(tMseqVar * v);
void mseq_pattern_clear(tMseqPattern * p);
void mseq_pattern_write(const tMseqPattern * p, FILE * f);   // notes §7: the preset file's lines
bool mseq_pattern_read_line(tMseqPattern * p, const char * line);
double mseq_step_beats(int stepLength);

typedef struct {
    int    stepLength;   // eMseqStep*
    double swing;        // notes §3: the share of a pair the first step takes, 0.5 to 0.75
    int    mode;         // eMseq* play mode
    int    transpose;    // semitones, the dial's and the keys' together
} tMseqKnobs;

void mseq_knobs_from(tMseqKnobs * k, double step, double swing, double mode, double transpose);   // normalized

typedef struct {
    uint32_t offset;
    uint8_t  on;       // 1 a note starts, 0 the gate falls
    uint8_t  note;
    uint8_t  accent;
    uint8_t  slide;    // an on that glides from the note held, the gate staying up
} tMseqEvent;

typedef struct {      // notes §2: a piece of the block, at the host's position
    uint32_t from;    // its first sample
    double   ppq;     // the position there
    int      jump;    // 0 on from the last, 1 found again, 2 found again with the note cut
} tMseqSeg;

typedef struct {         // notes §2: the scheduler, on the audio thread
    tMseqKnobs knobs;
    double     beats;    // the step length the position was found with
    bool       running;
    bool       freeRun;  // running with the host stopped, on its own clock
    double     freePpq;  // the own clock's position at the next block's start
    double     tempo;    // the host's, the last it gave
    bool       hostWas;  // the host was playing last block
    double     expect;   // the host's position expected at the next block's start
    int        force;    // notes §5: a variation played alone, -1 the chain
    // where the last step started
    bool       have;
    int64_t    g;        // notes §3: its number on the host's grid
    int        var, idx;
    int64_t    cycle;    // passes through the chain
    int64_t    next;     // the step to start next
    // what sounds
    bool       sounding;
    uint8_t    note;
    double     offAt;    // ppq the gate falls, INFINITY while held into the next step
    bool       slideOn;  // held by a slide: the next note glides
    // the block's
    tMseqEvent ev[MSEQ_EVENTS];
    int        evCount;
    double     bps;         // beats a sample
    tMseqSeg   seg[2];      // notes §2: the block's pieces, the second where the host's loop wraps
    int        segCount;
    uint32_t   cursor;      // scheduled up to here
    int        shownVar, shownStep;
} tMseq;

void mseq_init(tMseq * s);
// notes §2: once a block, before mseq_run_to. tr may be NULL. sync: the host's transport starts and stops it
void mseq_begin(tMseq * s, const tMseqPattern * p, const tMseqKnobs * k, const tSynthLibTransport * tr, double rate, uint32_t frames, bool sync);
void mseq_run_to(tMseq * s, const tMseqPattern * p, uint32_t sample); // schedules up to the sample, not it
void mseq_end(tMseq * s, uint32_t frames);
void mseq_start(tMseq * s, const tMseqPattern * p, uint32_t sample);  // notes §5: at that sample of the block
void mseq_stop(tMseq * s, uint32_t sample);
void mseq_force(tMseq * s, int variation);                            // -1 back to the chain

// ---- The plug-in's side - notes §6 ------------------------------------------------------------------------------

enum {   // the host's keys
    eMseqKeysPlay,
    eMseqKeysTranspose
};

typedef struct {
    tMseq           seq;         // the audio thread's
    tMseqPattern    live;        // the audio thread's pattern
    tMseqPattern    shown;       // the editor's and the saved state's, under lock
    pthread_mutex_t lock;
    atomic_bool     dirty;       // shown has changed since live was taken from it
    atomic_int      play;        // the editor's START (1) or STOP (2), not yet taken
    atomic_int      forceReq;    // the editor's PLAY: 1 back to the chain
    atomic_bool     running;
    atomic_int      shownStep, shownVar;
    int             keyTranspose; // notes §6: the audio thread's, from the keys
    int             lastKey;      // -1 none since the keys went to Transpose
    double          tempo;        // the host's, the last it gave: for a clip
    bool            taken[128];   // notes §6: keys the sequencer took, whose releases are its own
} tMseqPlug;

void mseqp_init(tMseqPlug * p);
void mseqp_free(tMseqPlug * p);
tMseqPattern * mseqp_lock(tMseqPlug * p);   // the editor's copy
void mseqp_unlock(tMseqPlug * p, bool changed);
void mseqp_now(tMseqPlug * p, bool * running, int * step, int * variation);
void mseqp_play(tMseqPlug * p, bool start);
void mseqp_chain_edited(tMseqPlug * p);     // the editor's PLAY: a variation forced by a key goes back to the chain
// notes §6: the block's start; the pattern from the editor, START and STOP
void mseqp_begin(tMseqPlug * p, const tMseqKnobs * k, const tSynthLibTransport * tr, double rate, uint32_t frames, bool sync, int keysMode);
// notes §6: a host key at its sample: true if the sequencer took it (a control key, or one transposing)
bool mseqp_key(tMseqPlug * p, uint8_t note, bool on, uint32_t sample, int keysMode, bool controlKeys, int root);
void mseqp_end(tMseqPlug * p, uint32_t frames);   // runs the rest of the block; seq.ev[] are its events
void mseqp_reset(tMseqPlug * p);
size_t mseqp_get_state(tMseqPlug * p, const char magic[4], void * out, size_t len);
void mseqp_set_state(tMseqPlug * p, const char magic[4], const void * data, size_t len);   // anything else: cleared
// notes §8: the pattern once through as a Standard MIDI File; cc102: each slide marked by controller 102 as well
bool mseqp_write_clip(tMseqPlug * p, const tMseqKnobs * k, const char * path, const char * name, bool cc102);

#endif // MONO_SEQ_H
