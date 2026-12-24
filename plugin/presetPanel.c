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
// Notes: Docs/code-notes/presetPanel.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "presetPanel.h"
#include "alertDialog.h"
#include "bankBrowser.h"
#include "buttonPress.h"
#include "contextMenu.h"
#include "fileBrowser.h"
#include "geometry.h"
#include "soundFiles.h"
#include "synthlibDefs.h"
#include "synthlibGlobals.h"
#include "synthlibNameField.h"
#include "synthlibPanelUi.h"
#include "synthlibPopups.h"
#include "utilsGraphics.h"

#define BUTTON_H         (14.0)
#define BUTTON_GAP       (6.0)
#define MARGIN_X         (16.0)
#define TEXT_H           (11.0)
#define FILE_SOUNDS      (4096)   // in one file
#define FILE_BANK        (128)    // a file's sounds are listed in banks of this many
#define ITEM             (tRgb)RGB_GREY_3
#define ITEM_DISABLED    (tRgb)RGB_GREY_5

static const tPresetPanelDesc * gDesc;
static const tPresetPanelHost * gHost;
static void *                   gUser;
static tPresetBanks *           gBanks;
static const tPresetBanksDesc * gStore;

static char                     gFile[1024];
static int                      gFileIndex;
static int                      gPreset;
static bool                     gEdited;

static tRectangle               gPrevRect, gNextRect, gLoadRect;
static tSynthLibNameField       gName;

// the browser's rows, for the presets and for a file's sounds
static tBankBrowserItem *       gItems;
static char *                   gItemNames;
static size_t                   gItemNameSize;
static uint32_t *               gOrder;

// notes §2: the sounds of the file the sound came from, read again only when the file changes
static uint8_t *                gFileSounds;
static int                      gFileCount;
static char                     gFileRead[1024];

static const char * start_folder(void) {
    static char folder[1024];
    char *      slash;

    snprintf(folder, sizeof(folder), "%s", gFile);
    slash  = strrchr(folder, '/');

    if (slash == NULL) {
        return gDesc->soundsFolder();
    }
    *slash = '\0';
    return folder;
}

// presetBanks moved or removed a bank: the preset this editor is on follows
static void banks_changed(int bank, int to) {
    if (bank > 0) {
        gPreset = preset_banks_follow(gPreset, (int)gStore->bankSize, bank, to);
    }
}

static void rename_sound(void * context, const char * name) {
    (void)context;

    if (gUser != NULL) {
        gHost->rename(gUser, name);
    }
}

static int preset_count(void) {
    return (gDesc->count != NULL) ? gDesc->count() : preset_banks_count(gBanks);
}

static const char * stored_name(int number) {
    return (gDesc->name != NULL) ? gDesc->name(number) : preset_banks_name(gBanks, number);
}

void preset_panel_init(const tPresetPanelDesc * desc, const tPresetPanelHost * host) {
    size_t rows;

    gDesc           = desc;
    gHost           = host;
    gBanks          = desc->banks();
    gStore          = preset_banks_desc(gBanks);
    rows            = (size_t)preset_banks_capacity(gBanks);
    rows            = (rows > FILE_SOUNDS) ? rows : FILE_SOUNDS;

    if (gItems == NULL) {
        gItemNameSize = gStore->nameLength + 16u;
        gItems        = calloc(rows, sizeof(*gItems));
        gItemNames    = calloc(rows, gItemNameSize);
        gOrder        = calloc(rows, sizeof(*gOrder));
    }
    gName.maxLength = gStore->nameLength;
    gName.capitals  = desc->capitals;
    gName.commit    = rename_sound;
    preset_banks_set_hooks(gBanks, start_folder, banks_changed);
}

void preset_panel_set_user(void * user) {
    gUser = user;
}

void * preset_panel_user(void) {
    return gUser;
}

// no reading here: it runs every frame, while the browser may be choosing from another file
void preset_panel_set_file(const char * path, int index) {
    snprintf(gFile, sizeof(gFile), "%s", (path != NULL) ? path : "");
    gFileIndex = index;
}

void preset_panel_set_preset(int number, bool edited) {
    gPreset = number;
    gEdited = edited;
}

int preset_panel_preset(void) {
    return gPreset;
}

bool preset_panel_edited(void) {
    return gEdited;
}

const char * preset_panel_name(void) {
    return (gUser != NULL) ? gHost->name(gUser) : "";
}

