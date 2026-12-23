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
// Notes: Docs/code-notes/presetBanks.c.md - "// notes §k" refers there.

#include <stdio.h>
#include <string.h>

#include "presetBanks.h"
#include "presetBanksPrivate.h"
#include "alertDialog.h"
#include "contextMenu.h"
#include "fileBrowser.h"

// ---- the menus and confirms - notes §7 --------------------------------------------------------------------

static tPresetBanks * gActive;   // the store the open file browser or confirm is for

static void tell_changed(tPresetBanks * pb, int bank, int to) {
    if (pb->changed != NULL) {
        pb->changed(bank, to);
    }
}

static void write_failed(const tPresetBanks * pb, const char * title) {
    char message[1200];

    snprintf(message, sizeof(message), "Could not write %s", pb->desc.path());
    show_alert(title, message);
}

static void on_incoming_confirmed(bool confirmed) {
    if (!confirmed || (gActive == NULL)) {
        return;
    }

    if (!preset_banks_store_all(gActive, gActive->incoming, gActive->incomingCount)) {
        write_failed(gActive, "Presets");
        return;
    }
    tell_changed(gActive, -1, -1);
}

static void confirm_add(tPresetBanks * pb, int start, int found, const char * from) {
    static char message[1400];
    char        first[8], last[8];
    bool        one;

    if (found == 0) {
        snprintf(message, sizeof(message), "No sounds found in %s", from);
        show_alert("Add Banks", message);
        return;
    }
    pb->incomingCount = start + found;
    preset_banks_bank_label(pb, pb->banks + 1, first, sizeof(first));
    preset_banks_bank_label(pb, preset_banks_banks_for(pb, pb->incomingCount), last, sizeof(last));
    one               = (strcmp(first, last) == 0);
    snprintf(message, sizeof(message), "Add the %d sound%s in %s as %s %s%s%s? The banks already there stay as they are.%s",
             found, (found == 1) ? "" : "s", from, one ? "bank" : "banks", first, one ? "" : "-", one ? "" : last,
             (pb->incomingCount >= preset_banks_capacity(pb)) ? " That reaches the last bank there is room for; anything after it is left out." : "");
    show_confirm("Add Banks", message, "Add", on_incoming_confirmed);
}

static void added(const char * path, bool folder) {
    tPresetBanks * pb = gActive;
    int            start, found;

    if ((pb == NULL) || (path == NULL) || (path[0] == '\0')) {
        return;
    }
    (void)preset_banks_refresh(pb);
    start = preset_banks_count(pb);
    memcpy(pb->incoming, pb->presets, (size_t)start * preset_banks_sound_size(pb));
    found = preset_banks_read(pb, path, folder, preset_banks_slot(pb, pb->incoming, start), preset_banks_capacity(pb) - start, true);

    preset_banks_fill_gaps(pb, preset_banks_slot(pb, pb->incoming, start), found);
    confirm_add(pb, start, found, path);
}

static void on_add_file(const char * path) {
    added(path, false);
}

static void on_add_folder(const char * path) {
    added(path, true);
}

static void open_browser(tPresetBanks * pb, bool folder, const char * title, tFileBrowserCallback callback) {
    gActive = pb;

    if (pb->startFolder != NULL) {
        set_file_browser_start_directory_provider(pb->startFolder);
    }

    if (folder) {
        open_file_browser_folder(callback, title);
    } else {
        open_file_browser_read(callback);
    }
}

void preset_banks_add(tPresetBanks * pb, bool folder) {
    (void)preset_banks_refresh(pb);

    if (preset_banks_count(pb) >= preset_banks_capacity(pb)) {
        char message[200];

        snprintf(message, sizeof(message), "There is no room for another bank: the presets already fill all %u.", pb->desc.maxBanks);
        show_alert("Add Banks", message);
        return;
    }
    memset(pb->incoming + ((size_t)preset_banks_count(pb) * preset_banks_sound_size(pb)), 0,
           (size_t)(preset_banks_capacity(pb) - preset_banks_count(pb)) * preset_banks_sound_size(pb));
    open_browser(pb, folder, "Add Banks from Folder", folder ? on_add_folder : on_add_file);
}

static void on_export_folder(const char * path) {
    tPresetBanks * pb = gActive;
    char           message[1200];
    int            written;

    if ((pb == NULL) || (path == NULL) || (path[0] == '\0')) {
        return;
    }
    written = preset_banks_write_folder(pb, path);

    if (written < preset_banks_count(pb)) {
        snprintf(message, sizeof(message), "Wrote %d of %d files to %s", written, preset_banks_count(pb), path);
        show_alert("Export Presets", message);
    }
}

