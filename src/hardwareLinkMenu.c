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

#include <stdio.h>
#include <string.h>

#include "contextMenu.h"
#include "hardwareLinkMenu.h"
#include "prefs.h"

#define MAX_PORTS        (64)
#define NAME_LENGTH      (256)
#define ITEM             (tRgb)RGB_GREY_3
#define ITEM_DISABLED    (tRgb)RGB_GREY_5

static const char * gPrefKey;
static const char * gDefaultLabel;
static char         gNames[MAX_PORTS][NAME_LENGTH];
static char         gLabels[MAX_PORTS + 1][NAME_LENGTH + 4];
static tMenuItem    gItems[MAX_PORTS + 2];

void hardware_link_menu_init(const char * prefKey, const char * defaultLabel) {
    gPrefKey      = prefKey;
    gDefaultLabel = defaultLabel;
    hardware_link_set_port(prefs_get_string(prefKey, ""));
}

static void action_port(int index) {
    int port = (int)gContextMenu.items[index].param;

    hardware_link_set_port((port < 0) ? "" : gNames[port]);
    prefs_set_string(gPrefKey, hardware_link_chosen_port());
    (void)hardware_link_identify_start();      // notes §5: the plug-in takes the id from the reply
}

static void add_item(int at, bool current, const char * text, int port) {
    snprintf(gLabels[at], sizeof(gLabels[at]), "%s%s", current ? "* " : "", text);
    gItems[at] = (tMenuItem){
        gLabels[at], ITEM, action_port, (uint32_t)port, NULL, 0, 0.0, NULL
    };
}

tMenuItem * hardware_link_port_items(void) {
    bool byDefault = (gDefaultLabel != NULL) && (hardware_link_chosen_port()[0] == '\0');
    int  inUse     = byDefault ? -1 : hardware_link_port_index();
    int  count = 0, names = 0;

    if (gDefaultLabel != NULL) {
        add_item(count++, byDefault, gDefaultLabel, -1);
    }

    for (int i = 0; (i < hardware_link_port_count()) && (names < MAX_PORTS); i++) {
        if (hardware_link_port_name(i, gNames[names], sizeof(gNames[names]))) {
            add_item(count++, i == inUse, gNames[names], names);
            names++;
        }
    }

    if (count == 0) {
        gItems[count++] = (tMenuItem){
            "No MIDI outputs", ITEM_DISABLED, NULL, 0, NULL, 0, 0.0, NULL
        };
    }
    gItems[count] = (tMenuItem){
        NULL, (tRgb)RGB_BLACK, NULL, 0, NULL, 0, 0.0, NULL
    };
    return gItems;
}

void hardware_link_port_menu(tCoord anchor) {
    open_context_menu(anchor, hardware_link_port_items(), 0, 0.0);
}