void preset_panel_label(char * out, size_t len) {
    if (gPreset > 0) {
        gStore->label(gPreset, out, len);
    } else if (len > 0) {
        out[0] = '\0';
    }
}

void preset_panel_rest(char * label, size_t labelLen, char * name, size_t nameLen) {
    if (label != NULL) {
        char at[32];

        preset_panel_label(at, sizeof(at));
        snprintf(label, labelLen, "%s%s", at, ((gPreset > 0) && gEdited) ? "*" : "");
    }
    snprintf(name, nameLen, "%s", preset_panel_name());
}

// ---- the sound's file - notes §2 --------------------------------------------------------------------------

static const uint8_t * file_sound(int index) {
    return gFileSounds + ((size_t)index * gStore->singleLength);
}

static void read_file(const char * path) {
    if (strcmp(path, gFileRead) == 0) {
        return;
    }

    if (gFileSounds == NULL) {
        gFileSounds = malloc((size_t)FILE_SOUNDS * gStore->singleLength);
    }
    snprintf(gFileRead, sizeof(gFileRead), "%s", path);
    gFileCount = ((path[0] != '\0') && (gFileSounds != NULL)) ? gStore->readFile(path, gFileSounds, FILE_SOUNDS) : 0;
}

static void load_from_file(int index) {
    if ((gUser != NULL) && (index >= 0) && (index < gFileCount)) {
        gHost->load(gUser, file_sound(index), gFileRead, index, 0);
        preset_panel_set_file(gFileRead, index);
        gPreset = 0;   // a file is not a preset until it is stored to one
    }
}

static char * item_name(int i) {
    return gItemNames + ((size_t)i * gItemNameSize);
}

static void on_file_sound_chosen(bool confirmed, uint32_t bank1Indexed, uint32_t location1Indexed) {
    if (confirmed) {
        load_from_file((int)(((bank1Indexed - 1) * FILE_BANK) + (location1Indexed - 1)));
    }
}

static void choose_file_sound(void) {
    char title[64], name[SYNTHLIB_NAME_FIELD_MAX + 1];

    for (int i = 0; i < gFileCount; i++) {
        gStore->name(file_sound(i), name);
        snprintf(item_name(i), gItemNameSize, gStore->numberedBanks ? "%d %s" : "%03d %s", (i % FILE_BANK) + 1, name);
        gItems[i] = (tBankBrowserItem){
            item_name(i), 0, (uint32_t)((i / FILE_BANK) + 1), (uint32_t)((i % FILE_BANK) + 1)
        };
    }

    snprintf(title, sizeof(title), "Load %s", gDesc->sound);
    open_bank_browser(title, strrchr(gFileRead, '/') + 1, "Load", gItems, (uint32_t)gFileCount, NULL, 0, on_file_sound_chosen);
}

static void on_file_chosen(const char * path) {
    static char message[1200];

    if ((path == NULL) || (path[0] == '\0') || (gUser == NULL)) {
        return;
    }

    if (gHost->loadFile != NULL) {
        gHost->loadFile(gUser, path);
        preset_panel_set_file(path, 0);
        return;
    }
    read_file(path);

    if (gFileCount == 0) {
        snprintf(message, sizeof(message), "No %ss found in %s", gDesc->sound, path);
        show_alert("Open Patch", message);
        gFileRead[0] = '\0';
    } else if (gFileCount == 1) {
        load_from_file(0);
    } else {
        choose_file_sound();
    }
}

static void open_patch(void) {
    set_file_browser_start_directory_provider(start_folder);
    open_file_browser_read(on_file_chosen);
}

// a file of one sound, which Save may overwrite
static bool has_own_file(void) {
    if (strchr(gFile, '/') == NULL) {
        return false;
    }

    if (gHost->loadFile != NULL) {
        return true;
    }
    read_file(gFile);
    return gFileCount == 1;
}

static void save_to(const char * path) {
    char failed[1400];

    if ((gUser != NULL) && gHost->save(gUser, path)) {
        gFileRead[0] = '\0';   // its bytes changed
        preset_panel_set_file(path, 0);
        gPreset      = 0;
        return;
    }
    snprintf(failed, sizeof(failed), "Could not write %s", path);
    show_alert("Save Patch", failed);
}

static void on_save_chosen(const char * path) {
    char   full[1100];
    size_t n;

    if ((path == NULL) || (path[0] == '\0')) {
        return;
    }
    n = strlen(path);
    snprintf(full, sizeof(full), "%s%s", path, ((n < 4) || (strcasecmp(path + n - 4, ".syx") != 0)) ? ".syx" : "");
    save_to(full);
}

