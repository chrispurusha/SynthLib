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

#include "alertDialog.h"
#include "contextMenu.h"
#include "hardwareLinkMenu.h"
#include "prefs.h"

#define MAX_PORTS         (64)
#define MAX_HELP_ITEMS    (16)
#define NAME_LENGTH       (256)
#define ITEM              (tRgb)RGB_GREY_3
#define ITEM_DISABLED     (tRgb)RGB_GREY_5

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

// ---- Help - notes §10 -----------------------------------------------------------------------------------------

static char gHelp[2400];

const char * hardware_link_help_setup(const char * instrument, const char * setup) {
    snprintf(gHelp, sizeof(gHelp),
             "Link makes this plug-in the editor of a real %s: it gets the sound when a project opens, with or without this "
             "window, and every change after that. (On a Mac.)\n\n"
             "1. %s\n"
             "2. Turn on Link, in HARDWARE on the GLOBAL page. The sound goes at once, in place of the one being edited on the "
             "instrument: if you want that one, store it there first.\n"
             "3. Engine: On, the plug-in plays too. Off, only the instrument does.\n\n"
             "Only the sound being edited is replaced. Link never writes to the instrument's stored sounds.\n\n"
             "Amber on Link: NO PORT, the instrument is off or not connected; NO REPLY, it does not answer; BUSY, another copy "
             "of the plug-in has it. Link keeps trying, and sends the sound when it can.",
             instrument, setup);
    return gHelp;
}

const char * hardware_link_help_project(const char * instrument, const char * playing) {
    snprintf(gHelp, sizeof(gHelp),
             "Notes: either turn on Notes, in HARDWARE, and the plug-in's own track plays the %s, with bend and pedals; "
             "or leave it off and use a MIDI track that plays to its port and channel. Not both, or each note sounds twice.%s%s\n\n"
             "Sound: the instrument is heard through your audio interface. Bring it in on an audio track. The plug-in's FX version can go "
             "on that track, in place of this one: the sound passes through it unchanged, and a MIDI track plays the instrument.\n\n"
             "Export: an offline export runs without the instrument. Record it to an audio track first, or export in real "
             "time.\n\n"
             "Opening a project: the instrument may be switched on before or after. It gets the project's sound as soon as it "
             "is there.\n\n"
             "Several tracks: one copy of the plug-in has the instrument at a time. For a second part, record the first, turn "
             "its Link off and turn on the other's.",
             instrument, (playing != NULL) ? " " : "", (playing != NULL) ? playing : "");
    return gHelp;
}

static const tHardwareLinkHelp * gHelpMenu;

static void action_setup(int index) {
    (void)index;
    show_alert("Using the Hardware", hardware_link_help_setup(gHelpMenu->instrument, gHelpMenu->setup));
}

static void action_project(int index) {
    (void)index;
    show_alert("Hardware in a Project", hardware_link_help_project(gHelpMenu->instrument, NULL));
}

void hardware_link_help_menu(tCoord anchor, const tHardwareLinkHelp * help) {
    static tMenuItem items[MAX_HELP_ITEMS];
    const tMenuItem  own[]    = {
        {"Using the Hardware...",    ITEM,            action_setup,      0, NULL, 0, 0.0, NULL},
        {"Hardware in a Project...", ITEM,            action_project,    0, NULL, 0, 0.0, NULL},
        {"Check for Updates...",     ITEM,            help->showUpdates, 0, NULL, 0, 0.0, NULL},
        {help->about,                ITEM,            help->showAbout,   0, NULL, 0, 0.0, NULL},
        {NULL,                       (tRgb)RGB_BLACK, NULL,              0, NULL, 0, 0.0, NULL},
    };
    const int        ownCount = (int)(sizeof(own) / sizeof(own[0]));
    int              count    = 0;

    gHelpMenu = help;

    for (int i = 0; (help->topics[i].label != NULL) && (count < (MAX_HELP_ITEMS - ownCount)); i++) {
        items[count++] = help->topics[i];
    }

    memcpy(&items[count], own, sizeof(own));
    open_context_menu(anchor, items, 0, 0.0);
}
