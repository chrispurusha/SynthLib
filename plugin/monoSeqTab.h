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

#endif // MONO_SEQ_TAB_H