static void on_overwrite_confirmed(bool confirmed) {
    if (confirmed) {
        save_to(gFile);
    }
}

static void save_patch(bool chooseFile) {
    static char  message[1200], suggested[128];
    const char * name   = (preset_panel_name()[0] != '\0') ? preset_panel_name() : "Untitled";
    int          number = (gStore->fileNumber != NULL) ? gStore->fileNumber(gFile) : 0;

    if (!chooseFile && has_own_file()) {
        snprintf(message, sizeof(message), "Overwrite \"%s\" with the sound as it is now?", strrchr(gFile, '/') + 1);
        show_confirm("Save Patch", message, "Save", on_overwrite_confirmed);
        return;
    }

    if (number > 0) {
        snprintf(suggested, sizeof(suggested), "%03d %s.syx", number, name);
    } else {
        snprintf(suggested, sizeof(suggested), "%s.syx", name);
    }
    set_file_browser_start_directory_provider(start_folder);
    open_file_browser_write(on_save_chosen, suggested);
}

static void on_init_confirmed(bool confirmed) {
    if (confirmed && (gUser != NULL)) {
        gHost->init(gUser);
        preset_panel_set_file("", 0);
    }
}

void preset_panel_init_sound(void) {
    show_confirm("Init Patch", "Set every sound parameter to its default? No file is changed.", "Init", on_init_confirmed);
}

void preset_panel_rename(void) {
    synthlib_name_field_begin(&gName, preset_panel_name());
}

// ---- the presets - notes §3 -------------------------------------------------------------------------------

void preset_panel_load(int number) {
    if ((gUser == NULL) || (number < 1) || (number > preset_count())) {
        return;
    }
    (void)preset_banks_refresh(gBanks);

    if (gHost->loadPreset != NULL) {
        gHost->loadPreset(gUser, number);
    } else {
        gHost->load(gUser, preset_banks_single(gBanks, number), "", 0, number);
    }
    gPreset = number;
    gEdited = false;
    preset_panel_set_file("", 0);
}

uint8_t preset_panel_device(void) {
    return ((gDesc != NULL) && (gDesc->reader != NULL)) ? gDesc->reader->device() : 0;
}

// notes §7
void preset_panel_play(const uint8_t * single) {
    char         path[1024], name[128];
    const char * folder = getenv("TMPDIR");

    if (gUser == NULL) {
        return;
    }

    if (gHost->load != NULL) {
        gHost->load(gUser, single, "", 0, 0);
    } else {
        gStore->name(single, name);

        for (char * c = name; *c != '\0'; c++) {
            *c = (*c == '/') ? '-' : *c;
        }

        snprintf(path, sizeof(path), "%s/%s.syx", (folder != NULL) ? folder : "/tmp", name);

        if (!sound_file_write(path, single, gStore->singleLength)) {
            return;
        }
        gHost->loadFile(gUser, path);
        (void)remove(path);
    }
    gPreset = 0;
    gEdited = false;
    preset_panel_set_file("", 0);
}

static void list_presets(void) {
    int size = (int)gStore->bankSize;

    (void)preset_banks_refresh(gBanks);

    for (int n = 1; n <= preset_count(); n++) {
        char label[32] = "";

        if (gDesc->labelInName) {
            gStore->label(n, label, sizeof(label));
            strncat(label, " ", sizeof(label) - strlen(label) - 1);
        }
        snprintf(item_name(n - 1), gItemNameSize, "%s%s", label, stored_name(n));
        gItems[n - 1] = (tBankBrowserItem){
            item_name(n - 1), (gDesc->category != NULL) ? gDesc->category(n) : 0,
            gDesc->flat ? 0 : (uint32_t)(((n - 1) / size) + 1), gDesc->flat ? (uint32_t)n : (uint32_t)(((n - 1) % size) + 1)
        };
    }
}

// Prev and Next step in the order the browser lists the presets, and wrap; from no preset or numbered file, Next is
// the first and Prev the last
void preset_panel_step(int direction) {
    int count = preset_count();
    int from  = (gPreset != 0) ? gPreset : ((gStore->fileNumber != NULL) ? gStore->fileNumber(gFile) : 0);
    int at    = -1;

    if (count < 1) {
        return;
    }
    list_presets();
    bank_browser_sorted_order(gItems, (uint32_t)count, gDesc->categories, gDesc->categoryCount, bank_browser_sort_mode(), gOrder);

    for (int i = 0; (i < count) && (from != 0) && (at < 0); i++) {
        at = ((int)gOrder[i] == (from - 1)) ? i : -1;
    }

    at = (at < 0) ? ((direction > 0) ? 0 : (count - 1)) : ((((at + direction) % count) + count) % count);
    preset_panel_load((int)gOrder[at] + 1);
}

