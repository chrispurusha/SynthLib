/*
 * SynthLib - the preset bar on a panel: Prev, Next, Load, the name and its slot, and the Presets menu.
 *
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
// Notes: Docs/code-notes/synthlibPresetBar.c.md - "// notes §k" refers there.

#ifndef SYNTHLIB_PRESET_BAR_H
#define SYNTHLIB_PRESET_BAR_H

#include <stdbool.h>

#include "utilsGraphics.h"
#include "synthlibPresets.h"

typedef struct {                                                             // notes §1
    const tSlpDesc * (*list)(void * user);                                   // the first row's list (sounds, kits)
    int (*current)(void * user, const tSlpDesc * d);                         // its slot, 1-based; 0 none
    void (*setCurrent)(void * user, const tSlpDesc * d, int slot);
    void (*readExtra)(void * user, const tSlpDesc * d, void * extra);        // the plug-in's own, as it is now
    void (*writeExtra)(void * user, const tSlpDesc * d, const void * extra); // and loaded
    const tSlpDesc * (*second)(void * user);                                 // notes §4: the row under it (patterns); NULL none
    double x;                                                                // notes §5: where Prev starts; 0 the usual 300
} tSlpBarHost;

void slpb_init(const tSlpBarHost * host);
// notes §6: the first row's lists as banks A, B, C..., NULL past the last; not called for one list
void slpb_set_banks(const tSlpDesc * (*bank)(void * user, int index, const char ** name));
void slpb_use_bank_names(int firstSlot);         // notes §10: "I-A 000", the lists' names and slots counted from firstSlot, for A001
// notes §7: called round the values of a load, for a plug-in that keeps the change from being heard; either may be NULL
void slpb_set_around(void ( *before )(void * user, const tSlpDesc * list), void (*after)(void * user, const tSlpDesc * list));
void slpb_draw(void * user);                     // from drawBefore
bool slpb_press(void * user, tCoord at);         // from press, release and key: true if taken
bool slpb_release(void * user, const void * held, tCoord at);
bool slpb_key(void * user, int glfwKey, unsigned int codepoint);
void slpb_load(void * user, int bank, int slot); // the first row's, 1-based slot; nothing for an empty one
void slpb_load_second(void * user, int slot);    // the second row's
void slpb_set_name(const char * name);           // notes §9: the first row's, as if renamed; NULL the slot's own again
void slpb_open_store(void * user);               // the first row's, as Store does
void slpb_open_menu(tCoord anchor);              // the menu bar's Presets

#endif // SYNTHLIB_PRESET_BAR_H
