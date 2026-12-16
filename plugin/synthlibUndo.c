/*
 * SynthLib - undo and redo for a plug-in's own edits.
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
#include <stdlib.h>
#include <string.h>

#include "synthlibUndo.h"

#define MAX_INSTANCES    (64u)   // notes §1: beyond this an instance simply has no undo
#define MAX_IGNORED      (4u)

typedef struct {
    uint32_t id;
    double   before;
    double   after;
} tEdit;

typedef struct {
    uint8_t * data;
    size_t    length;
} tBlob;

typedef struct {
    char     label[SYNTHLIB_UNDO_LABEL_MAX];
    tEdit *  edits;
    uint32_t count;
    uint32_t capacity;
    tBlob    stateBefore;   // notes §6: both empty when the step left the state alone
    tBlob    stateAfter;
} tStep;

typedef struct {
    void *   inst;
    tStep    undo[SYNTHLIB_UNDO_DEPTH];   // oldest first
    uint32_t undoCount;
    tStep    redo[SYNTHLIB_UNDO_DEPTH];   // the next to redo last
    uint32_t redoCount;
    tStep    open;
    bool     isOpen;
    bool     applying;
    size_t   (*getState)(void * inst, void * out, size_t len);
    void     (*setState)(void * inst, const void * data, size_t len);
    tBlob    openState;     // the state when the open step began
    size_t   ignoreOffset[MAX_IGNORED];
    size_t   ignoreLength[MAX_IGNORED];
    uint32_t ignoreCount;
} tStack;

static tStack *  gStacks[MAX_INSTANCES];
static tStack *  gCurrent;   // the stack whose step was opened last
static const char * (*gTitler)(uint32_t id);

static tStack * stack_for(void * inst, bool create) {
    tStack ** freeSlot = NULL;

    for (uint32_t i = 0; i < MAX_INSTANCES; i++) {
        if ((gStacks[i] != NULL) && (gStacks[i]->inst == inst)) {
            return gStacks[i];
        }

        if ((gStacks[i] == NULL) && (freeSlot == NULL)) {
            freeSlot = &gStacks[i];
        }
    }

    if (!create || (freeSlot == NULL) || (inst == NULL)) {
        return NULL;
    }
    *freeSlot = calloc(1, sizeof(tStack));

    if (*freeSlot != NULL) {
        (*freeSlot)->inst = inst;
    }
    return *freeSlot;
}

static void blob_free(tBlob * blob) {
    free(blob->data);
    blob->data   = NULL;
    blob->length = 0;
}

static void step_free(tStep * step) {
    free(step->edits);
    blob_free(&step->stateBefore);
    blob_free(&step->stateAfter);
    memset(step, 0, sizeof(*step));
}

static tBlob state_now(const tStack * s) {
    tBlob  blob = {NULL, 0};
    size_t need = (s->getState != NULL) ? s->getState(s->inst, NULL, 0) : 0;

    if (need > 0) {
        blob.data = malloc(need);

        if (blob.data != NULL) {
            blob.length = s->getState(s->inst, blob.data, need);
        }
    }
    return blob;
}

static bool ignored(const tStack * s, size_t at) {
    for (uint32_t i = 0; i < s->ignoreCount; i++) {
        if ((at >= s->ignoreOffset[i]) && (at < (s->ignoreOffset[i] + s->ignoreLength[i]))) {
            return true;
        }
    }

    return false;
}

static bool state_same(const tStack * s, const tBlob * a, const tBlob * b) {
    if (a->length != b->length) {
        return false;
    }

    for (size_t i = 0; i < a->length; i++) {
        if ((a->data[i] != b->data[i]) && !ignored(s, i)) {
            return false;
        }
    }

    return true;
}

// notes §6: the bytes it ignores keep their present values, so an undo does not move them
static void state_restore(const tStack * s, const tBlob * to) {
    if ((s->setState == NULL) || (to->data == NULL)) {
        return;
    }
    tBlob   now  = (s->ignoreCount > 0) ? state_now(s) : (tBlob){NULL, 0};
    uint8_t * copy = malloc(to->length);

    if (copy == NULL) {
        blob_free(&now);
        return;
    }
    memcpy(copy, to->data, to->length);

    for (size_t i = 0; (now.length == to->length) && (i < to->length); i++) {
        if (ignored(s, i)) {
            copy[i] = now.data[i];
        }
    }

    s->setState(s->inst, copy, to->length);
    free(copy);
    blob_free(&now);
}

static void steps_free(tStep * steps, uint32_t * count) {
    for (uint32_t i = 0; i < *count; i++) {
        step_free(&steps[i]);
    }

    *count = 0;
}

// notes §5: the label it shows in the Edit menu
static void step_name(tStep * step) {
    if (step->label[0] != '\0') {
        return;
    }
    bool         oneId = (step->count > 0);   // none: a change to the state alone

    for (uint32_t i = 1; i < step->count; i++) {
        oneId = oneId && (step->edits[i].id == step->edits[0].id);
    }
    const char * title = (oneId && (gTitler != NULL)) ? gTitler(step->edits[0].id) : NULL;

    snprintf(step->label, sizeof(step->label), "%s", ((title != NULL) && (title[0] != '\0')) ? title : (oneId ? "Edit" : "Changes"));
}

void synthlib_undo_open(void * inst) {
    synthlib_undo_commit(inst);   // notes §2

    tStack * s = stack_for(inst, true);

    if (s != NULL) {
        s->isOpen = true;
        gCurrent  = s;
        blob_free(&s->openState);
        s->openState = state_now(s);
    }
}

void synthlib_undo_label(void * inst, const char * label) {
    tStack * s = stack_for(inst, false);

    if ((s != NULL) && s->isOpen && (label != NULL)) {
        snprintf(s->open.label, sizeof(s->open.label), "%s", label);
    }
}

void synthlib_undo_label_current(const char * label) {
    if ((gCurrent != NULL) && gCurrent->isOpen) {
        synthlib_undo_label(gCurrent->inst, label);
    }
}

void synthlib_undo_commit(void * inst) {
    tStack * s = stack_for(inst, false);

    if ((s == NULL) || !s->isOpen) {
        return;
    }
    s->isOpen = false;

    // an edit that came back to where it started is no change
    uint32_t kept = 0;

    for (uint32_t i = 0; i < s->open.count; i++) {
        if (s->open.edits[i].before != s->open.edits[i].after) {
            s->open.edits[kept++] = s->open.edits[i];
        }
    }

    s->open.count = kept;

    tBlob    after = state_now(s);

    if ((s->openState.data != NULL) && (after.data != NULL) && !state_same(s, &s->openState, &after)) {
        s->open.stateBefore = s->openState;
        s->open.stateAfter  = after;
        s->openState        = (tBlob){NULL, 0};
    } else {
        blob_free(&after);
        blob_free(&s->openState);
    }

    if ((kept == 0) && (s->open.stateAfter.data == NULL)) {
        step_free(&s->open);
        return;
    }
    step_name(&s->open);

    if (s->undoCount == SYNTHLIB_UNDO_DEPTH) {
        step_free(&s->undo[0]);
        memmove(&s->undo[0], &s->undo[1], (SYNTHLIB_UNDO_DEPTH - 1u) * sizeof(tStep));
        s->undoCount--;
    }
    s->undo[s->undoCount++] = s->open;
    memset(&s->open, 0, sizeof(s->open));
    steps_free(s->redo, &s->redoCount);   // a new edit ends the redo trail
}

bool synthlib_undo_wants(void * inst) {
    tStack * s = stack_for(inst, false);

    return (s != NULL) && s->isOpen && !s->applying;
}

void synthlib_undo_record(void * inst, uint32_t id, double before, double after) {
    tStack * s = stack_for(inst, false);

    if ((s == NULL) || !s->isOpen || s->applying) {
        return;
    }
    tStep *  step = &s->open;

    for (uint32_t i = 0; i < step->count; i++) {   // the first before stands, the last after
        if (step->edits[i].id == id) {
            step->edits[i].after = after;
            return;
        }
    }

    if (step->count == step->capacity) {
        uint32_t capacity = (step->capacity == 0u) ? 8u : (step->capacity * 2u);
        tEdit *  grown    = realloc(step->edits, capacity * sizeof(tEdit));

        if (grown == NULL) {
            return;
        }
        step->edits    = grown;
        step->capacity = capacity;
    }
    step->edits[step->count++] = (tEdit){
        id, before, after
    };
}

bool synthlib_undo_step(void * inst, bool redo, void (*apply)(void * inst, uint32_t id, double normalized)) {
    tStack * s = stack_for(inst, false);

    if (s == NULL) {
        return false;
    }
    synthlib_undo_commit(inst);

    tStep *    from      = redo ? s->redo : s->undo;
    uint32_t * fromCount = redo ? &s->redoCount : &s->undoCount;
    tStep *    to        = redo ? s->undo : s->redo;
    uint32_t * toCount   = redo ? &s->undoCount : &s->redoCount;

    if (*fromCount == 0) {
        return false;
    }
    tStep      step      = from[--(*fromCount)];

    s->applying = true;   // notes §3: what apply() sends is not recorded again
    state_restore(s, redo ? &step.stateAfter : &step.stateBefore);   // notes §6: the state first, then the values

    for (uint32_t k = 0; k < step.count; k++) {   // undo backwards, redo forwards
        const tEdit * e = &step.edits[redo ? k : (step.count - 1u - k)];

        apply(inst, e->id, redo ? e->after : e->before);
    }

    s->applying = false;

    if (*toCount == SYNTHLIB_UNDO_DEPTH) {
        step_free(&to[0]);
        memmove(&to[0], &to[1], (SYNTHLIB_UNDO_DEPTH - 1u) * sizeof(tStep));
        (*toCount)--;
    }
    to[(*toCount)++] = step;
    return true;
}

const char * synthlib_undo_next_label(void * inst, bool redo) {
    tStack * s = stack_for(inst, false);

    if (s == NULL) {
        return NULL;
    }

    if (redo) {
        return (s->redoCount > 0) ? s->redo[s->redoCount - 1u].label : NULL;
    }
    return (s->undoCount > 0) ? s->undo[s->undoCount - 1u].label : NULL;
}

void synthlib_undo_attach(void * inst, size_t (*getState)(void * inst, void * out, size_t len),
                          void (*setState)(void * inst, const void * data, size_t len)) {
    tStack * s = stack_for(inst, true);

    if (s != NULL) {
        s->getState = getState;
        s->setState = setState;
    }
}

void synthlib_undo_state_ignore(void * inst, size_t offset, size_t length) {
    tStack * s = stack_for(inst, true);

    if ((s != NULL) && (s->ignoreCount < MAX_IGNORED)) {
        s->ignoreOffset[s->ignoreCount] = offset;
        s->ignoreLength[s->ignoreCount] = length;
        s->ignoreCount++;
    }
}

void synthlib_undo_set_titler(const char * (*title)(uint32_t id)) {
    gTitler = title;
}

void synthlib_undo_forget(void * inst) {
    for (uint32_t i = 0; i < MAX_INSTANCES; i++) {
        if ((gStacks[i] != NULL) && (gStacks[i]->inst == inst)) {
            steps_free(gStacks[i]->undo, &gStacks[i]->undoCount);
            steps_free(gStacks[i]->redo, &gStacks[i]->redoCount);
            step_free(&gStacks[i]->open);
            blob_free(&gStacks[i]->openState);

            if (gCurrent == gStacks[i]) {
                gCurrent = NULL;
            }
            free(gStacks[i]);
            gStacks[i] = NULL;
        }
    }
}