void preset_panel_step_bank(int direction) {
    int count = preset_count();
    int from  = (gPreset > 0) ? (gPreset - 1) : 0;

    if (count > 0) {
        preset_panel_load(((((from + (direction * (int)gStore->bankSize)) % count) + count) % count) + 1);
    }
}

static void write_failed(const char * title) {
    char message[1200];

    snprintf(message, sizeof(message), "Could not write %s", gStore->path());
    show_alert(title, message);
}

static int gStoreTo;

static void on_store_confirmed(bool confirmed) {
    if (!confirmed || (gUser == NULL)) {
        return;
    }

    if (!gHost->storePreset(gUser, gStoreTo)) {
        write_failed("Store Preset");
        return;
    }
    gPreset = gStoreTo;
    gEdited = false;
    preset_panel_set_file("", 0);
}

// always confirmed, naming what the slot holds now
void preset_panel_store(int number) {
    static char message[200];
    char        label[32];

    gStoreTo = (number > 0) ? number : gPreset;

    if ((gStoreTo < 1) || (gStoreTo > preset_banks_count(gBanks))) {
        return;
    }
    (void)preset_banks_refresh(gBanks);
    gStore->label(gStoreTo, label, sizeof(label));
    snprintf(message, sizeof(message), "Store \"%s\" to %s, replacing \"%s\"?", preset_panel_name(), label, stored_name(gStoreTo));
    show_confirm("Store Preset", message, "Store", on_store_confirmed);
}

static void open_browser(const char * title, const char * message, const char * button, int count, bool categories, tBankBrowserCallback callback) {
    const char *const * names = categories ? gDesc->categories : NULL;
    uint32_t            n     = categories ? gDesc->categoryCount : 0;

    list_presets();

    if (gStore->numberedBanks || gDesc->flat) {
        open_bank_browser(title, message, button, gItems, (uint32_t)count, names, n, callback);
    } else {
        open_bank_browser_lettered(title, message, button, gItems, (uint32_t)count, names, n, gDesc->firstLocation, callback);
    }
}

static int chosen_number(uint32_t bank1Indexed, uint32_t location1Indexed) {
    return (bank1Indexed == 0) ? (int)location1Indexed : (int)(((bank1Indexed - 1) * gStore->bankSize) + location1Indexed);
}

static void on_load_chosen(bool confirmed, uint32_t bank1Indexed, uint32_t location1Indexed) {
    if (confirmed) {
        preset_panel_load(chosen_number(bank1Indexed, location1Indexed));
    }
}

static void on_store_chosen(bool confirmed, uint32_t bank1Indexed, uint32_t location1Indexed) {
    if (confirmed) {
        preset_panel_store(chosen_number(bank1Indexed, location1Indexed));
    }
}

// "A001-W128, as banks A-W of 128."
static const char * browser_message(void) {
    static char message[120];
    char        first[32], last[32], firstBank[8], lastBank[8];

    if (gDesc->loadMessage != NULL) {
        return gDesc->loadMessage;
    }
    (void)preset_banks_refresh(gBanks);
    gStore->label(1, first, sizeof(first));
    gStore->label(preset_banks_count(gBanks), last, sizeof(last));

    if (gDesc->flat) {
        snprintf(message, sizeof(message), "%s-%s.", first, last);
        return message;
    }
    preset_banks_bank_label(gBanks, 1, firstBank, sizeof(firstBank));
    preset_banks_bank_label(gBanks, preset_banks_banks(gBanks), lastBank, sizeof(lastBank));
    snprintf(message, sizeof(message), "%s-%s, as banks %s-%s of %u.", first, last, firstBank, lastBank, gStore->bankSize);
    return message;
}

void preset_panel_load_browser(void) {
    const char * message = browser_message();

    open_browser("Load Preset", message, "Load", preset_count(), true, on_load_chosen);
}

void preset_panel_store_browser(void) {
    (void)preset_banks_refresh(gBanks);
    open_browser("Store Preset", "The slot to store the sound as it is now into.", "Store...", preset_banks_count(gBanks), true, on_store_chosen);
}

