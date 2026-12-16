/*
 * SynthLib - a sound's name, shown on a button and edited in place.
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

// Notes: Docs/code-notes/synthlibNameField.md - "// notes §k" refers there.

#ifndef SYNTHLIB_NAME_FIELD_H
#define SYNTHLIB_NAME_FIELD_H

#include <stdbool.h>
#include <stdint.h>

#include "synthlibTypes.h"
#include "utilsGraphics.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_NAME_FIELD_MAX    (64)

typedef void (*tSynthLibNameCommit)(void * context, const char * name);

// notes §1: one per panel; set maxLength, capitals and commit once, the rest is the field's own
typedef struct {
    uint32_t            maxLength;   // the instrument's name length
    bool                capitals;    // typing gives capitals, as the instrument's names are
    tSynthLibNameCommit commit;      // the edited name, on Return or a press elsewhere
    void *              context;
    bool                active;
    char                buffer[SYNTHLIB_NAME_FIELD_MAX + 1];
    uint32_t            cursor;
    tRectangle          rect;
} tSynthLibNameField;

// Draws the name, or the edit with its cursor, at x, y; width from sizing, the widest name it must hold
void synthlib_name_field_draw(tSynthLibNameField * field, tArea area, double x, double y, double height, const char * sizing, const char * name);

// notes §2: a press on the field starts an edit (true: the press was the field's); a press elsewhere commits one
bool synthlib_name_field_press(tSynthLibNameField * field, tCoord at, const char * name);

// Starts an edit from the menu, as a press on the field does
void synthlib_name_field_begin(tSynthLibNameField * field, const char * name);

// notes §3: Return keeps it, Escape drops it; true when the key was the field's
bool synthlib_name_field_key(tSynthLibNameField * field, int glfwKey, unsigned int codepoint);

#ifdef __cplusplus
}
#endif

#endif // SYNTHLIB_NAME_FIELD_H
