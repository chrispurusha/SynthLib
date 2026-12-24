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

#ifndef __SYNTHLIB_PRESET_PANEL_H__
#define __SYNTHLIB_PRESET_PANEL_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hardwareLink.h"
#include "presetBanks.h"
#include "synthlibTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

// notes §1: what the panel asks of the plug-in; user is the instance the editor shows
typedef struct {
    // a sound chosen: from a file (path, its index there) or a preset (path "", its number)
    void (*load)(void * user, const uint8_t * single, const char * path, int index, int preset);
    void (*loadFile)(void * user, const char * path);     // notes §2: optional, in place of load: the plug-in reads the file
    void (*loadPreset)(void * user, int number);          // and the preset
    bool (*save)(void * user, const char * path);         // the sound as it is now; false if not written
    bool (*storePreset)(void * user, int number);         // the same, into a preset
    void (*init)(void * user);                            // every sound parameter to its default
    const char * (*name)(void * user);
    void (*rename)(void * user, const char * name);       // an edited name, on commit
} tPresetPanelHost;

// notes §5: Read from Hardware - every sound the instrument holds (hardwareLink notes §4), through the same confirm as a file
typedef struct {
    uint8_t (*device)(void);                              // the instrument's id or channel, as its messages carry it
    int          expected;                                // sounds the instrument holds
    const char * silent;                                  // the advice when nothing came back
} tPresetPanelReader;

typedef struct {
    tPresetBanks * (*banks)(void);
    const char *               sound;                     // what the instrument calls one: "Single", "Pulse 2 sound"
    const char *const *        categories;                // notes §3: NULL for none
    uint32_t                   categoryCount;
    uint8_t (*category)(int number);
    bool                       labelInName;               // the browser's names start with the preset's own label
    bool                       flat;                      // the browser shows one numbered list, no banks
    uint32_t                   firstLocation;             // the instrument counts a bank's sounds from
    const char *               place;                     // where an import goes: ", from A001"
    const char * (*soundsFolder)(void);                   // where a file browser opens with no file loaded
    bool                       capitals;                  // the instrument's names are in capitals
    double                     canvasWidth, canvasHeight;
    double                     top;                       // of the title line the bar is on
    const tPresetPanelReader * reader;                    // NULL: no Read from Hardware
    // notes §4: optional, for a plug-in that shows sounds of its own beside the store's
    int (*count)(void);
    const char * (*name)(int number);
    const char * loadMessage;                             // in place of the browser's own line
} tPresetPanelDesc;

void preset_panel_init(const tPresetPanelDesc * desc, const tPresetPanelHost * host);   // both static storage

// This instance's, every sync
void preset_panel_set_user(void * user);
void preset_panel_set_file(const char * path, int index);                               // "" none
void preset_panel_set_preset(int number, bool edited);                                  // 0 none
void preset_panel_read_tick(void);

// The bar: Prev, Next, Load, the name and where the sound came from
void preset_panel_draw(double x);
void preset_panel_draw_progress(void);                                                  // over everything, while reading
bool preset_panel_press(tCoord at);                                                     // true: the press was the bar's
bool preset_panel_release(const void * held, tCoord at);
bool preset_panel_key(int glfwKey, unsigned int codepoint);

// What the menus and a front panel do
int preset_panel_preset(void);
uint8_t preset_panel_device(void);                                                      // the reader's: the instrument's id as set here, 0 without one
bool preset_panel_edited(void);
void * preset_panel_user(void);
const char * preset_panel_name(void);                                                   // the sound's, as it is now
void preset_panel_label(char * out, size_t len);                                        // "A012", "" with no preset
void preset_panel_rest(char * label, size_t labelLen, char * name, size_t nameLen);     // "A012*" and the name; label may be NULL
void preset_panel_load(int number);
void preset_panel_play(const uint8_t * single);                                         // a sound from elsewhere, in the presets' form
void preset_panel_step(int direction);                                                  // in the order the browser lists
void preset_panel_step_bank(int direction);
void preset_panel_load_browser(void);
void preset_panel_store_browser(void);
void preset_panel_store(int number);                                                    // confirmed; 0: back to the one it came from
void preset_panel_revert(void);                                                         // to the preset it came from, confirmed
void preset_panel_compare(void);                                                        // the stored preset, then the edits back
void preset_panel_init_sound(void);
void preset_panel_rename(void);
// Opens the browser on every preset for another purpose (a slot in the instrument, say)
void preset_panel_choose(const char * title, const char * message, const char * button, int count, void (*chosen)(int number));

// The menus, for a tMenuBarItem table
void preset_panel_file_menu(tCoord anchor);
void preset_panel_presets_menu(tCoord anchor);
void preset_panel_sort_menu(tCoord anchor);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_PRESET_PANEL_H__
