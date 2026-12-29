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

// synthlibPlugin.h notes §25b: the shape now - the descriptor's, or the plug-in's own while it shows another layout
static inline tSynthLibEditorShape synthlib_editor_shape(const tSynthLibPluginDesc * d, void * inst) {
    tSynthLibEditorShape shape = {
        d->editorDefaultWidth, d->editorMinWidth, d->editorMaxWidth, d->editorAspect, d->editorFreeAspect, false
    };
    tSynthLibEditorShape own   = shape;

    if ((inst != NULL) && (d->cb.editorShape != NULL) && d->cb.editorShape(inst, &own)) {
        own.alternate = true;
        return own;
    }
    return shape;
}

static inline double synthlib_editor_clamp(const tSynthLibEditorShape * d, double width) {
    if (width < d->minWidth) {
        width = d->minWidth;
    }
    return ((d->maxWidth > 0.0) && (width > d->maxWidth)) ? d->maxWidth : width;
}

// notes §6: the size to tell the host. A height that is the width's own by the aspect is taken from the width in pixels
static inline void synthlib_editor_pixels(const tSynthLibEditorShape * d, double scale, double width, double height, int * w, int * h) {
    *w = (int)lround(width * scale);
    *h = (int)lround(height * scale);

    if (!d->freeAspect && (d->aspect > 0.0) && (fabs(height - (width / d->aspect)) * scale < 0.001)) {
        *h = (int)lround((double)*w / d->aspect);
    }
}

// notes §6: the size allowed for the one a host proposes; a size given out before comes back unchanged
static inline void synthlib_editor_constrain(const tSynthLibEditorShape * d, double scale, int * w, int * h) {
    double wanted = (double)*w;

    if (d->freeAspect) {   // synthlibPlugin.h notes §25a
        double minHeight = ((d->aspect > 0.0) ? (d->minWidth / d->aspect) : d->minWidth) * scale;

        if ((double)*h < minHeight) {
            *h = (int)lround(minHeight);
        }
    } else if ((d->aspect > 0.0) && (lround(wanted / d->aspect) != (long)*h)) {
        wanted = (wanted + ((double)*h * d->aspect)) * 0.5;
    }
    *w = (int)lround(synthlib_editor_clamp(d, wanted / scale) * scale);

    if (!d->freeAspect && (d->aspect > 0.0)) {
        *h = (int)lround((double)*w / d->aspect);
    }
}

#endif // __SYNTHLIB_EDITOR_SIZE_H__