static void (*gChosen)(int number);

static void on_choose(bool confirmed, uint32_t bank1Indexed, uint32_t location1Indexed) {
    if (confirmed) {
        gChosen(chosen_number(bank1Indexed, location1Indexed));
    }
}

void preset_panel_choose(const char * title, const char * message, const char * button, int count, void (*chosen)(int number)) {
    gChosen = chosen;
    open_browser(title, message, button, count, false, on_choose);
}

static void on_revert_confirmed(bool confirmed) {
    if (confirmed) {
        preset_panel_load(gPreset);
    }
}

void preset_panel_revert(void) {
    static char message[200];
    char        label[32];

    if (gPreset == 0) {
        return;
    }
    (void)preset_banks_refresh(gBanks);
    preset_panel_label(label, sizeof(label));
    snprintf(message, sizeof(message), "Discard the edits and go back to %s \"%s\"?", label, stored_name(gPreset));
    show_confirm("Revert to Stored Preset", message, "Revert", on_revert_confirmed);
}

void preset_panel_compare(void) {
    static char name[SYNTHLIB_NAME_FIELD_MAX + 1];

    if (gUser == NULL) {
        return;
    }

    if (synthlib_panel_ui_compare_back(gUser)) {
        gHost->rename(gUser, name);
    } else if (gPreset != 0) {
        snprintf(name, sizeof(name), "%s", preset_panel_name());
        synthlib_panel_ui_compare_keep(gUser);
        preset_panel_load(gPreset);
    }
}

// ---- import and export - notes §4 -------------------------------------------------------------------------

static uint8_t * gImport;
static int       gImportCount;   // how many of gImport a confirm stores

static bool import_room(void) {
    if (gImport == NULL) {
        gImport = malloc((size_t)preset_banks_capacity(gBanks) * gStore->singleLength);
    }
    return gImport != NULL;
}

static int own_count(void) {
    return (int)(gStore->minBanks * gStore->bankSize);
}

static void on_import_confirmed(bool confirmed) {
    if (confirmed && !preset_banks_store_all(gBanks, gImport, gImportCount)) {
        write_failed("Import Presets");
    }
}

static void confirm_import(int count, const char * from) {
    static char message[1400];

    if (count == 0) {
        snprintf(message, sizeof(message), "No %ss found in %s", gDesc->sound, from);
        show_alert("Import Presets", message);
        return;
    }
    snprintf(message, sizeof(message), "Replace all %d presets with the %d %s%s in %s%s? Slots it has no %s for become Init.",
             own_count(), count, gDesc->sound, (count == 1) ? "" : "s", from, gDesc->place, gDesc->sound);
    show_confirm("Import Presets", message, "Replace", on_import_confirmed);
}

static void import_from(const char * path, bool folder) {
    if ((path != NULL) && (path[0] != '\0') && import_room()) {
        gImportCount = own_count();
        confirm_import(preset_banks_import(gBanks, path, folder, gImport), path);
    }
}

static void on_import_file_chosen(const char * path) {
    import_from(path, false);
}

static void on_import_folder_chosen(const char * path) {
    import_from(path, true);
}

static void on_export_chosen(const char * path) {
    char message[1200];

    if ((path != NULL) && (path[0] != '\0') && !preset_banks_write_file(gBanks, path)) {
        snprintf(message, sizeof(message), "Could not write %s", path);
        show_alert("Export Presets", message);
    }
}

static void import_presets(bool folder) {
    set_file_browser_start_directory_provider(start_folder);

    if (folder) {
        open_file_browser_folder(on_import_folder_chosen, "Import Presets from Folder");
    } else {
        open_file_browser_read(on_import_file_chosen);
    }
}

static void export_presets(bool folder) {
    static char suggested[96];

    if (folder) {
        preset_banks_export_folder(gBanks);
        return;
    }
    snprintf(suggested, sizeof(suggested), "%s Presets.syx", gStore->title);
    set_file_browser_start_directory_provider(start_folder);
    open_file_browser_write(on_export_chosen, suggested);
}

// ---- reading the instrument - notes §5 --------------------------------------------------------------------

static bool gReading;
static int  gReadCount;

static void read_problem(const char * message) {
    show_alert("Read from Hardware", message);
}

static void read_hardware(void) {
    if (gReading) {
        return;
    }

    if (hardware_link_port()[0] == '\0') {
        read_problem("Choose the instrument's output in the MIDI menu first.");
        return;
    }

    if (hardware_link_read_start(gDesc->reader->device()) != eHardwareSent) {
        hardware_link_read_stop();
        read_problem("Could not reach the instrument on that MIDI port.");
        return;
    }
    gReading   = true;
    gReadCount = 0;
}