void preset_banks_export_folder(tPresetBanks * pb) {
    open_browser(pb, true, "Export Presets to Folder", on_export_folder);
}

enum {
    eBankEarlier,
    eBankLater,
    eBankFirst,
    eBankLast,
    eBankRemove,
    eBankDeeds
};

static tPresetBanks * gMenuFor;   // the store the open Banks flyout is for

static void on_remove_confirmed(bool confirmed) {
    tPresetBanks * pb = gActive;

    if (!confirmed || (pb == NULL)) {
        return;
    }

    if (!preset_banks_remove(pb, pb->removeBank)) {
        write_failed(pb, "Remove Bank");
        return;
    }
    tell_changed(pb, pb->removeBank, 0);
}

static void confirm_remove(tPresetBanks * pb, int bank) {
    static char message[300];
    char        label[8];

    gActive        = pb;
    pb->removeBank = bank;
    preset_banks_bank_label(pb, bank, label, sizeof(label));
    snprintf(message, sizeof(message), "Remove bank %s and its %u presets, starting with \"%s\"? The banks after it move up one.%s",
             label, pb->desc.bankSize, preset_banks_name(pb, ((bank - 1) * (int)pb->desc.bankSize) + 1),
             (pb->banks <= (int)pb->desc.minBanks) ? " An Init bank takes the last place, so the instrument's own banks are always there." : "");
    show_confirm("Remove Bank", message, "Remove", on_remove_confirmed);
}

static void move(tPresetBanks * pb, int bank, int to) {
    to = (to < 1) ? 1 : ((to > pb->banks) ? pb->banks : to);

    if (to == bank) {
        return;
    }

    if (!preset_banks_move(pb, bank, to)) {
        write_failed(pb, "Move Bank");
        return;
    }
    tell_changed(pb, bank, to);
}

static void action_bank(int index) {
    tPresetBanks * pb    = gMenuFor;
    uint32_t       param = gContextMenu.items[index].param;
    int            bank  = (int)(param & 0xFFFFu);

    if (pb == NULL) {
        return;
    }
    (void)preset_banks_refresh(pb);

    if ((bank < 1) || (bank > pb->banks)) {
        return;
    }

    switch (param >> 16) {
        case eBankEarlier: move(pb, bank, bank - 1);
            break;
        case eBankLater:   move(pb, bank, bank + 1);
            break;
        case eBankFirst:   move(pb, bank, 1);
            break;
        case eBankLast:    move(pb, bank, pb->banks);
            break;
        default:           confirm_remove(pb, bank);
            break;
    }
}

#define BANK_ROWS    (16)

tMenuItem * preset_banks_menu(tPresetBanks * pb, tRgb colour, tRgb disabled, uint32_t * columns) {
    static const char *const kDeeds[eBankDeeds] = {"Move Earlier", "Move Later", "Move to First", "Move to Last", "Remove Bank..."};
    int                      banks;

    (void)preset_banks_refresh(pb);
    banks    = pb->banks;
    gMenuFor = pb;

    for (int b = 1; b <= banks; b++) {
        char        label[8];
        tMenuItem * deeds = pb->deeds + ((size_t)(b - 1) * 6u);

        preset_banks_bank_label(pb, b, label, sizeof(label));
        snprintf(pb->labels + ((size_t)(b - 1) * LABEL_LENGTH), LABEL_LENGTH, "Bank %s", label);

        for (int d = 0; d < eBankDeeds; d++) {
            bool usable = (((d != eBankEarlier) && (d != eBankFirst)) || (b > 1)) && (((d != eBankLater) && (d != eBankLast)) || (b < banks));

            deeds[d] = (tMenuItem){
                kDeeds[d], usable ? colour : disabled, usable ? action_bank : NULL, (uint32_t)b | ((uint32_t)d << 16), NULL, 0, 0.0, NULL
            };
        }

        deeds[eBankDeeds] = (tMenuItem){
            NULL, colour, NULL, 0, NULL, 0, 0.0, NULL
        };
        pb->menu[b - 1]   = (tMenuItem){
            pb->labels + ((size_t)(b - 1) * LABEL_LENGTH), colour, NULL, 0, deeds, 0, 0.0, NULL
        };
    }

    pb->menu[banks] = (tMenuItem){
        NULL, colour, NULL, 0, NULL, 0, 0.0, NULL
    };
    *columns        = (uint32_t)((banks + BANK_ROWS - 1) / BANK_ROWS);
    return pb->menu;
}
