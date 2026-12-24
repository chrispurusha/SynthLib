/*
 * SynthLib - shared code for Chris Purusha's applications and plug-ins.
 *
 * Copyright (C) 2026 Chris Turner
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
// Notes: Docs/code-notes/synthlibSimpleWindow.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_SIMPLE_WINDOW_H__
#define __SYNTHLIB_SIMPLE_WINDOW_H__

#include <stdbool.h>

#include "synthlibTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

// What a plain window of lists and buttons is drawn with: text cut to its room, buttons that remember where they are, and
// a scrolling list. The state is one window's; a second window has its own tSimpleWindow. notes §1

#define SIMPLE_BUTTON_H    (16.0)

typedef struct {
    tRectangle where;
    int        kind, row;
    int        list;                // the list it scrolls with, -1 none
} tSimpleHit;

typedef struct {
    double x, w, top, bottom;       // the rows; the scroll bar is at their right
    double contentHeight;
    double scroll;
} tSimpleList;

#define SIMPLE_HITS_MAX     (512)
#define SIMPLE_LISTS_MAX    (2)

typedef struct {
    tSimpleHit  hits[SIMPLE_HITS_MAX];
    int         hitCount;
    tSimpleList lists[SIMPLE_LISTS_MAX];
    int         listCount;
    int         drawing;            // the list being drawn, -1 none
    int         dragging;           // the list whose scroll bar is held, -1 none
    double      grab;
} tSimpleWindow;

extern const tRgb gSimpleWhite, gSimpleSoft, gSimpleRow, gSimpleAmber, gSimpleGreen;
extern const tRgb gSimpleButtonGreen, gSimpleButtonAmber, gSimpleButtonGrey, gSimpleButtonRed;

void simple_window_init(tSimpleWindow * w, const tSimpleList * lists, int count);
// notes §2: for a program that has set nothing of SynthLib's drawing up; true once there is a font
bool simple_window_set_up(void ( *mouseCoord )(tCoord * coord));

bool simple_window_begin(tSimpleWindow * w, int pixelWidth, int pixelHeight, double canvasWidth);    // false: nothing to draw on
void simple_window_end(void);

void simple_text(double x, double y, double height, double room, tRgb colour, const char * s);
void simple_button(tSimpleWindow * w, int kind, int row, double x, double y, double width, tRgb colour, const char * label);

double simple_list_begin(tSimpleWindow * w, int list);                                               // where its first row goes
bool simple_list_shows(const tSimpleWindow * w, double y, double height);                            // some of a row is within it
void simple_list_end(tSimpleWindow * w, double contentHeight);
void simple_list_reveal(tSimpleWindow * w, int list, double from, double height, bool atTop);        // a stretch of the content

const tSimpleHit * simple_window_hit(const tSimpleWindow * w, double x, double y);                   // a button, or NULL
int simple_window_list_at(const tSimpleWindow * w, double x, double y);                              // -1 none
bool simple_window_press_bar(tSimpleWindow * w, double x, double y);                                 // true: a scroll bar is held
void simple_window_drag_bar(tSimpleWindow * w, double y);
void simple_window_scroll(tSimpleWindow * w, double x, double y, double dy);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_SIMPLE_WINDOW_H__
