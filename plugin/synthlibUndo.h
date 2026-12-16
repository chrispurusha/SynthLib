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

#ifndef SYNTHLIB_UNDO_H
#define SYNTHLIB_UNDO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_UNDO_DEPTH        (64u)   // steps kept each way, per instance
#define SYNTHLIB_UNDO_LABEL_MAX    (48u)

// Main thread only, every one of these (notes §1).

// notes §2: a gesture starts (a press, a key); a step still open from one whose release never came is kept first
void synthlib_undo_open(void * inst);
void synthlib_undo_label(void * inst, const char * label);   // names the open step: "Load Preset"
void synthlib_undo_label_current(const char * label);        // the same for the step opened last, any instance
void synthlib_undo_commit(void * inst);                      // an empty or unchanged step is dropped

// notes §3: from synthlib_plugin_param_edited(); true while a step is open and nothing is being undone
bool synthlib_undo_wants(void * inst);
void synthlib_undo_record(void * inst, uint32_t id, double before, double after);

// notes §4: undo (redo false) or redo the next step, each value through apply(); false if there was none
bool synthlib_undo_step(void * inst, bool redo, void (*apply)(void * inst, uint32_t id, double normalized));
const char * synthlib_undo_next_label(void * inst, bool redo);   // NULL when there is nothing to undo or redo

// notes §6: the plug-in's own state (what its wrapper does not keep as parameters), snapshotted around each step.
// The wrappers attach it when they create an instance; a product marks bytes that are not edits (a tab shown).
void synthlib_undo_attach(void * inst, size_t (*getState)(void * inst, void * out, size_t len),
                          void (*setState)(void * inst, const void * data, size_t len));
void synthlib_undo_state_ignore(void * inst, size_t offset, size_t length);

void synthlib_undo_set_titler(const char * (*title)(uint32_t id)); // a parameter's name, for a step's label
void synthlib_undo_forget(void * inst);                            // the instance is going: its stack with it

#ifdef __cplusplus
}
#endif

#endif // SYNTHLIB_UNDO_H
