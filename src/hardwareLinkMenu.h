/*
 * SynthLib - common library for synthesizer editor applications.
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
// Notes: Docs/code-notes/hardwareLink.c.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_HARDWARE_LINK_MENU_H__
#define __SYNTHLIB_HARDWARE_LINK_MENU_H__

#include "contextMenu.h"
#include "hardwareLink.h"

#ifdef __cplusplus
extern "C" {
#endif

// notes §1: the machine's MIDI outputs as a menu, and the choice kept in the plug-in's preferences under prefKey,
// restored here. defaultLabel: the item that goes back to the default port, NULL for none
void hardware_link_menu_init(const char * prefKey, const char * defaultLabel);
void hardware_link_port_menu(tCoord anchor);
tMenuItem * hardware_link_port_items(void);    // the same as a flyout, good until the next call

// notes §10: what a Help menu says of the link, the same for every instrument: how to set it up, and how to use it in a
// project. setup: how to choose its port and channel. playing: a way to play it besides a MIDI track, NULL for none.
// Good until the next call
const char * hardware_link_help_setup(const char * instrument, const char * setup);
const char * hardware_link_help_project(const char * instrument, const char * playing);

// A whole Help menu: the product's own topics, those two, updates and About
typedef struct {
    const char *      about;         // "About <product>..."
    const char *      instrument;
    const char *      setup;
    const tMenuItem * topics;        // ends with a NULL label
    void (*showUpdates)(int index);
    void (*showAbout)(int index);
} tHardwareLinkHelp;

void hardware_link_help_menu(tCoord anchor, const tHardwareLinkHelp * help);   // help: static storage

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_HARDWARE_LINK_MENU_H__