// the instrument's own banks, with any added after them kept
static void import_read(const char * path) {
    int found;

    if (!import_room()) {
        return;
    }
    found        = preset_banks_import(gBanks, path, false, gImport);
    (void)preset_banks_refresh(gBanks);
    gImportCount = preset_banks_count(gBanks);

    for (int n = own_count() + 1; n <= gImportCount; n++) {
        memcpy(gImport + ((size_t)(n - 1) * gStore->singleLength), preset_banks_single(gBanks, n), gStore->singleLength);
    }

    confirm_import(found, "the instrument");
}

void preset_panel_read_tick(void) {
    tHardwareReadState state;
    char               path[1100];
    char *             slash;
    bool               saved;

    if (!gReading) {
        return;
    }
    state      = hardware_link_read_state();
    gReadCount = hardware_link_read_count();

    if ((state == eHardwareReadWaiting) || (state == eHardwareReadReceiving)) {
        return;
    }
    gReading   = false;

    if (state == eHardwareReadTimedOut) {
        hardware_link_read_stop();
        read_problem(gDesc->reader->silent);
        return;
    }
    snprintf(path, sizeof(path) - 32, "%s", gStore->path());
    slash      = strrchr(path, '/');
    snprintf((slash != NULL) ? (slash + 1) : path, 32, "From Hardware.syx");
    saved      = hardware_link_read_save(path);
    hardware_link_read_stop();

    if (saved) {
        import_read(path);
    } else {
        read_problem("Could not write what came back.");
    }
}

void preset_panel_draw_progress(void) {
    tRectangle box  = {{(gDesc->canvasWidth - 360.0) / 2.0, (gDesc->canvasHeight - 90.0) / 2.0}, {360.0, 90.0}};
    double     barY = box.coord.y + box.size.h - 18.0;
    double     barW = box.size.w - 20.0;
    char       status[64];

    if (!gReading) {
        return;
    }

    if (gReadCount > 0) {
        snprintf(status, sizeof(status), "%d of %d programs", gReadCount, gDesc->reader->expected);
    } else {
        snprintf(status, sizeof(status), "Asking the instrument...");
    }
    draw_dialog_background_overlay();
    draw_panel_chrome(mainArea, box, 24.0, "Reading from Hardware");
    set_rgb_colour((tRgb)RGB_WHITE);
    render_text(mainArea, (tRectangle){{box.coord.x + 10.0, box.coord.y + 34.0}, {0.0, 14.0}}, status);
    set_rgb_colour((tRgb){0.25, 0.25, 0.25});
    render_rectangle(mainArea, (tRectangle){{box.coord.x + 10.0, barY}, {barW, 8.0}});
    set_rgb_colour((tRgb)RGB_GREEN_ON);
    render_rectangle(mainArea, (tRectangle){{box.coord.x + 10.0, barY}, {barW * fmin(1.0, (double)gReadCount / gDesc->reader->expected), 8.0}});
}

// ---- the bar - notes §1 -----------------------------------------------------------------------------------

// lit while held, acts on the release
static void draw_held_button(const tRectangle * rect, const char * text) {
    tRgb colour = (tRgb)RGB_GREY_7;

    (void)draw_button(mainArea, *rect, text, synthlib_button_held(rect) ? synthlib_button_held_colour(colour) : colour);
}

static const char * name_sizing(void) {
    static char widest[SYNTHLIB_NAME_FIELD_MAX + 1];
    uint32_t    n = gDesc->capitals ? 14u : 10u;   // lower case names are narrower than capitals; a longer one scrolls

    n         = (n > gStore->nameLength) ? gStore->nameLength : n;
    memset(widest, 'W', n);
    widest[n] = '\0';
    return widest;
}

