/*
 * SynthLib - a mono step sequencer's SEQ tab: the steps, the variations, START, the randomizer's buttons and DRAG MIDI.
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
// Notes: Docs/code-notes/monoSeqTab.c.md - "// notes §k" refers there.

#ifndef MONO_SEQ_TAB_H
#define MONO_SEQ_TAB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "synthlibPanelUi.h"
#include "monoSeq.h"
#include "monoRand.h"

typedef struct {                                       // notes §1: the product's, static
    uint32_t                 page;                     // the SEQ tab's
    double                   width;                    // the canvas's
    const char *             product;                  // a clip's file is "<product> <name>"
    uint32_t                 randFirst;                // the randomizer's first parameter, monoRand.h's order
    uint32_t                 transposeId;              // the Transpose dial: -24..+24 over 0..1
    const tSynthLibControl * keys;                     // the SCALE NOTES section's controls: the keyboard is drawn there
    tMseqPlug * (*seq)(void * user);
    tMrand * (*rand)(void * user);
    void (*knobs)(void * user, tMseqKnobs * k);        // as the dials stand, for a clip
} tMseqTab;

void mseqt_init(const tMseqTab * t);
void mseqt_heading(void * user, const tSynthLibSection * s, double x, double y);     // the panel's drawHeading
void mseqt_draw(void * user);                                                        // its drawAfter
bool mseqt_press(void * user, tCoord at);                                            // its press: false not the tab's
bool mseqt_release(void * user, const void * held, tCoord at);                       // notes §6: its buttons act here
bool mseqt_context(void * user, tCoord at);                                          // notes §5: a variation's menu
bool mseqt_drag(void * user, tCoord at, const char * name, char * path, size_t len); // notes §3: DRAG MIDI
// notes §7: the Custom controls - Transpose's buttons and the scale's preset list. false: not one of the tab's
bool mseqt_draw_control(void * user, const tSynthLibControl * c, double x, double w, tRectangle dial, tRgb colour);
bool mseqt_press_control(void * user, const tSynthLibControl * c, double x, double w, tRectangle dial, tCoord at);
bool mseqt_release_control(void * user, const tSynthLibControl * c, double x, double w, tRectangle dial, tCoord at);

// For the product's tooltip table: the tab's own controls
/* *INDENT-OFF* */
#define MSEQT_HELP \
    {"SEQUENCER", "Sync", "On starts and stops the pattern with the host. Off leaves it to START, in the host's tempo."}, \
    {"SEQUENCER", "Shuffle", "Delays every other step. 50% is straight, 67% a triplet swing, 75% the hardest shuffle."}, \
    {"SEQUENCER", "Mode", "The way through the steps: forwards, backwards, there and back, or in any order."}, \
    {"SEQUENCER", "Keys", "What a key does while the pattern runs. Play sounds the key itself; Transpose moves the pattern by its distance from Root, until the next key."}, \
    {"RANDOMIZE", "Density", "How many of the steps a random pattern plays. Low leaves rests between the notes; high fills every step."}, \
    {"RANDOMIZE", "Accent", "How many of the notes in a random pattern are accented."}, \
    {"RANDOMIZE", "Slide", "How many of the notes in a random pattern slide into the next."}, \
    {"RANDOMIZE", "Ties", "How many of the notes in a random pattern hold on from the one before, for longer notes."}, \
    {"RANDOMIZE", "Octave", "How many of the notes in a random pattern jump by an octave."}, \
    {"RANDOMIZE", "Spread", "How far from Root the notes of a random pattern wander. At zero they all stay on it."}, \
    {"RANDOMIZES", "Pitch", "On lets GEN and MOD change the notes. Off keeps the ones you have."}, \
    {"RANDOMIZES", "Gate", "On lets GEN and MOD change which steps play and which are held. Off keeps the rhythm you have."}, \
    {"RANDOMIZES", "Accent", "On lets GEN and MOD change the accents. Off keeps the ones you have."}, \
    {"RANDOMIZES", "Slide", "On lets GEN and MOD change the slides. Off keeps the ones you have."}, \
    {"SCALE", "Root", "The note random patterns centre on and the scale starts from. With Keys at Transpose it is also the key that plays the pattern as written."}, \
    {"SCALE", "Low Key", "The lowest note a random pattern may use."}, \
    {"SCALE", "High Key", "The highest note a random pattern may use."}, \
    {"SCALE", "Preset", "Lights the notes of a ready-made scale, counted from Root. Random patterns use only the notes that are lit."}
/* *INDENT-ON* */

#endif // MONO_SEQ_TAB_H
