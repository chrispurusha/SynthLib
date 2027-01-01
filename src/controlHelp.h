/*
 * SynthLib - what a control does, by its name and the section it stands in: the words of its tooltip.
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

#ifndef __SYNTHLIB_CONTROL_HELP_H__
#define __SYNTHLIB_CONTROL_HELP_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Notes: Docs/code-notes/controlHelp.c.md. In section and label, '*' is anything, '#' a number, '|' parts one
// pattern from the next, and case does not matter.
typedef struct {
    const char * section;   // its section's title, or its page's; NULL any
    const char * label;
    const char * help;      // a sentence or two: what turning it does to the sound
} tSynthLibHelp;

// The product's own first, then the words every synth shares; NULL where neither has any
const char * synthlib_help_find(const tSynthLibHelp * own, uint32_t count, const char * page, const char * section, const char * label);
const char * synthlib_help_button(const char * text);       // a bar's button by what is written on it: "< Prev"
bool synthlib_help_matches(const char * patterns, const char * text);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_CONTROL_HELP_H__