// the file's name without its extension, cut to fit before the margin, keeping the sound's place in it
static void draw_file(double x) {
    const char * base = strrchr(gFile, '/');
    char         label[160], place[24] = "";
    size_t       n;

    if (base == NULL) {
        return;
    }
    snprintf(label, sizeof(label) - sizeof(place), "%s", base + 1);
    n = strlen(label);

    if ((n > 4) && (label[n - 4] == '.')) {
        n       -= 4;
        label[n] = '\0';
    }

    if ((gFileCount > 1) && (strcmp(gFileRead, gFile) == 0)) {
        snprintf(place, sizeof(place), " %d/%d", gFileIndex + 1, gFileCount);
    }

    while ((n > 0) && (x + get_text_width(label, TEXT_H, eNoCache) + get_text_width(place, TEXT_H, eNoCache) > gDesc->canvasWidth - MARGIN_X)) {
        label[--n] = '\0';
    }
    strcat(label, place);
    set_rgb_colour((tRgb)RGB_GREY_5);
    render_text(mainArea, (tRectangle){{x, gDesc->top + 4.0}, {0.0, TEXT_H}}, label);
}

void preset_panel_draw(double x) {
    double y = gDesc->top + 2.0;
    char   label[32], name[8];

    gPrevRect = (tRectangle){{
                                 x, y
                             }, {
                                 52.0, BUTTON_H
                             }
    };
    gNextRect = (tRectangle){{
                                 x + 58.0, y
                             }, {
                                 52.0, BUTTON_H
                             }
    };
    gLoadRect = (tRectangle){{
                                 x + 116.0, y
                             }, {
                                 56.0, BUTTON_H
                             }
    };
    draw_held_button(&gPrevRect, "< Prev");
    draw_held_button(&gNextRect, "Next >");
    draw_held_button(&gLoadRect, "Load...");
    synthlib_name_field_draw(&gName, mainArea, gLoadRect.coord.x + draw_button_bounds(gLoadRect).size.w + (2.0 * BUTTON_GAP), y, BUTTON_H, name_sizing(),
                             preset_panel_name());
    x         = gName.rect.coord.x + gName.rect.size.w + 8.0;

    if (gPreset <= 0) {
        draw_file(x);
        return;
    }
    preset_panel_rest(label, sizeof(label), name, sizeof(name));
    set_rgb_colour(gEdited ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_5);
    render_text(mainArea, (tRectangle){{x, gDesc->top + 4.0}, {0.0, TEXT_H}}, label);
}

// a press on the name edits it; anywhere else while editing keeps the edit, then acts as usual
bool preset_panel_press(tCoord at) {
    if (synthlib_name_field_press(&gName, at, preset_panel_name())) {
        return true;
    }

    if (within_rectangle(at, draw_button_bounds(gPrevRect))) {
        synthlib_button_press_repeating(&gPrevRect);   // buttonPress.h notes §4
    } else if (within_rectangle(at, draw_button_bounds(gNextRect))) {
        synthlib_button_press_repeating(&gNextRect);
    } else if (within_rectangle(at, draw_button_bounds(gLoadRect))) {
        synthlib_button_press(&gLoadRect);
    } else {
        return false;
    }
    return true;
}

bool preset_panel_release(const void * held, tCoord at) {
    if (synthlib_button_clicked(held, &gPrevRect, draw_button_bounds(gPrevRect), at)) {
        preset_panel_step(-1);
    } else if (synthlib_button_clicked(held, &gNextRect, draw_button_bounds(gNextRect), at)) {
        preset_panel_step(1);
    } else if (synthlib_button_clicked(held, &gLoadRect, draw_button_bounds(gLoadRect), at)) {
        preset_panel_load_browser();
    }
    return (held == &gPrevRect) || (held == &gNextRect) || (held == &gLoadRect);
}

bool preset_panel_key(int glfwKey, unsigned int codepoint) {
    return synthlib_name_field_key(&gName, glfwKey, codepoint);
}

// ---- the menus - notes §6 ---------------------------------------------------------------------------------

#define MENU_ITEMS    (16)

typedef enum {
    eDoOpen,
    eDoSave,
    eDoSaveAs,
    eDoRename,
    eDoInit,
    eDoLoad,
    eDoStore,
    eDoStoreTo,
    eDoRevert,
    eDoImportFile,
    eDoImportFolder,
    eDoExportFile,
    eDoExportFolder,
    eDoAddFile,
    eDoAddFolder,
    eDoReadHardware
} tDeed;

