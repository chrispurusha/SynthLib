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
// Notes: Docs/code-notes/synthlibPluginVst3View.mm.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_EDITOR_SIZE_H__
#define __SYNTHLIB_EDITOR_SIZE_H__

#include <math.h>

#include "synthlibPlugin.h"

// A VST3 editor's size in the host's whole pixels, the same on every platform. `scale` is pixels to a logical unit.

static inline double synthlib_editor_clamp(const tSynthLibPluginDesc * d, double width) {
    if (width < d->editorMinWidth) {
        width = d->editorMinWidth;
    }
    return ((d->editorMaxWidth > 0.0) && (width > d->editorMaxWidth)) ? d->editorMaxWidth : width;
}

// notes §6: the size to tell the host. A height that is the width's own by the aspect is taken from the width in pixels
static inline void synthlib_editor_pixels(const tSynthLibPluginDesc * d, double scale, double width, double height, int * w, int * h) {
    *w = (int)lround(width * scale);
    *h = (int)lround(height * scale);

    if (!d->editorFreeAspect && (d->editorAspect > 0.0) && (fabs(height - (width / d->editorAspect)) * scale < 0.001)) {
        *h = (int)lround((double)*w / d->editorAspect);
    }
}

// notes §6: the size allowed for the one a host proposes; a size given out before comes back unchanged
static inline void synthlib_editor_constrain(const tSynthLibPluginDesc * d, double scale, int * w, int * h) {
    double wanted = (double)*w;

    if (d->editorFreeAspect) {   // synthlibPlugin.h notes §25a
        double minHeight = ((d->editorAspect > 0.0) ? (d->editorMinWidth / d->editorAspect) : d->editorMinWidth) * scale;

        if ((double)*h < minHeight) {
            *h = (int)lround(minHeight);
        }
    } else if ((d->editorAspect > 0.0) && (lround(wanted / d->editorAspect) != (long)*h)) {
        wanted = (wanted + ((double)*h * d->editorAspect)) * 0.5;
    }
    *w = (int)lround(synthlib_editor_clamp(d, wanted / scale) * scale);

    if (!d->editorFreeAspect && (d->editorAspect > 0.0)) {
        *h = (int)lround((double)*w / d->editorAspect);
    }
}

#endif // __SYNTHLIB_EDITOR_SIZE_H__
