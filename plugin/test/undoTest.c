/*
 * SynthLib - offline checks of synthlibUndo.c.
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
// Notes: Docs/code-notes/synthlibUndo.md - "// notes §k" refers there.

#include <stdio.h>
#include <string.h>

#include "synthlibUndo.h"

#define PARAMS    (8)

// two fake instances, each a parameter array; edit() is what synthlib_plugin_param_edited() does with undo
static double gA[PARAMS];
static double gB[PARAMS];
static int    gFailed;
static int    gChecks;

static double * values_of(void * inst) {
    return (inst == (void *)gA) ? gA : gB;
}

static void edit(void * inst, uint32_t id, double v) {
    if (synthlib_undo_wants(inst)) {
        synthlib_undo_record(inst, id, values_of(inst)[id], v);
    }
    values_of(inst)[id] = v;
}

static void check(int ok, const char * what) {
    gChecks++;

    if (!ok) {
        gFailed++;
        printf("FAIL: %s\n", what);
    }
}

static const char * title(uint32_t id) {
    static const char * names[PARAMS] = {"Cutoff", "Resonance", "", NULL, "Attack", "Decay", "Sustain", "Release"};

    return names[id];
}

// a product's own state: a name, and a tab shown (byte 0) that is not an edit
typedef struct {
    uint8_t tab;
    char    name[15];
} tFakeState;

static tFakeState gState;
static int        gSetStates;

static size_t get_state(void * inst, void * out, size_t len) {
    (void)inst;

    if ((out != NULL) && (len >= sizeof(gState))) {
        memcpy(out, &gState, sizeof(gState));
    }
    return sizeof(gState);
}

static void set_state(void * inst, const void * data, size_t len) {
    (void)inst;

    if (len == sizeof(gState)) {
        memcpy(&gState, data, len);
        gSetStates++;
    }
}

static int label_is(void * inst, bool redo, const char * want) {
    const char * got = synthlib_undo_next_label(inst, redo);

    return (want == NULL) ? (got == NULL) : ((got != NULL) && (strcmp(got, want) == 0));
}

int main(void) {
    void * a = gA;
    void * b = gB;

    synthlib_undo_set_titler(title);

    // nothing recorded outside a step
    edit(a, 0, 0.5);
    check(label_is(a, false, NULL), "an edit outside a gesture is not recorded");

    // a drag: many edits of one parameter, one step, the first before and the last after
    synthlib_undo_open(a);
    edit(a, 0, 0.6);
    edit(a, 0, 0.7);
    edit(a, 0, 0.8);
    synthlib_undo_commit(a);
    check(label_is(a, false, "Cutoff"), "a drag is one step named for its control");
    check(synthlib_undo_step(a, false, edit) && (gA[0] == 0.5), "undo puts the drag's start back");
    check(label_is(a, false, NULL) && label_is(a, true, "Cutoff"), "the step moves to redo");
    check(synthlib_undo_step(a, true, edit) && (gA[0] == 0.8), "redo puts its end back");
    check(!synthlib_undo_step(a, true, edit), "nothing more to redo");

    // undo's own edits are not recorded, even inside a gesture
    synthlib_undo_open(a);
    check(synthlib_undo_step(a, false, edit) && (gA[0] == 0.5), "undo inside a gesture");
    synthlib_undo_commit(a);
    check(label_is(a, true, "Cutoff") && label_is(a, false, NULL), "and records nothing new");
    (void)synthlib_undo_step(a, true, edit);

    // a preset: several parameters, one step, undone in reverse; a label given wins
    gA[4] = 0.1;
    gA[5] = 0.2;
    synthlib_undo_open(a);
    synthlib_undo_label(a, "Load Preset");
    edit(a, 4, 0.9);
    edit(a, 5, 0.9);
    edit(a, 4, 0.3);
    synthlib_undo_commit(a);
    check(label_is(a, false, "Load Preset"), "a named step keeps its name");
    (void)synthlib_undo_step(a, false, edit);
    check((gA[4] == 0.1) && (gA[5] == 0.2), "a multi-parameter step undoes every one");
    (void)synthlib_undo_step(a, true, edit);
    check((gA[4] == 0.3) && (gA[5] == 0.9), "and redoes every one");

    // unnamed, several parameters; a parameter with no title
    synthlib_undo_open(a);
    edit(a, 6, 0.4);
    edit(a, 7, 0.4);
    synthlib_undo_commit(a);
    check(label_is(a, false, "Changes"), "several parameters unnamed read Changes");
    synthlib_undo_open(a);
    edit(a, 2, 0.4);
    synthlib_undo_commit(a);
    check(label_is(a, false, "Edit"), "an untitled parameter reads Edit");

    // a drag back to where it started, and a click with no edit, leave nothing
    synthlib_undo_open(a);
    edit(a, 1, 0.9);
    edit(a, 1, 0.0);
    synthlib_undo_commit(a);
    synthlib_undo_open(a);
    synthlib_undo_commit(a);
    check(label_is(a, false, "Edit"), "no change makes no step");

    // a new edit ends the redo trail
    (void)synthlib_undo_step(a, false, edit);
    check(label_is(a, true, "Edit"), "redo available");
    synthlib_undo_open(a);
    edit(a, 0, 0.1);
    synthlib_undo_commit(a);
    check(label_is(a, true, NULL), "a new edit clears redo");

    // a lost release: the next press keeps the open step
    synthlib_undo_open(a);
    edit(a, 1, 0.33);
    synthlib_undo_open(a);
    edit(a, 0, 0.44);
    synthlib_undo_commit(a);
    check(label_is(a, false, "Cutoff"), "the second gesture is its own step");
    (void)synthlib_undo_step(a, false, edit);
    check(label_is(a, false, "Resonance") && (gA[1] == 0.33), "the first was kept");

    // instances are their own
    synthlib_undo_open(b);
    edit(b, 0, 0.9);
    synthlib_undo_commit(b);
    check(label_is(b, false, "Cutoff") && label_is(a, false, "Resonance"), "each instance its own stack");
    synthlib_undo_forget(b);
    check(label_is(b, false, NULL), "forget drops an instance's stack");
    check(!synthlib_undo_step(b, false, edit), "and there is nothing to undo");

    // depth: the oldest steps go
    for (int i = 0; i < 100; i++) {
        synthlib_undo_open(a);
        edit(a, 3, (double)(i + 1) / 100.0);
        synthlib_undo_commit(a);
    }

    int steps = 0;

    while (synthlib_undo_step(a, false, edit)) {
        steps++;
    }
    check(steps == (int)SYNTHLIB_UNDO_DEPTH, "the stack is bounded");
    check(gA[3] == 36.0 / 100.0, "and undoes to the oldest it kept");

    synthlib_undo_forget(a);

    // the product's own state (notes §6): a name typed, a sample loaded
    synthlib_undo_state_ignore(a, 0, 1);
    synthlib_undo_attach(a, get_state, set_state);
    strcpy(gState.name, "Init");
    gA[0]      = 0.5;
    synthlib_undo_open(a);
    strcpy(gState.name, "Warm Pad");
    synthlib_undo_commit(a);
    check(label_is(a, false, "Changes"), "a change to the state alone is a step");
    synthlib_undo_open(a);
    gState.tab = 3;
    synthlib_undo_commit(a);
    check(label_is(a, true, NULL) && label_is(a, false, "Changes"), "a tab shown is no step");
    check(synthlib_undo_step(a, false, edit) && (strcmp(gState.name, "Init") == 0), "undo puts the name back");
    check(gState.tab == 3, "and leaves the tab shown alone");
    check(synthlib_undo_step(a, true, edit) && (strcmp(gState.name, "Warm Pad") == 0), "redo puts it back again");

    // a preset: values and state together, one step
    synthlib_undo_open(a);
    synthlib_undo_label(a, "Load Preset");
    strcpy(gState.name, "Bass");
    edit(a, 0, 0.9);
    synthlib_undo_commit(a);
    gSetStates = 0;
    (void)synthlib_undo_step(a, false, edit);
    check((strcmp(gState.name, "Warm Pad") == 0) && (gA[0] == 0.5) && (gSetStates == 1), "a preset's values and state undo together");
    (void)synthlib_undo_step(a, true, edit);
    check((strcmp(gState.name, "Bass") == 0) && (gA[0] == 0.9), "and redo together");

    // a parameter step leaves the state alone
    synthlib_undo_open(a);
    edit(a, 1, 0.25);
    synthlib_undo_commit(a);
    gSetStates = 0;
    (void)synthlib_undo_step(a, false, edit);
    check(gSetStates == 0, "a step without state calls no setState");

    synthlib_undo_forget(a);
    printf("%d checks, %d failed\n", gChecks, gFailed);
    return (gFailed == 0) ? 0 : 1;
}
