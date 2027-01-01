/*
 * SynthLib - an instrument's own front panel as a page of the drawn plug-in panel.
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
// Notes: Docs/code-notes/synthlibFrontPanel.md - "// notes §k" refers there.
#ifndef SYNTHLIB_FRONT_PANEL_H
#define SYNTHLIB_FRONT_PANEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "synthlibTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_FRONT_NONE       (0xFFFFFFFFu)  // a knob that turns nothing as the panel stands
#define SYNTHLIB_FRONT_OWN        (0xFFFFFFFEu)  // notes §8: a knob the product keeps itself, through its own and turn hooks
#define SYNTHLIB_FRONT_OWN_ITEM(n)    (0xFFFF0000u + (n))  // notes §20: on the display, one the product keeps itself: this, as its id, to own and turn
#define SYNTHLIB_FRONT_REPEATS    (0x7FFF)       // b of a Product button that steps on while it is held
#define SYNTHLIB_FRONT_GROUPS     (12)

typedef enum {
    eSynthLibFrontKnobsDial = 0,   // SynthLib's own, in knobColour
    eSynthLibFrontKnobsPointer,    // drawn as a selector is: a bright cap and a pointer
    eSynthLibFrontKnobsDome,       // plain and domed, three dots for its mark and no ring round it
    eSynthLibFrontKnobsLeds,       // notes §11: endless in a ring of LEDs; a: one of tSynthLibFrontLedKnob
    eSynthLibFrontKnobsCap,        // notes §12: a narrow cap on a skirt, a line down it; fill: its own colour
    eSynthLibFrontKnobsSteel,      // notes §14: turned steel, endless; a: 1 for one with a mark
    eSynthLibFrontKnobsChrome,     // notes §15: a bright fluted knob in a dark well, a scale of ticks round it; its selectors a bar
    eSynthLibFrontKnobsLine,       // notes §15: a black one, a line in its fill, the ticks round it unless a is 1; b: 2 for a cap in its fill too
    eSynthLibFrontKnobsSpun        // notes §21: spun metal with a dark line; an encoder has none, and a ring of lamps lit up to its value
} tSynthLibFrontKnobs;

typedef enum {
    eSynthLibFrontLedRing = 0,
    eSynthLibFrontLedPot,          // no ring: a line for its mark
    eSynthLibFrontLedPlain         // endless, with neither
} tSynthLibFrontLedKnob;

typedef enum {
    eSynthLibFrontPlate = 0, // a filled area, from its top left
    eSynthLibFrontLine,      // from x, y to w, h
    eSynthLibFrontText,      // centred on x, its top at y
    eSynthLibFrontTextLeft,  // from x
    eSynthLibFrontKnob,      // these from their middles; b: 1 for one whose turning the display shows anyway
    eSynthLibFrontEncoder,   // turns the display's parameter; a is which
    eSynthLibFrontButton,
    eSynthLibFrontLed,
    eSynthLibFrontDisplay,   // notes §21, where there are two: b: 1 the sound and what was turned, 2 the page
    eSynthLibFrontSelector,  // notes §8: a knob with a pointer; second: its places round it (or an LED ring's scale), a line each, '|' within one; b: its sweep in degrees, a: 180 more than its first place's angle
    eSynthLibFrontSwitch,    // notes §8: a rocker, w by h canvas units; b: 1 with its lit end at the left or top
    eSynthLibFrontWheel,     // notes §9: from its middle, w by h canvas units, turned up and down; b: 1 for a smooth one, 2 for a stick moved sideways, 3 for a slider
    eSynthLibFrontPad,       // notes §9: a surface touched, from its top left; fill, and ink for the spot
    eSynthLibFrontKeys,      // notes §9: a keyboard, from its top left; a: its lowest note, a C or an F; b: its white keys
    eSynthLibFrontRound,     // notes §11: a plate with round corners, b table units; a: the top left one's own, 0 for the same
    eSynthLibFrontArrow,     // notes §11: an LED shaped as an arrowhead, b: -1 to the left, 1 to the right, -2 up, 2 down
    eSynthLibFrontDigits,    // notes §11: LED figures from the top left, a of them; ink lit, fill behind
    eSynthLibFrontTextRight, // up to x
    eSynthLibFrontStroke,    // notes §11: a drawn line from its middle, w by h canvas units; text: its points, two figures 0-9 each, a blank lifts it
    eSynthLibFrontSlider,    // notes §15: a parameter's, as a knob; from its middle, w by h canvas units, along the longer; fill: its line; b: 2 with its first place at the top or right; a: a scale at its left 1, right 2
    eSynthLibFrontCorner     // notes §11: a triangle under the line from x, y to x + w, y + h
} tSynthLibFrontKind;

// notes §3: what a button does, and what lights it or an LED
typedef enum {
    eSynthLibFrontNothing = 0, // the instrument's, with no counterpart in the plug-in: its legend is dimmed
    eSynthLibFrontToggle,      // a: an Off/On parameter
    eSynthLibFrontSet,         // a: a parameter, b: the step it goes to
    eSynthLibFrontSelect,      // a: a group, b: the value chosen
    eSynthLibFrontNext,        // a: a group, b: how many values it goes round; lit when b is 2 and it stands at 1
    eSynthLibFrontMenu,        // a: the menu it opens, or closes
    eSynthLibFrontPage,        // b: the way it moves through the display's pages
    eSynthLibFrontExit,        // closes the menu
    eSynthLibFrontUndo,        // redo while the shift group stands at 1
    eSynthLibFrontProduct      // the press and lit hooks, by id
} tSynthLibFrontDoes;

typedef enum {
    eSynthLibFrontDown = 0,
    eSynthLibFrontMoved,
    eSynthLibFrontUp
} tSynthLibFrontPhase;

typedef struct {
    tSynthLibFrontKind kind;
    uint32_t           id;
    double             x, y, w, h;
    const char *       text;
    const char *       second;  // the shifted legend, under the first
    uint32_t           ink;     // 0xRRGGBB
    uint32_t           fill;
    tSynthLibFrontDoes does;
    uint32_t           a;
    int32_t            b;
} tSynthLibFrontPart;

// notes §8: a control that is more than one parameter, or not quite one: 0..1, its places less one, and how it reads
typedef struct {
    double  at, reset;
    int32_t steps;
    char    name[48], text[48];
} tSynthLibFrontOwn;

// notes §13: the cursor under one of them, line -1 for none
#define SYNTHLIB_FRONT_CHARS    (40)
typedef struct {
    char line[2][SYNTHLIB_FRONT_CHARS + 1];
    int  cursorLine, cursorAt;
} tSynthLibFrontScreen;

// notes §14: an LCD with large figures over two lines of characters, the second the other way round
#define SYNTHLIB_FRONT_COLUMNS    (22)
typedef struct {
    char figures[8]; // '.' lights the point of the figure before it
    char line[SYNTHLIB_FRONT_COLUMNS + 1];
    char bar[SYNTHLIB_FRONT_COLUMNS + 1];
} tSynthLibFrontSegments;

// notes §18: a graphic display's dots, 1 for a dark one
#define SYNTHLIB_FRONT_DOTS_W    (128)
#define SYNTHLIB_FRONT_DOTS_H    (64)
typedef uint8_t tSynthLibFrontDots[SYNTHLIB_FRONT_DOTS_H][SYNTHLIB_FRONT_DOTS_W];

// notes §19
typedef struct {
    tSynthLibFrontKind kind;
    uint32_t           first, last; // the ids it is for
    const char *       text;        // its name, a line break, what it does
} tSynthLibFrontTip;

// what a press takes hold of: a parameter, or with turn set the product's own control
typedef struct {
    uint32_t   paramId;
    tRectangle dial;
    double     sweep;          // degrees from end to end
    double     middle;         // the middle of them, from the top
    bool       places;         // a switch's: no double click to its default
    double     slideX, slideY; // notes §15: a slider's travel, canvas units from 0 to 1; both 0 for a knob
    void (*turn)(void * user, uint32_t id, double at);
    uint32_t   id;
    double     at, reset;
    int32_t    steps;
} tSynthLibFrontGrab;

// notes §4: one of the parameters a menu shows, under the name the instrument gives it; `displayValues` of them a page
typedef struct {
    uint32_t     paramId; // SYNTHLIB_FRONT_NONE leaves its place empty
    const char * label;   // NULL for the control's own
    const char * title;   // on a page's first: the page's title, where it is not the menu's
} tSynthLibFrontItem;

typedef struct {
    const char *               title;
    const tSynthLibFrontItem * items;
    uint32_t                   count;
    uint32_t                   siblings; // notes §4: this many menus from here on, one for each value of `group`; 0 for one alone
    uint32_t                   group;
} tSynthLibFrontMenu;

typedef struct {
    double                     x, y;           // the page's place on the canvas
    double                     originX;        // the table's x at the panel's left edge
    double                     scaleX, scaleY; // the table's units on the canvas
    const tSynthLibFrontPart * parts;
    uint32_t                   count;
    const tSynthLibFrontMenu * menus;
    double                     viewWidth;           // notes §12: a panel wider than this slides under it, with a map of itself to slide it by; 0 for none
    double                     mapHeight;           // on the lower blanking plate
    double                     fillTop, fillBottom; // notes §7: blanking plates from here to the panel and on down to here; 0 for none
    double                     knobSize, buttonW, buttonH, ledSize, textH;
    double                     buttonLegendW;       // 0 for the button's and a little
    bool                       roundButtons;        // which light themselves
    bool                       slotButtons;         // notes §11: set in a square slot; a button's h is its height, with no legend of its own
    uint32_t                   knobColour, buttonColour, litColour, dimInk, shiftInk;
    uint32_t                   displayColour, displayInk;
    uint32_t                   displayValues;  // parameters on it at once
    bool                       displayColumns; // side by side; false one under another
    uint32_t                   displayRows;    // notes §21: of them, for columns; 0 for one
    int32_t                    shiftGroup;     // the group that swaps the legends, -1 for none
    bool                       legendsAbove;   // the knobs'
    tSynthLibFrontKnobs        knobStyle;      // notes §8
    double                     placeH;         // a selector's places
    double                     textMinH;       // how small a legend may go to fit its width; 0 for the usual
    uint32_t                   switchColour;   // where a switch has no fill
    uint32_t                   cursorGroup;    // notes §8: one more than the group that shows the display's cursor; 0 for none
    // the parameter a knob turns now, or SYNTHLIB_FRONT_NONE
    uint32_t (*knob)(void * user, uint32_t id, const int32_t * group, const double * values);
    void (*press)(void * user, uint32_t id, const int32_t * group, const double * values);
    bool (*lit)(void * user, uint32_t id, const int32_t * group, const double * values);
    void (*rest)(void * user, char * upper, char * lower, size_t len); // the display with nothing open
    void (*own)(void * user, uint32_t id, const double * values, tSynthLibFrontOwn * out);
    void (*turn)(void * user, uint32_t id, double at);
    // notes §9: wheels and pads, 0..1 from the left and from the bottom; and the keys, velocity 0 for one let go
    void (*move)(void * user, uint32_t id, double x, double y, tSynthLibFrontPhase phase);
    bool (*spot)(void * user, uint32_t id, const double * values, double * x, double * y);  // where it stands; false for nowhere
    void (*key)(void * user, int note, double velocity);
    // notes §10: a display of two lines - a title, and its parameters side by side as "label value"; the knobs' own
    // values as bars under the resting title, false for none there
    bool   displayTwoLines;
    bool   displayTitleOnly;                                                                // the title has the line to itself
    double displayPad;                                                                      // 0 for the usual
    bool (*bar)(void * user, uint32_t place, const double * values, char * label, size_t len, double * at);
    const char * (*typing)(void * user);                                                    // digits typed so far for the current parameter, or NULL
    // notes §11: the LEDs lit round a knob, 0..1 each: how many of the two, or -1 for its own value's
    int (*ring)(void * user, uint32_t id, const double * values, double * at);
    void (*digits)(void * user, uint32_t id, const double * values, char * out, size_t len); // '.' lights the point of the figure before it
    void (*hold)(void * user, uint32_t id, const int32_t * group, bool down);                // a Product button going down and coming up
    // notes §13: a display of characters in two lines, the product's own; true where it shows every control's value itself
    bool (*screen)(void * user, const double * values, tSynthLibFrontScreen * out);
    bool     knobFigures;                                                                    // 0 to 10 round each knob, but one whose a is 1; its text is its name, not drawn
    // notes §14: touched: the parameter turned last while it is news, else SYNTHLIB_FRONT_NONE; part: the knob's id
    void (*segments)(void * user, uint32_t touched, uint32_t part, const double * values, tSynthLibFrontSegments * out);
    bool     ovalButtons;
    bool     metalButtons;                                                                   // notes §15: each its own w by h, in its fill
    bool     valueTags;                                                                      // notes §15: the control turned shows its value beside it
    uint32_t knobLines;                                                                      // notes §16: a Pointer knob's lines round it, in place of its dots; 0 for dots
    bool     dishButtons;                                                                    // square keycaps, dished; second: on the cap; text: its name, not drawn
    bool     capButtons;                                                                     // notes §17: rubber keys, each its own w by h; second: on the cap, which lights with it; text: beneath
    // notes §18: touched and part as for segments; missing: a control with no counterpart, just moved, or NULL. out comes clear
    void (*dots)(void * user, uint32_t touched, uint32_t part, const char * missing, const double * values, tSynthLibFrontDots out);
    // notes §19: what those do that have no parameter, and no legend of their own for the help table to go by
    const tSynthLibFrontTip * tips;
    uint32_t                  tipCount;
    // notes §20: what the display shows with nothing else open, one more than the menu; 0 for rest's two lines. rest titles it
    uint32_t                  homeMenu;
    bool (*softKey)(void * user, char * out, size_t len);                 // what the key under the display does now, shown at its foot; false for nothing
    double (*glow)(void * user, uint32_t id, const double * values);      // a pad's light, 0..1, in glowColour
    uint32_t                  glowColour;
} tSynthLibFrontPanel;

// notes §6: who holds the parameters - the tabbed panel of a plug-in, or an editor
typedef struct {
    bool (*has)(uint32_t paramId);
    const double * (*values)(void);                                       // normalized, by parameter
    int32_t (*steps)(uint32_t paramId);
    int32_t (*text)(uint32_t paramId, char * out, size_t len);            // the value as shown; returns the step
    void (*name)(uint32_t paramId, bool full, char * out, size_t len);    // full: with its section's
    void (*edit)(void * user, uint32_t paramId, double normalized);
    bool (*grab)(void * user, const tSynthLibFrontGrab * what);           // the start of a drag on a knob; true when taken
    void (*undo)(bool redo);
    const char * host;                                                    // what a control may be missing from; NULL "plug-in"
} tSynthLibFrontSource;

// notes §19: what the pointer is over, for its tooltip
typedef struct {
    const tSynthLibFrontPart * part;
    uint32_t                   paramId; // SYNTHLIB_FRONT_NONE where it is not one parameter's
    bool                       works;   // false for one only the instrument has
    tRectangle                 area;
} tSynthLibFrontUnder;

bool synthlib_front_panel_under(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, tCoord at, tSynthLibFrontUnder * out);
const char * synthlib_front_panel_tip(const tSynthLibFrontPanel * panel, const tSynthLibFrontPart * part);   // its own, NULL for none

// For a product's hooks
void synthlib_front_panel_set_step(void * user, uint32_t paramId, int32_t step);                      // held to its range, and shown
void synthlib_front_panel_edit(void * user, uint32_t paramId, double normalized);                     // not shown
void synthlib_front_panel_step(void * user, int32_t direction);                                       // notes §8: the display's current parameter
void synthlib_front_panel_move(int32_t direction);                                                    // the cursor, over the page's parameters
void synthlib_front_panel_show(const char * title, const tSynthLibFrontItem * items, uint32_t count); // notes §4: its own choosing, copied
void synthlib_front_panel_close(void);
int32_t synthlib_front_panel_text(uint32_t paramId, char * out, size_t len);                          // a value as the panel shows it
void synthlib_front_panel_open_menu(uint32_t menu);
void synthlib_front_panel_select(uint32_t group, int32_t value);
void synthlib_front_panel_toggle_menu(uint32_t menu);                                    // closes it if it is the one open
bool synthlib_front_panel_menu_is(uint32_t menu);
bool synthlib_front_panel_menu_open(void);
void synthlib_front_panel_page(int32_t direction);
uint32_t synthlib_front_panel_shown(uint32_t place);                                      // the display's parameter there, or SYNTHLIB_FRONT_NONE
double synthlib_front_panel_time(void);                                                   // seconds, for a light that blinks
uint32_t synthlib_front_panel_current(void);                                              // the display's one turned last, else its first

// The calls of whoever puts the panel on screen
void synthlib_front_panel_draw(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user);
bool synthlib_front_panel_press(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, tCoord at);                                     // true when it grabbed a dial
bool synthlib_front_panel_release(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, const void * held, tCoord at, bool repeated); // repeated: it has acted already
bool synthlib_front_panel_scroll(const tSynthLibFrontPanel * panel, double dx);                                                                                      // notes §12: canvas units; false where it does not slide
bool synthlib_front_panel_drags(void);                                                                                                                               // a wheel, pad or key is held: the pointer itself moves it
void synthlib_front_panel_drag_to(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, tCoord at);
void synthlib_front_panel_repeat(const tSynthLibFrontPanel * panel, const tSynthLibFrontSource * source, void * user, const void * held, tCoord at);

#ifdef __cplusplus
}
#endif

#endif // SYNTHLIB_FRONT_PANEL_H
