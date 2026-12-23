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
// Notes: Docs/code-notes/menuBar.h.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_MENU_BAR_H__
#define __SYNTHLIB_MENU_BAR_H__

#include "synthlibTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

// notes §1
typedef struct {
    const char * label;
    void (*open)(tCoord anchor);
} tMenuBarItem;

// menuBar.c notes §2: Undo and Redo buttons at the bar's right end, the same place in every application and plug-in
typedef struct {
    bool (*can)(bool redo);    // false greys the button
    void (*step)(bool redo);
} tMenuBarUndo;

void menu_bar_set_colours(tRgb bar, tRgb lit, tRgb ink); // for an application with colour themes
void menu_bar_set_undo(const tMenuBarUndo * undo);       // NULL: no buttons
tRectangle menu_bar_undo_rect(tRectangle bar, bool redo);

void render_menu_bar(const tMenuBarItem * items, tRectangle bar);
bool handle_menu_bar_click(const tMenuBarItem * items, tRectangle bar, tCoord coord);
bool handle_menu_bar_release(tRectangle bar, tCoord coord);                 // menuBar.c notes §2: true when it ends a press on Undo or Redo
void update_menu_bar_hover(const tMenuBarItem * items, tRectangle bar);
bool menu_bar_step(const tMenuBarItem * items, tRectangle bar, int32_t by); // the next open, from the keys; false when none is open

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_MENU_BAR_H__
