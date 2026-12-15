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
// Notes: Docs/code-notes/clickRegion.c.md - "// notes §k" refers there.

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "synthlibDefs.h"
#include "geometry.h"
#include "clickRegion.h"

typedef struct {
    tRectangle    rect;
    eClickLayer   layer;
    tClickHandler handler;
    void *        userData;
    bool          ownsCtx;     // notes §3: userData is ctx below, the region's own copy
    union {
        max_align_t   align;
        unsigned char bytes[CLICK_REGION_CTX_SIZE];
    } ctx;
} tClickRegion;

static tClickRegion sRegions[MAX_CLICK_REGIONS];
static uint32_t     sRegionCount   = 0;

// notes §1
static tClickRegion sCapture       = {0};
static bool         sCaptureActive = false;

static tRectangle   sClip          = {0};
static bool         sClipActive    = false;

void cancel_click_region_capture(void) {
    sCaptureActive = false;
}

void clear_click_regions(void) {
    sRegionCount = 0;
    sClipActive  = false;   // a clip must never outlive the frame that set it
}

void set_click_region_clip(const tRectangle * clip) {
    if (clip == NULL) {
        sClipActive = false;
        return;
    }
    sClip       = *clip;
    sClipActive = true;
}

// Intersect rect with the clip. Returns false if nothing of it survives.
static bool clip_rect(tRectangle * rect) {
    if (!sClipActive) {
        return true;
    }
    double left   = (rect->coord.x > sClip.coord.x) ? rect->coord.x : sClip.coord.x;
    double top    = (rect->coord.y > sClip.coord.y) ? rect->coord.y : sClip.coord.y;
    double right  = rect->coord.x + rect->size.w;
    double bottom = rect->coord.y + rect->size.h;
    double clipR  = sClip.coord.x + sClip.size.w;
    double clipB  = sClip.coord.y + sClip.size.h;

    if (right > clipR) {
        right = clipR;
    }

    if (bottom > clipB) {
        bottom = clipB;
    }

    if ((right <= left) || (bottom <= top)) {
        return false;
    }
    *rect = (tRectangle){
        {
            left, top
        }, {
            right - left, bottom - top
        }
    };
    return true;
}

static void * region_user_data(tClickRegion * region) {
    return region->ownsCtx ? (void *)region->ctx.bytes : region->userData;
}

static tClickRegion * add_region(tRectangle rect, eClickLayer layer, tClickHandler handler) {
    if (sRegionCount >= MAX_CLICK_REGIONS) {
        LOG_WARNING("MAX_CLICK_REGIONS exceeded, dropping region\n");
        return NULL;
    }

    // Clipped to the viewport that is currently drawing, if any — see set_click_region_clip(). A
    // widget scrolled out of its pane is not registered at all, which is what stops it being clicked
    // through whatever is drawn over that part of the screen.
    if (!clip_rect(&rect)) {
        return NULL;
    }
    tClickRegion * region = &sRegions[sRegionCount++];

    region->rect     = rect;
    region->layer    = layer;
    region->handler  = handler;
    region->userData = NULL;
    region->ownsCtx  = false;
    return region;
}

void register_click_region(tRectangle rect, eClickLayer layer, tClickHandler handler, void * userData) {
    tClickRegion * region = add_region(rect, layer, handler);

    if (region != NULL) {
        region->userData = userData;
    }
}

void register_click_region_copy(tRectangle rect, eClickLayer layer, tClickHandler handler, const void * ctx, size_t ctxSize) {
    if ((ctx == NULL) || (ctxSize > CLICK_REGION_CTX_SIZE)) {
        LOG_ERROR("click region context of %zu bytes over CLICK_REGION_CTX_SIZE, dropping region\n", ctxSize);
        return;
    }
    tClickRegion * region = add_region(rect, layer, handler);

    if (region != NULL) {
        region->ownsCtx = true;
        memcpy(region->ctx.bytes, ctx, ctxSize);
    }
}

// The one walk both the query and the dispatch use. Front to back: modal layer first, and within a
// layer the most recently registered wins, which is registration order = paint order = topmost.
static tClickRegion * region_at(tCoord coord, eClickLayer onlyLayer, bool anyLayer) {
    for (eClickLayer layer = eClickLayerModal; ; layer--) {
        if (anyLayer || (layer == onlyLayer)) {
            for (int32_t i = (int32_t)sRegionCount - 1; i >= 0; i--) {
                if ((sRegions[i].layer == layer) && within_rectangle(coord, sRegions[i].rect)) {
                    return &sRegions[i];
                }
            }
        }

        if (layer == eClickLayerCanvas) {
            break;
        }
    }

    return NULL;
}

bool click_region_capture_rect(tRectangle * rect) {
    if ((rect == NULL) || !sCaptureActive) {
        return false;
    }
    *rect = sCapture.rect;
    return true;
}

void * click_region_at(tCoord coord) {
    tClickRegion * region = region_at(coord, eClickLayerCanvas, true);

    return (region != NULL) ? region_user_data(region) : NULL;
}

void * click_region_at_layer(tCoord coord, eClickLayer layer) {
    tClickRegion * region = region_at(coord, layer, false);

    return (region != NULL) ? region_user_data(region) : NULL;
}

bool dispatch_click_region(tCoord coord, eClickPhase phase) {
    // A captured press owns its release outright — no coordinate lookup, so dragging off the widget
    // (or onto a different one) still delivers to whoever started the gesture.
    if ((phase == eClickRelease) && sCaptureActive) {
        // A local copy, context included: the handler may re-enter dispatch and re-arm sCapture.
        tClickRegion  captured = sCapture;
        bool          inside   = within_rectangle(coord, captured.rect);

        // Cleared BEFORE the call: a handler is free to open a modal, trigger a rescan, or otherwise
        // re-enter dispatch, and must not find a stale capture still armed when it does.
        sCaptureActive = false;
        captured.handler(coord, inside ? eClickRelease : eClickReleaseOutside, region_user_data(&captured));
        return true;
    }

    for (eClickLayer layer = eClickLayerModal; ; layer--) {
        for (int32_t i = (int32_t)sRegionCount - 1; i >= 0; i--) {
            if ((sRegions[i].layer == layer) && within_rectangle(coord, sRegions[i].rect)) {
                if (phase == eClickPress) {
                    sCapture       = sRegions[i];
                    sCaptureActive = true;
                }
                sRegions[i].handler(coord, phase, region_user_data(&sRegions[i]));
                return true;
            }
        }

        if (layer == eClickLayerCanvas) {
            break;
        }
    }

    // notes §2
    return false;
}

#ifdef __cplusplus
}
#endif
