/*
 * SynthLib - a sound's name, shown on a button and edited in place.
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

// Notes: Docs/code-notes/synthlibNameField.md - "// notes §k" refers there.

#include <GLFW/glfw3.h>

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "synthlibDefs.h"
#include "geometry.h"
#include "synthlibNameField.h"
#include "synthlibUndo.h"

static uint32_t limit(const tSynthLibNameField * f) {
    return ((f->maxLength > 0) && (f->maxLength < SYNTHLIB_NAME_FIELD_MAX)) ? f->maxLength : SYNTHLIB_NAME_FIELD_MAX;
}

void synthlib_name_field_draw(tSynthLibNameField * f, tArea area, double x, double y, double height, const char * sizing, const char * name) {
    const char * shown = f->active ? f->buffer : ((name != NULL) ? name : "");

    f->rect = (tRectangle){{
                               x, y
                           }, {
                               fmax(get_text_width(sizing, height, eNoCache), get_text_width(shown, height, eNoCache)), height   // notes §4
                           }
    };
    draw_button(area, f->rect, shown, f->active ? (tRgb){0.88, 0.88, 0.88}
                                                                           : (tRgb)RGB_GREY_7);

    if (f->active) {
        char   before[SYNTHLIB_NAME_FIELD_MAX + 1];
        double cursorX, top = f->rect.coord.y + DRAW_BUTTON_MARGIN;

        snprintf(before, sizeof(before), "%.*s", (int)f->cursor, f->buffer);
        cursorX = f->rect.coord.x + DRAW_BUTTON_MARGIN + get_text_width(before, height, eNoCache);
        set_rgb_colour((tRgb)RGB_BLACK);
        render_line(area, (tCoord){cursorX, top}, (tCoord){cursorX, top + height}, 1.0);
    }
}

void synthlib_name_field_begin(tSynthLibNameField * f, const char * name) {
    snprintf(f->buffer, (size_t)limit(f) + 1, "%s", (name != NULL) ? name : "");
    f->cursor = (uint32_t)strlen(f->buffer);
    f->active = true;
}

static void commit(tSynthLibNameField * f) {
    f->active = false;

    if (f->commit != NULL) {
        synthlib_undo_label_current("Rename");   // synthlibUndo notes §5
        f->commit(f->context, f->buffer);
    }
}

bool synthlib_name_field_press(tSynthLibNameField * f, tCoord at, const char * name) {
    if (within_rectangle(at, draw_button_bounds(f->rect))) {
        if (!f->active) {
            synthlib_name_field_begin(f, name);
        }
        return true;
    }

    if (f->active) {
        commit(f);
    }
    return false;
}

bool synthlib_name_field_key(tSynthLibNameField * f, int glfwKey, unsigned int codepoint) {
    size_t len = strlen(f->buffer);

    if (!f->active) {
        return false;
    }

    switch (glfwKey) {
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER: commit(f);
            return true;

        case GLFW_KEY_ESCAPE: f->active = false;
            return true;

        case GLFW_KEY_LEFT: f->cursor  -= (f->cursor > 0) ? 1 : 0;
            return true;

        case GLFW_KEY_RIGHT: f->cursor += (f->cursor < len) ? 1 : 0;
            return true;

        case GLFW_KEY_HOME: f->cursor   = 0;
            return true;

        case GLFW_KEY_END: f->cursor    = (uint32_t)len;
            return true;

        case GLFW_KEY_BACKSPACE:

            if (f->cursor > 0) {
                memmove(&f->buffer[f->cursor - 1], &f->buffer[f->cursor], len - f->cursor + 1);
                f->cursor--;
            }
            return true;

        case GLFW_KEY_DELETE:

            if (f->cursor < len) {
                memmove(&f->buffer[f->cursor], &f->buffer[f->cursor + 1], len - f->cursor);
            }
            return true;

        default:
            break;
    }

    if ((glfwKey != GLFW_KEY_UNKNOWN) || (codepoint < 0x20u) || (codepoint > 0x7Eu) || (len >= limit(f))) {
        return glfwKey != GLFW_KEY_UNKNOWN;   // notes §3: an editing key with no meaning here is still the field's
    }
    memmove(&f->buffer[f->cursor + 1], &f->buffer[f->cursor], len - f->cursor + 1);
    f->buffer[f->cursor++] = f->capitals ? (char)toupper((int)codepoint) : (char)codepoint;
    return true;
}