static void action(int index) {
    switch ((tDeed)gContextMenu.items[index].param) {
        case eDoOpen:         open_patch();
            break;
        case eDoSave:         save_patch(false);
            break;
        case eDoSaveAs:       save_patch(true);
            break;
        case eDoRename:       preset_panel_rename();
            break;
        case eDoInit:         preset_panel_init_sound();
            break;
        case eDoLoad:         preset_panel_load_browser();
            break;
        case eDoStore:        preset_panel_store(0);
            break;
        case eDoStoreTo:      preset_panel_store_browser();
            break;
        case eDoRevert:       preset_panel_revert();
            break;
        case eDoImportFile:   import_presets(false);
            break;
        case eDoImportFolder: import_presets(true);
            break;
        case eDoExportFile:   export_presets(false);
            break;
        case eDoExportFolder: export_presets(true);
            break;
        case eDoAddFile:      preset_banks_add(gBanks, false);
            break;
        case eDoAddFolder:    preset_banks_add(gBanks, true);
            break;
        case eDoReadHardware: read_hardware();
            break;
    }
}

static tMenuItem item(const char * text, tDeed deed, bool usable) {
    return (tMenuItem){
        (char *)text, usable ? ITEM : ITEM_DISABLED, usable ? action : NULL, (uint32_t)deed, NULL, 0, 0.0, NULL
    };
}

static void open_menu(tCoord anchor, tMenuItem * items, int count) {
    items[count] = (tMenuItem){
        NULL, ITEM, NULL, 0, NULL, 0, 0.0, NULL
    };
    open_context_menu(anchor, items, 0, 0.0);
}

void preset_panel_file_menu(tCoord anchor) {
    static tMenuItem items[MENU_ITEMS];
    int              n = 0;

    items[n++] = item("Open Patch...", eDoOpen, true);
    items[n++] = item("Save Patch", eDoSave, has_own_file());
    items[n++] = item("Save Patch As...", eDoSaveAs, true);
    items[n++] = item("Rename Patch...", eDoRename, true);
    items[n++] = item("Init Patch...", eDoInit, true);
    open_menu(anchor, items, n);
}

void preset_panel_presets_menu(tCoord anchor) {
    static tMenuItem items[MENU_ITEMS];
    static char      storeLabel[64], revertLabel[64];
    char             label[32];
    bool             storable = (gPreset > 0) && (gPreset <= preset_banks_count(gBanks));
    int              n        = 0;

    preset_panel_label(label, sizeof(label));
    snprintf(storeLabel, sizeof(storeLabel), "Store Preset%s%s", (gPreset > 0) ? " to " : "", label);
    snprintf(revertLabel, sizeof(revertLabel), "Revert to Stored %s", (gPreset > 0) ? label : "Preset");
    items[n++] = item("Load Preset...", eDoLoad, true);
    items[n++] = item(storeLabel, eDoStore, storable);
    items[n++] = item("Store Preset to...", eDoStoreTo, true);
    items[n++] = item(revertLabel, eDoRevert, gPreset > 0);
    items[n++] = item("Import Presets from File...", eDoImportFile, true);
    items[n++] = item("Import Presets from Folder...", eDoImportFolder, true);
    items[n++] = item("Export Presets to File...", eDoExportFile, true);
    items[n++] = item("Export Presets to Folder...", eDoExportFolder, true);

    if (gStore->maxBanks > gStore->minBanks) {
        uint32_t    columns;
        tMenuItem * banks = preset_banks_menu(gBanks, ITEM, ITEM_DISABLED, &columns);

        items[n++] = item("Add Banks from File...", eDoAddFile, true);
        items[n++] = item("Add Banks from Folder...", eDoAddFolder, true);
        items[n++] = (tMenuItem){
            "Banks", ITEM, NULL, 0, banks, columns, 0.0, NULL
        };
    }

    if (gDesc->reader != NULL) {
        items[n++] = item("Read from Hardware...", eDoReadHardware, true);
    }
    open_menu(anchor, items, n);
}

static void action_sort(int index) {
    bank_browser_set_sort_mode((int32_t)gContextMenu.items[index].param);
}

// the order the browser lists in and Prev and Next step through
void preset_panel_sort_menu(tCoord anchor) {
    static tMenuItem         items[4];
    static const char *const kLabels[3][2] = {{"Bank / Location", "* Bank / Location"}, {"Category", "* Category"}, {"A-Z", "* A-Z"}};
    int32_t                  mode          = bank_browser_sort_mode();
    int                      n             = 0;

    mode = ((mode == 1) && (gDesc->categories == NULL)) ? 0 : mode;

    for (int i = 0; i < 3; i++) {
        if ((i != 1) || (gDesc->categories != NULL)) {
            items[n++] = (tMenuItem){
                (char *)kLabels[i][mode == i], ITEM, action_sort, (uint32_t)i, NULL, 0, 0.0, NULL
            };
        }
    }

    open_menu(anchor, items, n);
}
