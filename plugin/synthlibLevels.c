/*
 * SynthLib - what leaves a plug-in, on its panel: the oscilloscope, the main output's meters and the CLIP lamp.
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
// Notes: Docs/code-notes/synthlibLevels.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <time.h>

#include "synthlibDefs.h"
#include "synthlibPanelUi.h"
#include "utilsGraphics.h"
#include "buttonPress.h"
#include "synthlibLevels.h"

#define MARGIN_X        (16.0)   // as the panel's
#define TITLE_Y         (30.0)
#define LEVELS_W        (102.0)  // as the AllAlikes'
#define LEVELS_H        (32.0)
#define LEVELS_Y        (23.0)
#define CLIP_GAP        (12.0)   // after the product's name
#define CLIP_HOLD_S     (1.5)
#define CLIP_COLOUR     {1.0, 0.15, 0.1}
#define SCOPE_COLOUR    {0.40, 0.95, 0.60}
#define METER_W         (6.0)    // as synthlib_levels_draw()'s
#define METER_GAP       (2.0)
#define SCOPE_W         (74.0)

static double seconds_now(void) {
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + ((double)now.tv_nsec * 1e-9);
}

void sllv_init(tSlLevels * p, double rate) {
    synthlib_tap_init(&p->levels.tap, rate);
}

void sllv_write(tSlLevels * p, const float * left, const float * right, uint32_t frames) {
    synthlib_tap_write(&p->levels.tap, left, right, frames);

    for (uint32_t i = 0; i < frames; i++) {
        if ((fabsf(left[i]) >= 1.0f) || ((right != NULL) && (fabsf(right[i]) >= 1.0f))) {
            atomic_store(&p->clipped, true);
            return;
        }
    }
}

void sllv_note(tSlLevels * p, int note, bool on) {
    int lowest = synthlib_held_notes_change(&p->held, note, on);

    if (lowest >= 0) {
        synthlib_tap_note(&p->levels.tap, 440.0 * pow(2.0, (lowest - 69) / 12.0));
    }
}

static double title_end(const char * product) {
    char title[64];

    snprintf(title, sizeof(title), "%s%s", product, synthlib_panel_ui_is_effect() ? " FX" : "");
    return MARGIN_X + get_text_width(title, 18.0, eNoCache);
}

static double draw_clip(const char * product, bool clip) {
    double x = title_end(product) + CLIP_GAP;

    synthlib_panel_ui_fitted_button((tRectangle){{x, TITLE_Y + 8.5 - (PANEL_CLIP_H / 2.0)}, {PANEL_CLIP_W, PANEL_CLIP_H}}, "CLIP",
                                    clip ? (tRgb)CLIP_COLOUR : synthlib_button_off_colour((tRgb)CLIP_COLOUR),
                                    clip ? (tRgb)RGB_BLACK : (tRgb)RGB_PANEL_OFF_TEXT);
    return x + PANEL_CLIP_W;
}

void sllv_draw(tSlLevels * p, const char * product, double canvasWidth) {
    double seconds = seconds_now();

    if (atomic_exchange(&p->clipped, false)) {
        p->clipUntil = seconds + CLIP_HOLD_S;
    }

    if (synthlib_panel_ui_is_effect()) {   // notes §6
        return;
    }
    (void)draw_clip(product, seconds < p->clipUntil);
    synthlib_levels_draw((tRectangle){{canvasWidth - MARGIN_X - LEVELS_W, LEVELS_Y}, {LEVELS_W, LEVELS_H}}, &p->levels, (tRgb)SCOPE_COLOUR);
}

static double draw_meter(tSynthLibMeter * meter, float peak, double x, double seconds) {
    synthlib_meter_update(meter, peak, seconds);
    synthlib_meter_draw((tRectangle){{x, LEVELS_Y}, {METER_W, LEVELS_H}}, meter);
    return x + METER_W + METER_GAP;
}

double sllv_draw_taps(const tSynthLibTap * voices, const tSynthLibTap * output, bool clip, const char * product, double canvasWidth) {
    static tSynthLibMeter meterVoices, meterLeft, meterRight;
    double                seconds = seconds_now();
    double                x       = canvasWidth - MARGIN_X - LEVELS_W;
    bool                  apart   = (voices != output);
    float                 l, r;

    if (synthlib_panel_ui_is_effect()) {
        return title_end(product);
    }
    double                end     = draw_clip(product, clip);

    if ((voices == NULL) || (output == NULL)) {
        return end;
    }
    x += apart ? 0.0 : (METER_W + (2.0 * METER_GAP));
    synthlib_scope_draw((tRectangle){{x, LEVELS_Y}, {SCOPE_W, LEVELS_H}}, voices, (tRgb)SCOPE_COLOUR);
    x += SCOPE_W + (2.0 * METER_GAP);

    if (apart) {
        synthlib_tap_take_peaks((tSynthLibTap *)voices, &l, &r);
        x = draw_meter(&meterVoices, fmaxf(l, r), x, seconds) + METER_GAP;
    }
    synthlib_tap_take_peaks((tSynthLibTap *)output, &l, &r);
    x  = draw_meter(&meterLeft, l, x, seconds);
    (void)draw_meter(&meterRight, r, x, seconds);
    return end;
}

void sllv_pair_draw(tSynthLibLevels * levels, tRectangle area) {
    double now = seconds_now();
    double x   = area.coord.x + ((area.size.w - (2.0 * METER_W) - METER_GAP) / 2.0);
    float  l, r;

    synthlib_tap_take_peaks(&levels->tap, &l, &r);
    synthlib_meter_update(&levels->left, l, now);
    synthlib_meter_update(&levels->right, r, now);
    synthlib_meter_draw((tRectangle){{x, area.coord.y}, {METER_W, area.size.h}}, &levels->left);
    synthlib_meter_draw((tRectangle){{x + METER_W + METER_GAP, area.coord.y}, {METER_W, area.size.h}}, &levels->right);
}
