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
// Notes: Docs/code-notes/utilsGraphics.c.md - "// notes §k" refers there.

#ifdef __cplusplus
extern "C" {
#endif

// notes §1

// Disable warnings from external library headers etc.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"

#include <ft2build.h>
#include FT_FREETYPE_H
#pragma clang diagnostic pop

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "synthlibDefs.h"
#include "clickRegion.h"
#include "geometry.h"
#include "knobShade.h"
#include "renderBackend.h"
#include "utilsGraphics.h"

// notes §2
#define GLYPH_ATLAS_PADDING           (2)  // transparent gap between glyphs, in atlas pixels
// notes §3
#define GLYPH_SUPERSAMPLE_BELOW_PX    (12) // under this both ways, up to GLYPH_FINE_ACROSS_MAX_PX across only
#define GLYPH_FINE_ACROSS_MAX_PX      (32)
#define GLYPH_SUPERSAMPLE_FACTOR      (4)

#define GLYPH_ATLAS_MIN_PX            (4)    // below this there is no glyph left to draw
#define GLYPH_ATLAS_MAX_PX            (256)
#define GLYPH_ATLAS_CACHE_SIZE        (48)   // distinct drawn text heights kept resident: more than a window draws, or each frame rebuilds them
#define GLYPH_REFERENCE_PX            (72.0) // size the canonical layout metrics are taken at

typedef struct {
    int       pixelHeight;                   // key: drawn text height this atlas serves, 0 when unused
    int       across;                        // atlas pixels per drawn pixel, 1 = blitted 1:1
    int       down;
    uint32_t  texture;                       // opaque backend handle, not a GLuint — see utilsGraphics.h
    int       width;
    int       height;
    uint64_t  lastUsed;
    GlyphInfo info[MAX_GLYPH_CHAR];
} tSizedAtlas;

static tSizedAtlas    gAtlasCache[GLYPH_ATLAS_CACHE_SIZE]    = {};
static uint64_t       gAtlasUseCounter                       = 0;
static GlyphInfo      gCanonInfo[MAX_GLYPH_CHAR]             = {0};  // canonical layout metrics, never drawn from
static char *         gFontPath                              = NULL; // retained so atlases can be built on demand
static double         gCanonEmPx                             = 0.0;  // gMaxAscent + gMaxDescent at GLYPH_REFERENCE_PX

// Text widths are derived from the glyph metrics, so the cache has to be dropped whenever the
// atlas is re-rasterized (hinting means widths are not exactly proportional across sizes).
#define TEXT_WIDTH_CACHE_SIZE    (64)
static struct {
    const char * text;
    double       height;
    double       width;
}                     gTextWidthCache[TEXT_WIDTH_CACHE_SIZE] = {0};
static int            gTextWidthCacheCount                   = 0;

static void clear_text_width_cache(void) {
    gTextWidthCacheCount = 0;
}

static tSizedAtlas * atlas_for_height(int pixelHeight);             // defined with the glyph atlas code below
static double         gMaxAscent                             = 0.0; // Used for dealing with preloaded text character height
static double         gMaxDescent                            = 0.0;
static double         gMetricsHeight                         = 0.0;
// One pane of the module canvas — see the module-pane block in utilsGraphics.h. Scroll and
// zoom are per pane. top/height are fractions of the canvas band, so pane 0's
// {0.0, 1.0} is the whole band and reproduces the single-canvas behaviour exactly.
typedef struct {
    double xScrollPercent;
    double yScrollPercent;
    double top;
    double height;
    double zoom;
} tModulePane;

static tModulePane    gModulePane[MAX_MODULE_PANES]          = {
    {0.0, 0.0, 0.0, 1.0, NO_ZOOM},
    {0.0, 0.0, 0.0, 0.0, NO_ZOOM},
};
static uint32_t       gModulePaneCount                       = 1;
static uint32_t       gCurrentModulePane                     = 0;

static int            gRenderWidth                           = 0;
static int            gRenderHeight                          = 0;
static tSynthLibTheme gTheme                                 = {0}; // Set once via configure_synthlib_theme() — see utilsGraphics.h

void configure_synthlib_theme(tSynthLibTheme theme) {
    gTheme = theme;
}

static inline double scale(double value) {
    return value * gModulePane[gCurrentModulePane].zoom;
}

static inline double global_scale(double value) {
    return value * gGlobalGuiScale;
}

void set_module_pane(uint32_t pane) {
    if (pane < MAX_MODULE_PANES) {
        gCurrentModulePane = pane;
    }
}

uint32_t module_pane(void) {
    return gCurrentModulePane;
}

uint32_t module_pane_count(void) {
    return gModulePaneCount;
}

void set_module_pane_count(uint32_t count) {
    if ((count >= 1) && (count <= MAX_MODULE_PANES)) {
        gModulePaneCount = count;
    }
}

void set_module_pane_extent(uint32_t pane, double topFraction, double heightFraction) {
    if (pane >= MAX_MODULE_PANES) {
        return;
    }
    gModulePane[pane].top    = topFraction;
    gModulePane[pane].height = heightFraction;
}

double calc_scroll_x(void) {
    tRectangle area  = module_area();
    double     value = 0.0;

    value = (gModulePane[gCurrentModulePane].xScrollPercent * (scale((MAX_COLUMNS + 1) * MODULE_X_SPAN) - area.size.w)) / 100.0;

    if (value < 0.0) {
        value = 0.0;
    }
    return value;
}

double calc_scroll_y(void) {
    tRectangle area  = module_area();
    double     value = 0.0;

    value = (gModulePane[gCurrentModulePane].yScrollPercent * (scale(((MAX_ROWS + 1) + (MAX_ROWS_MODULE - 1)) * MODULE_Y_SPAN) - area.size.h)) / 100.0;

    if (value < 0.0) {
        value = 0.0;
    }
    return value;
}

static tCoord scale_coord(tCoord coord) {
    return (tCoord){
        scale(coord.x), scale(coord.y)
    };
}

static tSize scale_size(tSize size) {
    return (tSize){
        scale(size.w), scale(size.h)
    };
}

static tRectangle scale_rectangle(tRectangle rectangle) {
    return (tRectangle){
        scale_coord(rectangle.coord), scale_size(rectangle.size)
    };
}

static tCoord global_scale_coord(tCoord coord) {
    return (tCoord){
        global_scale(coord.x), global_scale(coord.y)
    };
}

static tSize global_scale_size(tSize size) {
    return (tSize){
        global_scale(size.w), global_scale(size.h)
    };
}

static tRectangle global_scale_rectangle(tRectangle rectangle) {
    return (tRectangle){
        global_scale_coord(rectangle.coord), global_scale_size(rectangle.size)
    };
}

static tCoord adjust_to_module_area_coord(tCoord coord) {
    tRectangle area = module_area();

    coord.x += area.coord.x;
    coord.y += area.coord.y;
    return coord;
}

static tRectangle adjust_to_module_area_rectangle(tRectangle rectangle) {
    return (tRectangle){
        adjust_to_module_area_coord(rectangle.coord), rectangle.size
    };
}

static tCoord adjust_scroll_coord(tCoord coord) {
    coord.x -= calc_scroll_x();
    coord.y -= calc_scroll_y();
    return coord;
}

static tRectangle adjust_scroll_rectangle(tRectangle rectangle) {
    return (tRectangle){
        adjust_scroll_coord(rectangle.coord), rectangle.size
    };
}

static tCoord scale_scroll_adjust_coord(tCoord coord) {
    coord = scale_coord(coord);
    coord = adjust_scroll_coord(coord);
    coord = adjust_to_module_area_coord(coord);
    return coord;
}

static tRectangle scale_scroll_adjust_rectangle(tRectangle rectangle) {
    rectangle = scale_rectangle(rectangle);
    rectangle = adjust_scroll_rectangle(rectangle);
    rectangle = adjust_to_module_area_rectangle(rectangle);
    return rectangle;
}

tRectangle module_area_for_pane(uint32_t pane) {
    // The canvas BAND: everything between the top bar and the scrollbars. This is what the single
    // canvas used to be, and it is what the panes divide up between them.
    double left       = MODULE_MARGIN;
    double bandTop    = gTheme.topBarHeight + MODULE_MARGIN;
    double width      = (gRenderWidth / gGlobalGuiScale) - MODULE_SCROLLBAR_WIDTH - (MODULE_MARGIN * 2.0);
    double bandHeight = (gRenderHeight / gGlobalGuiScale) - gTheme.topBarHeight - MODULE_SCROLLBAR_WIDTH - (MODULE_MARGIN * 2.0);

    if (pane >= MAX_MODULE_PANES) {
        pane = 0;
    }
    // notes §4
    return (tRectangle){{
                            left, bandTop + (bandHeight * gModulePane[pane].top)
                        }, {
                            width, bandHeight * gModulePane[pane].height
                        }
    };
}

tRectangle module_area(void) {
    return module_area_for_pane(gCurrentModulePane);
}

// notes §5

// tVertex is renderBackend.h's — it is the wire format between this file and whichever backend
// is compiled, so it is declared where the contract is.

static tVertex * gBatchVerts    = NULL;
static size_t    gBatchCount    = 0;
static size_t    gBatchCap      = 0;
static uint32_t  gBatchTexture  = 0;   // 0 = untextured

// THE CURRENT COLOUR, which used to be GL's. set_rgb_colour()/set_rgba_colour() are called ~188
// times across the three apps to set the colour of whatever is drawn next; that was glColor3f/4f,
// i.e. GL state. It is a plain variable now, written into each vertex at append time.
static tRgba     gCurrentColour = {1.0, 1.0, 1.0, 1.0};

static void batch_push(float x, float y, float u, float v, tRgba c) {
    if (gBatchCount == gBatchCap) {
        size_t    newCap = (gBatchCap == 0) ? 4096 : (gBatchCap * 2);
        tVertex * grown  = (tVertex *)realloc(gBatchVerts, newCap * sizeof(tVertex));

        if (grown == NULL) {
            return;    // Drop the vertex rather than die mid-frame; the frame redraws constantly.
        }
        gBatchVerts = grown;
        gBatchCap   = newCap;
    }
    gBatchVerts[gBatchCount++] = (tVertex){
        x, y, u, v,
        (float)c.red, (float)c.green, (float)c.blue, (float)c.alpha
    };
}

// notes §6
void render_backend_flush(void) {
    if (gBatchCount == 0) {
        return;
    }
    gfx_submit(gBatchVerts, gBatchCount, gBatchTexture);
    gBatchCount = 0;
}

void render_present(void) {
    render_backend_flush();
    gfx_present();
}

// Anything that changes how following vertices rasterize flushes what is already queued first.
static void batch_set_texture(uint32_t texture) {
    if (texture != gBatchTexture) {
        render_backend_flush();
        gBatchTexture = texture;
    }
}

// notes §7
static void batch_untextured(void) {
    batch_set_texture(0);
}

// ── Topology helpers ─────────────────────────────────────────────────────────
// Each mirrors one of the four glBegin modes the old code used.

static void batch_tri(float x0, float y0, float x1, float y1, float x2, float y2, tRgba c) {
    batch_untextured();
    batch_push(x0, y0, 0.0f, 0.0f, c);
    batch_push(x1, y1, 0.0f, 0.0f, c);
    batch_push(x2, y2, 0.0f, 0.0f, c);
}

// GL_QUADS, one quad: corners in the same order the old glVertex calls used.
static void batch_quad(float x0, float y0, float x1, float y1,
                       float x2, float y2, float x3, float y3, tRgba c) {
    batch_tri(x0, y0, x1, y1, x2, y2, c);
    batch_tri(x0, y0, x2, y2, x3, y3, c);
}

// GL_QUADS with texture coordinates, for the glyph atlas and render_texture().
static void batch_quad_uv(float x0, float y0, float u0, float v0,
                          float x1, float y1, float u1, float v1,
                          float x2, float y2, float u2, float v2,
                          float x3, float y3, float u3, float v3, tRgba c) {
    batch_push(x0, y0, u0, v0, c);
    batch_push(x1, y1, u1, v1, c);
    batch_push(x2, y2, u2, v2, c);

    batch_push(x0, y0, u0, v0, c);
    batch_push(x2, y2, u2, v2, c);
    batch_push(x3, y3, u3, v3, c);
}

// GL_TRIANGLE_STRIP, fed one vertex at a time exactly as the old loops did.
typedef struct {
    float x[2], y[2];
    tRgba c[2];
    int   n;
} tStripBuild;

static void strip_add(tStripBuild * s, float x, float y, tRgba c) {
    batch_untextured();

    if (s->n >= 2) {
        batch_push(s->x[0], s->y[0], 0.0f, 0.0f, s->c[0]);
        batch_push(s->x[1], s->y[1], 0.0f, 0.0f, s->c[1]);
        batch_push(x, y, 0.0f, 0.0f, c);

        s->x[0] = s->x[1];
        s->y[0] = s->y[1];
        s->c[0] = s->c[1];
        s->x[1] = x;
        s->y[1] = y;
        s->c[1] = c;
    } else {
        s->x[s->n] = x;
        s->y[s->n] = y;
        s->c[s->n] = c;
        s->n++;
    }
}

// GL_TRIANGLE_FAN. First vertex is the hub, as it was for glBegin(GL_TRIANGLE_FAN).
typedef struct {
    float cx, cy, px, py;
    int   n;
} tFanBuild;

static void fan_add(tFanBuild * f, float x, float y, tRgba c) {
    if (f->n == 0) {
        f->cx = x;
        f->cy = y;
    } else if (f->n == 1) {
        f->px = x;
        f->py = y;
    } else {
        batch_tri(f->cx, f->cy, f->px, f->py, x, y, c);
        f->px = x;
        f->py = y;
    }
    f->n++;
}

void module_pane_clip_begin(void) {
    tRectangle pane = module_area();

    // Framebuffer pixels, origin TOP LEFT — the same space the vertices are in. The flip to
    // whatever the backend's scissor origin is belongs to the backend and used to be here.
    double     x    = pane.coord.x * gGlobalGuiScale;
    double     y    = pane.coord.y * gGlobalGuiScale;
    double     w    = pane.size.w * gGlobalGuiScale;
    double     h    = pane.size.h * gGlobalGuiScale;

    if (w < 0.0) {
        w = 0.0;
    }

    if (h < 0.0) {
        h = 0.0;
    }
    // Anything already queued was drawn UNCLIPPED and must go out before the clip exists.
    render_backend_flush();

    // notes §8
    gfx_scissor((int)x, (int)y, (int)(x + w) - (int)x, (int)(y + h) - (int)y);

    // notes §9
    set_click_region_clip(&pane);
}

void module_pane_clip_end(void) {
    // ...and what was queued INSIDE the clip must go out before it is dropped.
    render_backend_flush();

    gfx_scissor(0, 0, -1, 0);   // negative width = clipping off
    set_click_region_clip(NULL);
}

void render_clip_begin(tRectangle rectangle) {   // notes §17 in utilsGraphics.h.md
    rectangle = global_scale_rectangle(rectangle);
    double x = rectangle.coord.x, y = rectangle.coord.y;
    double w = fmax(rectangle.size.w, 0.0), h = fmax(rectangle.size.h, 0.0);

    render_backend_flush();
    gfx_scissor((int)x, (int)y, (int)(x + w) - (int)x, (int)(y + h) - (int)y);
}

void render_clip_end(void) {
    render_backend_flush();
    gfx_scissor(0, 0, -1, 0);
}

// notes §10
bool rectangle_visible_in_module_area(tRectangle rectangle) {
    tRectangle screenRect = scale_scroll_adjust_rectangle(rectangle);
    tRectangle viewport   = module_area();

    return !(  (screenRect.coord.x + screenRect.size.w) < viewport.coord.x
            || screenRect.coord.x > (viewport.coord.x + viewport.size.w)
            || (screenRect.coord.y + screenRect.size.h) < viewport.coord.y
            || screenRect.coord.y > (viewport.coord.y + viewport.size.h));
}

static void internal_render_line(tCoord start, tCoord end, double thickness) {
    double      half_thickness = thickness * 0.5;
    double      dx             = end.x - start.x;
    double      dy             = end.y - start.y;
    double      length         = sqrt(dx * dx + dy * dy);

    if (length == 0.0) {
        return;
    }
    // Normalize direction
    double      nx             = dx / length;
    double      ny             = dy / length;

    // Perpendicular vector (for thickness)
    double      px             = -ny * half_thickness;
    double      py             = nx * half_thickness;

    // Draw the thick line as a rectangle. Fed through strip_add in the same order the four
    // glVertex calls used, so the two triangles cover exactly what GL_TRIANGLE_STRIP covered.
    tStripBuild strip          = {0};

    strip_add(&strip, (float)(start.x - px), (float)(start.y - py), gCurrentColour);
    strip_add(&strip, (float)(start.x + px), (float)(start.y + py), gCurrentColour);
    strip_add(&strip, (float)(end.x - px), (float)(end.y - py), gCurrentColour);
    strip_add(&strip, (float)(end.x + px), (float)(end.y + py), gCurrentColour);
}

static tDialStyle gDialStyle = eDialStyleClassic;    // dials and buttons, utilsGraphics.h notes §15

static void internal_render_rectangle(tRectangle rectangle) {
    if ((rectangle.size.w > 0.0) && (rectangle.size.h > 0.0)) {
        batch_quad((float)rectangle.coord.x, (float)rectangle.coord.y,
                   (float)(rectangle.coord.x + rectangle.size.w), (float)rectangle.coord.y,
                   (float)(rectangle.coord.x + rectangle.size.w), (float)(rectangle.coord.y + rectangle.size.h),
                   (float)rectangle.coord.x, (float)(rectangle.coord.y + rectangle.size.h),
                   gCurrentColour);
    }
}

static void internal_render_texture(tRectangle rectangle, uint32_t texture) {
    if ((rectangle.size.w > 0.0) && (rectangle.size.h > 0.0)) {
        batch_set_texture(texture);

        // notes §11
        gCurrentColour = (tRgba){
            1.0, 1.0, 1.0, 1.0
        };

        batch_quad_uv((float)rectangle.coord.x, (float)rectangle.coord.y, 0.0f, 0.0f,
                      (float)(rectangle.coord.x + rectangle.size.w), (float)rectangle.coord.y, 1.0f, 0.0f,
                      (float)(rectangle.coord.x + rectangle.size.w), (float)(rectangle.coord.y + rectangle.size.h), 1.0f, 1.0f,
                      (float)rectangle.coord.x, (float)(rectangle.coord.y + rectangle.size.h), 0.0f, 1.0f,
                      gCurrentColour);
    }
}

static void internal_render_circle_part(tCoord coord, double radius, int segments, int startSeg, int numSegs) {
    double    angle = 0.0;
    double    x     = 0.0;
    double    y     = 0.0;
    int       i     = 0;

    // seg 0 starting point = horizontel, right

    tFanBuild fan   = {0};

    fan_add(&fan, (float)coord.x, (float)coord.y, gCurrentColour);  // Center

    for (i = 0; i <= numSegs; i++) {
        angle = 2.0f * M_PI * (double)(i + startSeg) / (double)segments;
        x     = coord.x + cos(angle) * radius;
        y     = coord.y + sin(angle) * radius;
        fan_add(&fan, (float)x, (float)y, gCurrentColour);
    }
}

static void internal_render_circle_line_part_angle(tCoord coord, double radius, double startAngle, double endAngle, double thickness, int numSteps) {
    const double DEG_TO_RAD     = M_PI / 180.0;
    double       angle, x_inner, y_inner, x_outer, y_outer;
    double       half_thickness = thickness * 0.5;

    // Normalize angle range
    double       sweep          = fmod((endAngle - startAngle + 360.0), 360.0);

    if (sweep == 0) {
        return;                    // Avoid rendering nothing
    }
    // GL_LINE_SMOOTH used to be enabled here. It only ever applied to GL_LINES, and this has
    // drawn triangles for as long as it has existed, so it did nothing at all.
    tStripBuild  strip          = {0};

    for (int i = 0; i <= numSteps; i++) {
        double interpAngle = startAngle + (sweep * (double)i / (double)numSteps);
        angle   = (interpAngle - 90.0) * DEG_TO_RAD;   // 0° is at the top

        // Inner edge
        x_inner = coord.x + cos(angle) * (radius - half_thickness);
        y_inner = coord.y + sin(angle) * (radius - half_thickness);

        // Outer edge
        x_outer = coord.x + cos(angle) * (radius + half_thickness);
        y_outer = coord.y + sin(angle) * (radius + half_thickness);

        strip_add(&strip, (float)x_inner, (float)y_inner, gCurrentColour);
        strip_add(&strip, (float)x_outer, (float)y_outer, gCurrentColour);
    }
}

// notes §12
typedef struct {
    unsigned char glyph;    // what to draw from the ASCII atlas
    uint32_t      bytes;    // how many bytes of the input this consumed; never 0
} tGlyphStep;

static tGlyphStep next_glyph(const char * ch) {
    unsigned char first     = (unsigned char)ch[0];

    if (first < MAX_GLYPH_CHAR) {
        return (tGlyphStep){
            first, 1
        };
    }
    // Decode one UTF-8 sequence. A truncated or malformed one consumes its lead byte only, so a
    // corrupt string still terminates rather than walking off the end.
    uint32_t      codePoint = 0;
    uint32_t      length    = 0;

    if ((first & 0xE0) == 0xC0) {
        codePoint = first & 0x1Fu;
        length    = 2;
    } else if ((first & 0xF0) == 0xE0) {
        codePoint = first & 0x0Fu;
        length    = 3;
    } else if ((first & 0xF8) == 0xF0) {
        codePoint = first & 0x07u;
        length    = 4;
    } else {
        return (tGlyphStep){
            '?', 1
        };
    }

    for (uint32_t i = 1; i < length; i++) {
        if ((ch[i] & 0xC0) != 0x80) {
            return (tGlyphStep){
                '?', 1
            };
        }
        codePoint = (codePoint << 6) | ((unsigned char)ch[i] & 0x3Fu);
    }

    switch (codePoint) {
        case 0x2013:            // en dash
        case 0x2014: return (tGlyphStep){
                '-', length
            };                                           // em dash — by far the common one here

        case 0x2018:
        case 0x2019: return (tGlyphStep){
                '\'', length
            };                                           // curly single quotes

        case 0x201C:
        case 0x201D: return (tGlyphStep){
                '"', length
            };                                           // curly double quotes

        case 0x2022: return (tGlyphStep){
                '*', length
            };                                           // bullet

        case 0x00B0: return (tGlyphStep){
                'o', length
            };                                           // degree

        case 0x00D7: return (tGlyphStep){
                'x', length
            };                                           // multiplication sign

        case 0x2192: return (tGlyphStep){
                '>', length
            };                                           // rightwards arrow

        case 0x00A0: return (tGlyphStep){
                ' ', length
            };                                           // non-breaking space

        default:     return (tGlyphStep){
                '?', length
            };
    }
}

static double gTextScale = 1.0;   // utilsGraphics.h notes §18

void synthlib_text_scale(double scale) {
    if ((scale > 0.0) && (scale != gTextScale)) {
        gTextScale = scale;
        clear_text_width_cache();
    }
}

static void internal_render_text(tRectangle rectangle, const char * text) {
    double        scaleFactor = 0.0;
    const char *  ch          = NULL;

    if (text == NULL) {
        //LOG_ERROR("render_text text=NULL\n");
        return;
    }

    if (*text == '\0') {
        return;
    }
    rectangle.coord.y -= rectangle.size.h * (gTextScale - 1.0) / 2.0;
    rectangle.size.h  *= gTextScale;

    // rectangle is already in framebuffer pixels, so this is the true on-screen text height.
    // Round it to whole pixels and draw from a glyph atlas rasterized at exactly that size.
    int           pixelHeight = (int)lround(rectangle.size.h);
    tSizedAtlas * atlas       = atlas_for_height(pixelHeight);

    if (atlas == NULL) {
        return;
    }
    // notes §13
    batch_set_texture(atlas->texture);

    // No glScalef: glyphs are blitted at their rasterized size, one texel per pixel. Positions are
    // snapped to whole pixels so that stays true for every glyph in the string.
    scaleFactor        = rectangle.size.h / (gMaxAscent + gMaxDescent);

    // notes §14
    double        originX     = round(rectangle.coord.x);
    double        baselineY   = round(rectangle.coord.y + (gMaxAscent * scaleFactor));

    // notes §15
    double        xCharOffset = 0.0;

    // notes §16
    double        fit         = (atlas->down > 1) ? (rectangle.size.h / (double)pixelHeight) : 1.0;
    double        acrossScale = fit / (double)atlas->across;
    double        downScale   = fit / (double)atlas->down;

    ch                 = text;

    while (*ch) {
        // A whole UTF-8 sequence at a time, not a byte — see next_glyph().
        tGlyphStep    step      = next_glyph(ch);
        unsigned char character = step.glyph;
        GlyphInfo *   glyph     = &atlas->info[character];

        // Texture coordinates for the glyph
        double        u1        = glyph->u1;
        double        v1        = glyph->v1;
        double        u2        = glyph->u2;
        double        v2        = glyph->v2;

        // notes §17
        double        xPen      = (atlas->across == 1) ? round(originX + xCharOffset)
                                  : (originX + xCharOffset);
        double        xPos      = xPen + (glyph->offset_x * acrossScale);
        double        yPos      = baselineY - (glyph->offset_y * downScale);
        double        w         = glyph->width * acrossScale;
        double        h         = glyph->height * downScale;

        if ((w > 0.0) && (h > 0.0)) {
            batch_quad_uv((float)xPos, (float)yPos, (float)u1, (float)v1,               // Bottom-left
                          (float)(xPos + w), (float)yPos, (float)u2, (float)v1,         // Bottom-right
                          (float)(xPos + w), (float)(yPos + h), (float)u2, (float)v2,   // Top-right
                          (float)xPos, (float)(yPos + h), (float)u1, (float)v2,         // Top-left
                          gCurrentColour);
        }
        xCharOffset += gCanonInfo[character].advance_x * scaleFactor;

        ch          += step.bytes;
    }
}

tRectangle render_line(tArea area, tCoord start, tCoord end, double thickness) {
    tRectangle retRectangle = {0};

    if (area == moduleArea) {
        start     = scale_scroll_adjust_coord(start);
        end       = scale_scroll_adjust_coord(end);
        thickness = scale(thickness);
    }
    retRectangle = (tRectangle){{
                                    0.0, 0.0
                                }, {
                                    0.0, 0.0
                                }
    };

    start        = global_scale_coord(start);
    end          = global_scale_coord(end);
    thickness    = global_scale(thickness);

    internal_render_line(start, end, thickness);

    return retRectangle;
}

tRectangle render_rectangle(tArea area, tRectangle rectangle) {
    tRectangle retRectangle = {0};

    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    retRectangle = rectangle;

    rectangle    = global_scale_rectangle(rectangle);

    internal_render_rectangle(rectangle);

    return retRectangle;
}

tRectangle render_texture(tArea area, tRectangle rectangle, uint32_t texture) {
    tRectangle retRectangle = {0};

    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    retRectangle = rectangle;

    rectangle    = global_scale_rectangle(rectangle);

    internal_render_texture(rectangle, texture);

    return retRectangle;
}

// notes §33
tRectangle render_texture_region(tArea area, tRectangle rectangle, uint32_t texture, tRectangle uv) {
    tRectangle retRectangle = {0};
    float      u0           = (float)uv.coord.x;
    float      v0           = (float)uv.coord.y;
    float      u1           = (float)(uv.coord.x + uv.size.w);
    float      v1           = (float)(uv.coord.y + uv.size.h);

    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    retRectangle = rectangle;

    rectangle    = global_scale_rectangle(rectangle);

    if ((rectangle.size.w > 0.0) && (rectangle.size.h > 0.0)) {
        float x0 = (float)rectangle.coord.x;
        float y0 = (float)rectangle.coord.y;
        float x1 = (float)(rectangle.coord.x + rectangle.size.w);
        float y1 = (float)(rectangle.coord.y + rectangle.size.h);

        batch_set_texture(texture);
        batch_quad_uv(x0, y0, u0, v0, x1, y0, u1, v0, x1, y1, u1, v1, x0, y1, u0, v1, gCurrentColour);
    }
    return retRectangle;
}

tRectangle render_rectangle_with_border(tArea area, tRectangle rectangle) {
    tRectangle retRectangle    = {0};

    if (dial_style() == eDialStyleShaded) {   // notes §47
        return render_panel_shaded(area, rectangle, (tRgb){gCurrentColour.red, gCurrentColour.green, gCurrentColour.blue});
    }
    double     borderLineWidth = BORDER_LINE_WIDTH;

    if (area == moduleArea) {
        rectangle       = scale_scroll_adjust_rectangle(rectangle);
        borderLineWidth = scale(borderLineWidth);
    }
    retRectangle    = rectangle;

    rectangle       = global_scale_rectangle(rectangle);
    borderLineWidth = global_scale(borderLineWidth);

    tRectangle line            = {0};

    internal_render_rectangle(rectangle);

    set_rgb_colour((tRgb)RGB_BLACK);
    line            = (tRectangle){{
                                       rectangle.coord.x, rectangle.coord.y + rectangle.size.h - borderLineWidth
                                   }, {
                                       rectangle.size.w, borderLineWidth
                                   }
    };
    internal_render_rectangle(line); //Bottom
    set_rgb_colour((tRgb)RGB_WHITE);
    line            = (tRectangle){{
                                       rectangle.coord.x, rectangle.coord.y
                                   }, {
                                       borderLineWidth, rectangle.size.h
                                   }
    };
    internal_render_rectangle(line); //Left
    set_rgb_colour((tRgb)RGB_WHITE);
    line            = (tRectangle){{
                                       rectangle.coord.x, rectangle.coord.y
                                   }, {
                                       rectangle.size.w, borderLineWidth
                                   }
    };
    internal_render_rectangle(line); // Top
    set_rgb_colour((tRgb)RGB_BLACK);
    line            = (tRectangle){{
                                       rectangle.coord.x + rectangle.size.w - borderLineWidth, rectangle.coord.y
                                   }, {
                                       borderLineWidth, rectangle.size.h
                                   }
    };
    internal_render_rectangle(line); // Right

    return retRectangle;
}

tRectangle render_triangle(tArea area, tTriangle triangle) {
    tRectangle retRectangle = {0};

    if (area == moduleArea) {
        triangle.coord1    = scale_scroll_adjust_coord(triangle.coord1);
        triangle.coord2rel = scale_scroll_adjust_coord(triangle.coord2rel);
        triangle.coord3rel = scale_scroll_adjust_coord(triangle.coord3rel);
    }
    retRectangle       = (tRectangle){{
                                          0.0, 0.0
                                      }, {
                                          0.0, 0.0
                                      }
    };

    triangle.coord1    = global_scale_coord(triangle.coord1);
    triangle.coord2rel = global_scale_coord(triangle.coord2rel);
    triangle.coord3rel = global_scale_coord(triangle.coord3rel);

    batch_tri((float)triangle.coord1.x, (float)triangle.coord1.y,
              (float)(triangle.coord1.x + triangle.coord2rel.x), (float)(triangle.coord1.y + triangle.coord2rel.y),
              (float)(triangle.coord1.x + triangle.coord3rel.x), (float)(triangle.coord1.y + triangle.coord3rel.y),
              gCurrentColour);

    return retRectangle;
}

tRectangle render_circle_line(tArea area, tCoord coord, double radius, int segments, double thickness) {
    tRectangle   retRectangle   = {0};

    if (area == moduleArea) {
        coord     = scale_scroll_adjust_coord(coord);
        radius    = scale(radius);
        thickness = scale(thickness); // WAS OUTSIDE. Hmmmm
    }
    retRectangle = (tRectangle){{
                                    coord.x - radius, coord.y - radius
                                }, {
                                    radius *2.0, radius *2.0
                                }
    };

    coord        = global_scale_coord(coord);
    radius       = global_scale(radius);
    thickness    = global_scale(thickness);

    const double DEG_TO_RAD     = 2.0 * M_PI / (double)segments;
    double       half_thickness = thickness * 0.5;

    // GL_LINE_SMOOTH was enabled here too, and did nothing here too — see
    // internal_render_circle_line_part_angle().
    tStripBuild  strip          = {0};

    for (int i = 0; i <= segments; i++) {
        double angle = i * DEG_TO_RAD;
        double cos_a = cos(angle);
        double sin_a = sin(angle);

        // Compute inner and outer edge vertices
        strip_add(&strip, (float)(coord.x + cos_a * (radius - half_thickness)),
                  (float)(coord.y + sin_a * (radius - half_thickness)), gCurrentColour);

        strip_add(&strip, (float)(coord.x + cos_a * (radius + half_thickness)),
                  (float)(coord.y + sin_a * (radius + half_thickness)), gCurrentColour);
    }

    return retRectangle;
}

tRectangle render_circle_part(tArea area, tCoord coord, double radius, int segments, int startSeg, int numSegs) {
    tRectangle retRectangle = {0};

    if (area == moduleArea) {
        coord  = scale_scroll_adjust_coord(coord);
        radius = scale(radius);
    }
    retRectangle = (tRectangle){{
                                    coord.x - radius, coord.y - radius
                                }, {
                                    radius *2.0, radius *2.0
                                }
    };

    coord        = global_scale_coord(coord);
    radius       = global_scale(radius);

    internal_render_circle_part(coord, radius, segments, startSeg, numSegs);

    return retRectangle;
}

tRectangle render_circle_part_angle(tArea area, tCoord coord, double radius, double startAngle, double endAngle, int numSteps) {
    tRectangle retRectangle = {0};

    if (area == moduleArea) {
        coord  = scale_scroll_adjust_coord(coord);
        radius = scale(radius);
    }
    retRectangle = (tRectangle){{
                                    coord.x - radius, coord.y - radius
                                }, {
                                    radius *2.0, radius *2.0
                                }
    };

    coord        = global_scale_coord(coord);
    radius       = global_scale(radius);

    double     angle        = 0.0;
    double     x            = 0.0;
    double     y            = 0.0;
    int        i            = 0;

    tFanBuild  fan          = {0};

    fan_add(&fan, (float)coord.x, (float)coord.y, gCurrentColour);  // Center of the circle

    // Handle cases where the arc spans across 0°
    if (endAngle < startAngle) {
        endAngle += 360.0;     // Ensure interpolation works correctly across 0°
    }

    for (i = 0; i <= numSteps; i++) {
        // Interpolate between startAngle and endAngle
        double interpAngle = startAngle + (endAngle - startAngle) * (double)i / (double)numSteps;

        if (interpAngle >= 360.0) {
            interpAngle -= 360.0;
        }
        // Convert to radians and adjust so 0° is at the top
        angle = (interpAngle - 90.0) * (M_PI / 180.0);

        // Compute vertex position
        x     = coord.x + cos(angle) * radius;
        y     = coord.y + sin(angle) * radius;
        fan_add(&fan, (float)x, (float)y, gCurrentColour);
    }

    return retRectangle;
}

// notes §34
tRectangle render_ring_part_angle(tArea area, tCoord coord, double innerRadius, double outerRadius, double startAngle, double endAngle, int numSteps) {
    tRectangle  retRectangle = {0};
    tStripBuild strip        = {0};

    if (area == moduleArea) {
        coord       = scale_scroll_adjust_coord(coord);
        innerRadius = scale(innerRadius);
        outerRadius = scale(outerRadius);
    }
    retRectangle = (tRectangle){{
                                    coord.x - outerRadius, coord.y - outerRadius
                                }, {
                                    outerRadius * 2.0, outerRadius * 2.0
                                }
    };

    coord        = global_scale_coord(coord);
    innerRadius  = global_scale(innerRadius);
    outerRadius  = global_scale(outerRadius);

    if (endAngle < startAngle) {
        endAngle += 360.0;
    }

    for (int i = 0; i <= numSteps; i++) {
        double angle = (startAngle + (endAngle - startAngle) * (double)i / (double)numSteps - 90.0) * (M_PI / 180.0);
        double cosA  = cos(angle);
        double sinA  = sin(angle);

        strip_add(&strip, (float)(coord.x + cosA * innerRadius), (float)(coord.y + sinA * innerRadius), gCurrentColour);
        strip_add(&strip, (float)(coord.x + cosA * outerRadius), (float)(coord.y + sinA * outerRadius), gCurrentColour);
    }

    return retRectangle;
}

tRectangle render_radial_line(tArea area, tCoord coord, double radius, double angleDegrees, double thickness) {
    tRectangle retRectangle = {0};

    if (area == moduleArea) {
        coord     = scale_scroll_adjust_coord(coord);
        radius    = scale(radius);
        thickness = scale(thickness);
    }
    retRectangle = (tRectangle){{
                                    coord.x - radius, coord.y - radius
                                }, {
                                    radius *2.0, radius *2.0
                                }
    };

    coord        = global_scale_coord(coord);
    radius       = global_scale(radius);
    thickness    = global_scale(thickness);

    double     angle        = 0.0;
    double     x            = 0.0;
    double     y            = 0.0;

    // Adjust so 0° is at the top
    angle        = (angleDegrees - 90.0) * (M_PI / 180.0);

    // Calculate endpoint of the line
    x            = coord.x + cos(angle) * radius;
    y            = coord.y + sin(angle) * radius;

    // Draw the line
    //render_line(xPos, yPos, x, y, thickness);
    internal_render_line((tCoord){coord.x, coord.y}, (tCoord){x, y}, thickness);

    return retRectangle;
}

// ── Render backend seam ──────────────────────────────────────────────────────
// What this is, and why it is only four functions, is in utilsGraphics.h.

// The four below keep the application-facing names, because three apps and the plug-in call them.
// Each is the portable half of its operation — the batching rule — in front of the gfx_* call that
// does the platform work. Where there is no rule to apply, the wrapper is honestly empty.
void render_backend_init(void) {
    gfx_init();
}

void render_backend_set_surface(int width, int height) {
    render_backend_flush();    // queued vertices belong to the old projection
    gfx_set_surface(width, height);
}

void render_backend_clear(tRgb colour) {
    // A clear wipes the buffer, so anything queued has to be resolved against the OLD contents
    // first. In practice the batch is empty here — the frame loop clears before it draws — but
    // this is the general rule for the seam, not an assumption about one caller.
    render_backend_flush();
    gfx_clear(colour);
}

bool render_backend_read_pixels_rgb(int x, int y, int width, int height, uint8_t * out) {
    // The frame is not finished until the batch is submitted — without this a SCREENSHOT taken
    // straight after a render would miss everything drawn since the last flush.
    render_backend_flush();
    return gfx_read_pixels_rgb(x, y, width, height, out);
}

// notes §18
uint32_t render_backend_texture_create(int width, int height, const uint8_t * rgba, tTextureFilter filter) {
    return gfx_texture_alloc(width, height, rgba, filter);
}

void render_backend_texture_update(uint32_t texture, int x, int y, int width, int height, const uint8_t * rgba) {
    // notes §19
    if (texture == gBatchTexture) {
        render_backend_flush();
    }
    gfx_texture_write(texture, x, y, width, height, rgba);
}

void render_backend_texture_destroy(uint32_t texture) {
    // Same reason as _update(), one step further: nothing queued may outlive its texture at all.
    // Owning the rule here rather than at each call site is why the glyph-atlas eviction and
    // free_textures() do not flush by hand.
    if ((texture != 0) && (texture == gBatchTexture)) {
        render_backend_flush();
        gBatchTexture = 0;
    }
    gfx_texture_free(texture);
}

uint32_t render_backend_texture_from_frame(int x, int y, int width, int height, bool * upsideDown) {
    render_backend_flush();
    return gfx_texture_from_frame(x, y, width, height, upsideDown);
}

void set_rgb_colour(tRgb rgb) {
    // glColor3f set alpha to 1.0; so does this.
    gCurrentColour = (tRgba){
        rgb.red, rgb.green, rgb.blue, 1.0
    };
}

void set_rgba_colour(tRgba rgba) {
    gCurrentColour = rgba;
}

tRgb contrasting_text_colour(tRgb bg) {
    // notes §20
    if (  ((bg.red == 0.0) && (bg.green == 0.8) && (bg.blue == 0.0))
       || ((bg.red == 0.0) && (bg.green == 0.7) && (bg.blue == 0.0))
       || ((bg.red == 0.7) && (bg.green == 0.2) && (bg.blue == 0.2))) {
        return (tRgb)RGB_BLACK;
    }
    double luminance = (0.299 * bg.red) + (0.587 * bg.green) + (0.114 * bg.blue);

    // notes §21
    return (luminance >= 0.5) ? (tRgb)RGB_BLACK : (tRgb)RGB_WHITE;
}

tRectangle render_bezier_curve(tArea area, tCoord start, tCoord control, tCoord end, double thickness, int segments) {
    tRectangle   retRectangle   = {0};

    // notes §22
    double       baseR          = gCurrentColour.red;
    double       baseG          = gCurrentColour.green;
    double       baseB          = gCurrentColour.blue;
    double       baseA          = gCurrentColour.alpha;

    // Derive highlight (top-lit) and shadow colours from base
    // Light source assumed at top — normal pointing up (negative screen-y) = highlight
    const double highlightBoost = 0.20;
    const double shadowDrop     = 0.15;

    tRgb         highlight      = {
        fmin(1.0, baseR + highlightBoost),
        fmin(1.0, baseG + highlightBoost),
        fmin(1.0, baseB + highlightBoost)
    };
    tRgb         shadow         = {
        fmax(0.0, baseR - shadowDrop),
        fmax(0.0, baseG - shadowDrop),
        fmax(0.0, baseB - shadowDrop)
    };

    if (area == moduleArea) {
        start     = scale_scroll_adjust_coord(start);
        control   = scale_scroll_adjust_coord(control);
        end       = scale_scroll_adjust_coord(end);
        thickness = scale(thickness);
    }
    retRectangle = (tRectangle){{
                                    0.0, 0.0
                                }, {
                                    0.0, 0.0
                                }
    };

    start        = global_scale_coord(start);
    control      = global_scale_coord(control);
    end          = global_scale_coord(end);
    thickness    = global_scale(thickness);

    tRgba        lit   = {highlight.red, highlight.green, highlight.blue, baseA};
    tRgba        unlit = {shadow.red, shadow.green, shadow.blue, baseA};
    tStripBuild  strip = {0};

    for (int i = 0; i <= segments; i++) {
        double t   = (double)i / (double)segments;

        double x   = (1 - t) * (1 - t) * start.x + 2 * (1 - t) * t * control.x + t * t * end.x;
        double y   = (1 - t) * (1 - t) * start.y + 2 * (1 - t) * t * control.y + t * t * end.y;

        double tx  = 2 * (1 - t) * (control.x - start.x) + 2 * t * (end.x - control.x);
        double ty  = 2 * (1 - t) * (control.y - start.y) + 2 * t * (end.y - control.y);

        double len = sqrt(tx * tx + ty * ty);

        if (len > 0.0) {
            tx /= len;
            ty /= len;
        }
        // notes §23
        double nx  = -ty * thickness * 0.5;
        double ny  = tx * thickness * 0.5;

        // notes §24
        if (ny < 0.0) {
            // Vertex A faces upward — highlight
            strip_add(&strip, (float)(x + nx), (float)(y + ny), lit);
            strip_add(&strip, (float)(x - nx), (float)(y - ny), unlit);
        } else {
            // Vertex B faces upward — highlight
            strip_add(&strip, (float)(x + nx), (float)(y + ny), unlit);
            strip_add(&strip, (float)(x - nx), (float)(y - ny), lit);
        }
    }

    // The end caps take the base colour, which gCurrentColour still holds: the lighting above
    // is per-vertex, so unlike the glColor4f calls it replaced there is nothing to put back.
    internal_render_circle_part(start, thickness / 2.0, 10, 0, 10);
    internal_render_circle_part(end, thickness / 2.0, 10, 0, 10);

    return retRectangle;
}

// notes §43: a cable in the Shaded look - a round cable lit from the upper left, its shadow on the panel below, a plug
// at each end. Uses the current colour, its alpha included, as render_bezier_curve() does.
#define CABLE_BANDS        (8)     // across the cable
#define CABLE_STEP_PX      (5.0)   // along it, at most this many pixels a step
#define CABLE_MAX_STEPS    (160)

static void cable_point(tCoord start, tCoord control, tCoord end, double t, double * x, double * y, double * px, double * py) {
    double tx  = (2.0 * (1.0 - t) * (control.x - start.x)) + (2.0 * t * (end.x - control.x));
    double ty  = (2.0 * (1.0 - t) * (control.y - start.y)) + (2.0 * t * (end.y - control.y));
    double len = sqrt((tx * tx) + (ty * ty));

    *x  = ((1.0 - t) * (1.0 - t) * start.x) + (2.0 * (1.0 - t) * t * control.x) + (t * t * end.x);
    *y  = ((1.0 - t) * (1.0 - t) * start.y) + (2.0 * (1.0 - t) * t * control.y) + (t * t * end.y);
    *px = (len > 0.0) ? (-ty / len) : 0.0;   // across the cable
    *py = (len > 0.0) ? (tx / len) : 1.0;
}

// the colour of a round cable's surface at `across` (-1 .. 1 along the screen direction (px, py))
static tRgba cable_shade(tRgba base, double px, double py, double across) {
    const double lx = -0.35, ly = -0.60, lz = 0.72;                   // towards the light: upper left and out of the screen
    const double hx = lx / 2.0, hy = ly / 2.0, hz = (lz + 1.0) / 2.0; // halfway between the light and the eye
    double       hl  = sqrt((hx * hx) + (hy * hy) + (hz * hz));
    double       nz  = sqrt(fmax(0.0, 1.0 - (across * across)));
    double       nx = across * px, ny = across * py;
    double       dif = fmax(0.0, (nx * lx) + (ny * ly) + (nz * lz));
    double       spc = pow(fmax(0.0, ((nx * hx) + (ny * hy) + (nz * hz)) / hl), 28.0) * 0.55;
    double       k   = 0.30 + (0.85 * dif);

    return (tRgba){
        fmin(1.0, (base.red * k) + spc), fmin(1.0, (base.green * k) + spc), fmin(1.0, (base.blue * k) + spc), base.alpha
    };
}

static void cable_strip(tCoord start, tCoord control, tCoord end, int steps, double half, double dx, double dy, tRgba base, bool shadow) {
    float xs[CABLE_MAX_STEPS + 1][CABLE_BANDS + 1], ys[CABLE_MAX_STEPS + 1][CABLE_BANDS + 1];
    tRgba cs[CABLE_MAX_STEPS + 1][CABLE_BANDS + 1];

    for (int i = 0; i <= steps; i++) {
        double x, y, px, py;

        cable_point(start, control, end, (double)i / steps, &x, &y, &px, &py);

        for (int b = 0; b <= CABLE_BANDS; b++) {
            double across = ((2.0 * b) / CABLE_BANDS) - 1.0;

            xs[i][b] = (float)(x + dx + (px * across * half));
            ys[i][b] = (float)(y + dy + (py * across * half));

            if (shadow) {   // soft at its edges
                cs[i][b]        = base;
                cs[i][b].alpha *= 1.0 - (across * across);
            } else {
                cs[i][b] = cable_shade(base, px, py, across);
            }
        }
    }

    batch_untextured();

    for (int i = 0; i < steps; i++) {
        for (int b = 0; b < CABLE_BANDS; b++) {
            batch_push(xs[i][b], ys[i][b], 0.0f, 0.0f, cs[i][b]);
            batch_push(xs[i + 1][b], ys[i + 1][b], 0.0f, 0.0f, cs[i + 1][b]);
            batch_push(xs[i + 1][b + 1], ys[i + 1][b + 1], 0.0f, 0.0f, cs[i + 1][b + 1]);
            batch_push(xs[i][b], ys[i][b], 0.0f, 0.0f, cs[i][b]);
            batch_push(xs[i + 1][b + 1], ys[i + 1][b + 1], 0.0f, 0.0f, cs[i + 1][b + 1]);
            batch_push(xs[i][b + 1], ys[i][b + 1], 0.0f, 0.0f, cs[i][b + 1]);
        }
    }
}

static void render_disc_shaded(tCoord c, double inner, double outer, tRgba top, tRgba bottom);

static void cable_plug(tCoord c, double radius, tRgba base) {
    tRgba lit  = {fmin(1.0, (base.red * 0.9) + 0.25), fmin(1.0, (base.green * 0.9) + 0.25), fmin(1.0, (base.blue * 0.9) + 0.25), base.alpha};
    tRgba dark = {base.red * 0.35, base.green * 0.35, base.blue * 0.35, base.alpha};
    tRgba rim  = {base.red * 0.25, base.green * 0.25, base.blue * 0.25, base.alpha};

    render_disc_shaded(c, 0.0, radius, lit, dark);
    render_disc_shaded(c, radius * 0.82, radius, rim, rim);
    render_disc_shaded((tCoord){c.x - (radius * 0.3), c.y - (radius * 0.35)}, 0.0, radius * 0.28,
                       (tRgba){1.0, 1.0, 1.0, 0.45 * base.alpha}, (tRgba){1.0, 1.0, 1.0, 0.10 * base.alpha});   // the shine
}

tRectangle render_cable_shaded(tArea area, tCoord start, tCoord control, tCoord end, double thickness) {
    tRgba  base   = gCurrentColour;

    if (area == moduleArea) {
        start     = scale_scroll_adjust_coord(start);
        control   = scale_scroll_adjust_coord(control);
        end       = scale_scroll_adjust_coord(end);
        thickness = scale(thickness);
    }
    start     = global_scale_coord(start);
    control   = global_scale_coord(control);
    end       = global_scale_coord(end);
    thickness = global_scale(thickness);

    double length = hypot(control.x - start.x, control.y - start.y) + hypot(end.x - control.x, end.y - control.y);
    int    steps  = (int)fmin(CABLE_MAX_STEPS, fmax(12.0, ceil(length / CABLE_STEP_PX)));
    double half   = thickness / 2.0;
    double drop   = fmax(1.0, thickness * 0.55);

    cable_strip(start, control, end, steps, half * 1.25, drop * 0.6, drop, (tRgba){0.0, 0.0, 0.0, 0.30 * base.alpha}, true);
    cable_strip(start, control, end, steps, half, 0.0, 0.0, base, false);
    cable_plug(start, thickness * 0.85, base);
    cable_plug(end, thickness * 0.85, base);
    return (tRectangle){{
                            0.0, 0.0
                        }, {
                            0.0, 0.0
                        }
    };
}

// Draw the power button symbol
// A button's black edge, drawn AFTER global scaling so it stays one line thick at every zoom.
static void render_button_border(tRectangle rectangle, double lineWidth) {
    set_rgb_colour((tRgb)RGB_BLACK);
    internal_render_rectangle((tRectangle){{rectangle.coord.x, rectangle.coord.y + rectangle.size.h - lineWidth}, {rectangle.size.w, lineWidth}}); // Bottom
    internal_render_rectangle((tRectangle){{rectangle.coord.x, rectangle.coord.y}, {lineWidth, rectangle.size.h}});                                // Left
    internal_render_rectangle((tRectangle){{rectangle.coord.x, rectangle.coord.y}, {rectangle.size.w, lineWidth}});                                // Top
    internal_render_rectangle((tRectangle){{rectangle.coord.x + rectangle.size.w - lineWidth, rectangle.coord.y}, {lineWidth, rectangle.size.h}}); // Right
}

static bool gButtonPressed;    // notes §38: the next button drawn is held down
static void render_button_shaded(tRectangle rectangle, tRgb topColour, tRgb bottomColour, bool pressed);

static bool sTextCentred = false;     // notes §50

void set_widget_text_centred(bool centred) {
    sTextCentred = centred;
}

bool widget_text_centred(void) {
    return sTextCentred;
}

tRectangle draw_power_button(tArea area, tRectangle rectangle, bool active) {
    tRectangle retRectangle = {0};

    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    retRectangle  = rectangle;

    rectangle     = global_scale_rectangle(rectangle);

    tRgb       fill         = active ? gTheme.greenOn : gTheme.backgroundGrey; // green when on, grey when off
    bool       shaded       = (dial_style() == eDialStyleShaded);

    if (shaded) {
        render_button_shaded(rectangle, fill, fill, gButtonPressed);   // notes §41: raised, green when on; down while held
        gButtonPressed = false;
    } else {
        set_rgb_colour(fill);
        internal_render_rectangle(rectangle);
    }
    set_rgb_colour((tRgb)RGB_BLACK);
    tCoord     circleCentre = {rectangle.coord.x + (rectangle.size.w / 2.0), rectangle.coord.y + (rectangle.size.h / 2.0)};
    double     circleRadius = (rectangle.size.h / 2.0);
    circleRadius *= 0.75;

    internal_render_circle_line_part_angle(circleCentre, circleRadius, 30.0, 330.0, rectangle.size.w * 0.1, 10);
    internal_render_line((tCoord){circleCentre.x, rectangle.coord.y + (rectangle.size.h * 0.05)}, (tCoord){circleCentre.x, rectangle.coord.y + (rectangle.size.h * 0.05) + (rectangle.size.h * 0.5)}, rectangle.size.w * 0.1);

    if (!shaded) {
        render_button_border(rectangle, 1.0);   // edged like the text buttons (CT)
    }
    return retRectangle;
}

// notes §25
tRectangle draw_button_bounds(tRectangle rectangle) {
    rectangle.size.w += (2 * DRAW_BUTTON_MARGIN);
    rectangle.size.h += (2 * DRAW_BUTTON_MARGIN);
    return rectangle;
}

// Exact comparison is right here rather than an epsilon: both sides originate as the same RGB_*
// macro, so "the caller passed one colour twice" is the only thing this needs to detect.
static bool rgb_same(tRgb a, tRgb b) {
    return (a.red == b.red) && (a.green == b.green) && (a.blue == b.blue);
}

static tRgba rgb_toward(tRgb colour, double target, double amount) {    // target 1 lightens, 0 darkens
    return (tRgba){
        colour.red + ((target - colour.red) * amount), colour.green + ((target - colour.green) * amount),
        colour.blue + ((target - colour.blue) * amount), 1.0
    };
}

void draw_button_next_pressed(void) {
    gButtonPressed = true;
}

// notes §37: a rounded rectangle's outline, inset by `inset`, as points round from the top left
#define ROUND_STEPS    (5)

static int rounded_outline(tRectangle r, double radius, double inset, float * xs, float * ys) {
    static const double cx[4] = {1.0, 0.0, 0.0, 1.0};   // which corner: top right, top left, bottom left, bottom right
    static const double cy[4] = {0.0, 0.0, 1.0, 1.0};
    double              rad   = fmax(0.0, radius - inset);
    int                 n     = 0;

    for (int corner = 0; corner < 4; corner++) {
        double centreX = r.coord.x + inset + rad + (cx[corner] * (r.size.w - (2.0 * (inset + rad))));
        double centreY = r.coord.y + inset + rad + (cy[corner] * (r.size.h - (2.0 * (inset + rad))));

        for (int step = 0; step <= ROUND_STEPS; step++) {
            double angle = (M_PI / 2.0) * (corner + ((double)step / ROUND_STEPS));   // 0 = right, screen y down

            xs[n] = (float)(centreX + (cos(angle) * rad));
            ys[n] = (float)(centreY - (sin(angle) * rad));
            n++;
        }
    }

    return n;
}

static tRgba rgba_at(tRectangle r, float y, tRgba top, tRgba bottom) {
    double t = (r.size.h > 0.0) ? fmin(1.0, fmax(0.0, (y - r.coord.y) / r.size.h)) : 0.0;

    return (tRgba){
        top.red + ((bottom.red - top.red) * t), top.green + ((bottom.green - top.green) * t),
        top.blue + ((bottom.blue - top.blue) * t), top.alpha + ((bottom.alpha - top.alpha) * t)
    };
}

// the part of a rounded rectangle between heights y0 and y1, shading from `top` at y0 to `bottom` at y1
static void render_rounded_band(tRectangle r, double radius, double y0, double y1, tRgba top, tRgba bottom) {
    float      xs[4 * (ROUND_STEPS + 1)], ys[4 * (ROUND_STEPS + 1)];
    float      cx[(4 * (ROUND_STEPS + 1)) + 4], cy[(4 * (ROUND_STEPS + 1)) + 4];
    int        n     = rounded_outline(r, radius, 0.0, xs, ys);
    int        m     = 0;
    tRectangle shade = {{r.coord.x, y0}, {r.size.w, y1 - y0}};

    for (int i = 0; i < n; i++) {               // keep the outline between y0 and y1, cutting it where it crosses them
        int   j       = (i + 1) % n;
        float edge[2] = {(float)y0, (float)y1}; // notes §49: compared as floats, as the outline is

        if ((ys[i] >= edge[0]) && (ys[i] <= edge[1])) {
            cx[m] = xs[i];
            cy[m] = ys[i];
            m++;
        }

        for (int k = 0; k < 2; k++) {
            if (((ys[i] < edge[k]) && (ys[j] > edge[k])) || ((ys[i] > edge[k]) && (ys[j] < edge[k]))) {
                float t = (edge[k] - ys[i]) / (ys[j] - ys[i]);

                cx[m] = xs[i] + (t * (xs[j] - xs[i]));
                cy[m] = edge[k];
                m++;
            }
        }
    }

    if (m < 3) {
        return;
    }
    batch_untextured();

    for (int i = 1; (i + 1) < m; i++) {   // the clipped outline is convex: a fan from its first point
        batch_push(cx[0], cy[0], 0.0f, 0.0f, rgba_at(shade, cy[0], top, bottom));
        batch_push(cx[i], cy[i], 0.0f, 0.0f, rgba_at(shade, cy[i], top, bottom));
        batch_push(cx[i + 1], cy[i + 1], 0.0f, 0.0f, rgba_at(shade, cy[i + 1], top, bottom));
    }
}

static void render_rounded_gradient(tRectangle r, double radius, tRgba top, tRgba bottom) {
    render_rounded_band(r, radius, r.coord.y, r.coord.y + r.size.h, top, bottom);
}

// the band between a rounded rectangle's edge and `width` inside it, shading from `top` to `bottom`
static void render_rounded_ring(tRectangle r, double radius, double width, tRgba top, tRgba bottom) {
    float ox[4 * (ROUND_STEPS + 1)], oy[4 * (ROUND_STEPS + 1)], ix[4 * (ROUND_STEPS + 1)], iy[4 * (ROUND_STEPS + 1)];
    int   n = rounded_outline(r, radius, 0.0, ox, oy);

    rounded_outline(r, radius, width, ix, iy);
    batch_untextured();

    for (int i = 0; i < n; i++) {
        int   j = (i + 1) % n;
        tRgba oi = rgba_at(r, oy[i], top, bottom), oj = rgba_at(r, oy[j], top, bottom);
        tRgba ii = rgba_at(r, iy[i], top, bottom), ij = rgba_at(r, iy[j], top, bottom);

        batch_push(ox[i], oy[i], 0.0f, 0.0f, oi);
        batch_push(ox[j], oy[j], 0.0f, 0.0f, oj);
        batch_push(ix[j], iy[j], 0.0f, 0.0f, ij);
        batch_push(ox[i], oy[i], 0.0f, 0.0f, oi);
        batch_push(ix[j], iy[j], 0.0f, 0.0f, ij);
        batch_push(ix[i], iy[i], 0.0f, 0.0f, ii);
    }
}

// notes §37, §38: the Shaded button, in framebuffer pixels - rounded, raised, or pressed in while held
static void render_button_shaded(tRectangle rectangle, tRgb topColour, tRgb bottomColour, bool pressed) {
    double     pixel  = fmax(1.0, round(global_scale(1.0)));
    double     radius = fmin(global_scale(BUTTON_CORNER_RADIUS), fmin(rectangle.size.w, rectangle.size.h) / 4.0);
    double     half   = rectangle.size.h / 2.0;
    tRectangle top    = {rectangle.coord, {rectangle.size.w, half}};
    tRectangle bottom = {{rectangle.coord.x, rectangle.coord.y + half}, {rectangle.size.w, rectangle.size.h - half}};
    double     lit    = pressed ? 0.0 : 0.22;   // the face lightens at the top when raised...
    double     dark   = pressed ? 0.22 : 0.18;  // ...and darkens at the bottom, or at the top when pressed in

    if (!pressed) {   // the shadow it casts, down and right, from the knobs' light
        tRectangle shadow = {{rectangle.coord.x + pixel, rectangle.coord.y + pixel}, rectangle.size};

        render_rounded_gradient(shadow, radius, (tRgba){0.0, 0.0, 0.0, 0.25}, (tRgba){0.0, 0.0, 0.0, 0.40});
    }

    if (rgb_same(topColour, bottomColour)) {
        render_rounded_gradient(rectangle, radius, pressed ? rgb_toward(topColour, 0.0, dark) : rgb_toward(topColour, 1.0, lit),
                                pressed ? rgb_toward(topColour, 1.0, 0.06) : rgb_toward(topColour, 0.0, dark));
    } else {   // a split button: each half shaded the same way, so the seam stays
        double seam = top.coord.y + top.size.h;

        render_rounded_band(rectangle, radius, top.coord.y, seam, pressed ? rgb_toward(topColour, 0.0, dark) : rgb_toward(topColour, 1.0, lit),
                            pressed ? rgb_toward(topColour, 0.0, 0.04) : rgb_toward(topColour, 0.0, 0.04));
        render_rounded_band(rectangle, radius, seam, bottom.coord.y + bottom.size.h,
                            pressed ? rgb_toward(bottomColour, 0.0, 0.04) : rgb_toward(bottomColour, 1.0, 0.04),
                            pressed ? rgb_toward(bottomColour, 1.0, 0.06) : rgb_toward(bottomColour, 0.0, dark));
    }

    if (pressed) {   // in shadow under the top edge
        render_rounded_ring(rectangle, radius, 2.0 * pixel, (tRgba){0.0, 0.0, 0.0, 0.35}, (tRgba){0.0, 0.0, 0.0, 0.0});
    } else {         // lit along the top edge, shaded along the bottom
        render_rounded_ring(rectangle, radius, 2.0 * pixel, (tRgba){1.0, 1.0, 1.0, 0.50}, (tRgba){0.0, 0.0, 0.0, 0.25});
    }
    render_rounded_ring(rectangle, radius, 1.0, (tRgba){0.10, 0.10, 0.10, 1.0}, (tRgba){0.10, 0.10, 0.10, 1.0});   // the edge
}

// notes §39: a rounded outline's edge band, lit where it faces the light (upper left) and shaded where it faces away
static void render_rounded_ring_lit(tRectangle r, double radius, double width, tRgba lit, tRgba shaded) {
    static const double cxs[4] = {1.0, 0.0, 0.0, 1.0};
    static const double cys[4] = {0.0, 0.0, 1.0, 1.0};
    const double        lx = -0.6, ly = -0.8;       // towards the light, screen y down
    float               ox[4 * (ROUND_STEPS + 1)], oy[4 * (ROUND_STEPS + 1)], ix[4 * (ROUND_STEPS + 1)], iy[4 * (ROUND_STEPS + 1)];
    tRgba               c[4 * (ROUND_STEPS + 1)];
    int                 n      = 0;

    for (int corner = 0; corner < 4; corner++) {
        double rad = fmax(0.0, radius);
        double ccx = r.coord.x + rad + (cxs[corner] * (r.size.w - (2.0 * rad)));
        double ccy = r.coord.y + rad + (cys[corner] * (r.size.h - (2.0 * rad)));

        for (int step = 0; step <= ROUND_STEPS; step++) {
            double angle = (M_PI / 2.0) * (corner + ((double)step / ROUND_STEPS));
            double nx = cos(angle), ny = -sin(angle);
            double d     = (nx * lx) + (ny * ly);
            tRgba  col   = (d >= 0.0) ? lit : shaded;

            col.alpha *= fabs(d);
            ox[n]      = (float)(ccx + (nx * rad));
            oy[n]      = (float)(ccy + (ny * rad));
            ix[n]      = (float)(ccx + (nx * fmax(0.0, rad - width)) - ((rad < width) ? nx * (width - rad) : 0.0));
            iy[n]      = (float)(ccy + (ny * fmax(0.0, rad - width)) - ((rad < width) ? ny * (width - rad) : 0.0));
            c[n++]     = col;
        }
    }

    batch_untextured();

    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;

        batch_push(ox[i], oy[i], 0.0f, 0.0f, c[i]);
        batch_push(ox[j], oy[j], 0.0f, 0.0f, c[j]);
        batch_push(ix[j], iy[j], 0.0f, 0.0f, c[j]);
        batch_push(ox[i], oy[i], 0.0f, 0.0f, c[i]);
        batch_push(ix[j], iy[j], 0.0f, 0.0f, c[j]);
        batch_push(ix[i], iy[i], 0.0f, 0.0f, c[i]);
    }
}

// a module face or panel in the Shaded look (notes §39); returns what render_rectangle_with_border() returns
static tRectangle render_panel_shaded_as(tArea area, tRectangle rectangle, tRgb colour, bool rounded) {
    double     radius       = rounded ? PANEL_CORNER_RADIUS : 0.0;

    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
        radius    = scale(radius);
    }
    tRectangle retRectangle = rectangle;
    double     pixel        = fmax(1.0, round(global_scale(1.0)));

    rectangle = global_scale_rectangle(rectangle);
    radius    = fmin(global_scale(radius), fmin(rectangle.size.w, rectangle.size.h) / 4.0);

    if (rounded) {   // its shadow, down and right
        render_rounded_gradient((tRectangle){{rectangle.coord.x + pixel, rectangle.coord.y + pixel}, rectangle.size}, radius,
                                (tRgba){0.0, 0.0, 0.0, 0.20}, (tRgba){0.0, 0.0, 0.0, 0.30});
    }
    render_rounded_gradient(rectangle, radius, rgb_toward(colour, 1.0, 0.10), rgb_toward(colour, 0.0, 0.08));
    render_rounded_ring_lit(rectangle, radius, 2.0 * pixel, (tRgba){1.0, 1.0, 1.0, 0.55}, (tRgba){0.0, 0.0, 0.0, 0.35});
    tRgba      edge         = rgb_toward(colour, 0.0, 0.70);

    render_rounded_ring(rectangle, radius, pixel, edge, edge);
    return retRectangle;
}

tRectangle render_panel_shaded(tArea area, tRectangle rectangle, tRgb colour) {
    return render_panel_shaded_as(area, rectangle, colour, true);
}

// notes §42: a bar across the window - square, casting no shadow
tRectangle render_bar_shaded(tArea area, tRectangle rectangle, tRgb colour) {
    return render_panel_shaded_as(area, rectangle, colour, false);
}

// a rounded fill over a Shaded panel, as render_rectangle() fills over a Classic one
void render_panel_overlay(tArea area, tRectangle rectangle, tRgba colour) {
    double radius = PANEL_CORNER_RADIUS;

    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
        radius    = scale(radius);
    }
    rectangle = global_scale_rectangle(rectangle);
    radius    = fmin(global_scale(radius), fmin(rectangle.size.w, rectangle.size.h) / 4.0);
    render_rounded_gradient(rectangle, radius, colour, colour);
}

// notes §40: a disc, or the ring between two radii, shading from `top` to `bottom`
#define JACK_STEPS    (28)

static void render_disc_shaded(tCoord c, double inner, double outer, tRgba top, tRgba bottom) {
    tRectangle box = {{c.x - outer, c.y - outer}, {2.0 * outer, 2.0 * outer}};

    batch_untextured();

    for (int i = 0; i < JACK_STEPS; i++) {
        double a0 = (2.0 * M_PI * i) / JACK_STEPS, a1 = (2.0 * M_PI * (i + 1)) / JACK_STEPS;
        float  ox0 = (float)(c.x + (cos(a0) * outer)), oy0 = (float)(c.y + (sin(a0) * outer));
        float  ox1 = (float)(c.x + (cos(a1) * outer)), oy1 = (float)(c.y + (sin(a1) * outer));
        float  ix0 = (float)(c.x + (cos(a0) * inner)), iy0 = (float)(c.y + (sin(a0) * inner));
        float  ix1 = (float)(c.x + (cos(a1) * inner)), iy1 = (float)(c.y + (sin(a1) * inner));

        batch_push(ox0, oy0, 0.0f, 0.0f, rgba_at(box, oy0, top, bottom));
        batch_push(ox1, oy1, 0.0f, 0.0f, rgba_at(box, oy1, top, bottom));
        batch_push(ix1, iy1, 0.0f, 0.0f, rgba_at(box, iy1, top, bottom));

        if (inner > 0.0) {
            batch_push(ox0, oy0, 0.0f, 0.0f, rgba_at(box, oy0, top, bottom));
            batch_push(ix1, iy1, 0.0f, 0.0f, rgba_at(box, iy1, top, bottom));
            batch_push(ix0, iy0, 0.0f, 0.0f, rgba_at(box, iy0, top, bottom));
        }
    }
}

// a socket in the Shaded look (notes §40): a round bezel (an input) or a rounded square (an output) with a hole in it;
// returns the rectangle Classic's circle or square returns
tRectangle render_jack_shaded(tArea area, tRectangle rectangle, bool isRound, tRgb colour) {
    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    tRectangle retRectangle = rectangle;
    double     pixel        = fmax(1.0, round(global_scale(1.0)));

    rectangle = global_scale_rectangle(rectangle);
    tCoord     c            = {rectangle.coord.x + (rectangle.size.w / 2.0), rectangle.coord.y + (rectangle.size.h / 2.0)};
    double     r            = rectangle.size.w / 2.0;
    tRgba      lit = rgb_toward(colour, 1.0, 0.35), dark = rgb_toward(colour, 0.0, 0.30), edge = rgb_toward(colour, 0.0, 0.75);

    if (isRound) {
        render_disc_shaded((tCoord){c.x + pixel, c.y + pixel}, 0.0, r, (tRgba){0.0, 0.0, 0.0, 0.25}, (tRgba){0.0, 0.0, 0.0, 0.35});
        render_disc_shaded(c, 0.0, r, lit, dark);
        render_disc_shaded(c, fmax(0.0, r - pixel), r, edge, edge);
    } else {
        double radius = rectangle.size.w * 0.2;

        render_rounded_gradient((tRectangle){{rectangle.coord.x + pixel, rectangle.coord.y + pixel}, rectangle.size}, radius,
                                (tRgba){0.0, 0.0, 0.0, 0.25}, (tRgba){0.0, 0.0, 0.0, 0.35});
        render_rounded_gradient(rectangle, radius, lit, dark);
        render_rounded_ring_lit(rectangle, radius, pixel, (tRgba){1.0, 1.0, 1.0, 0.45}, (tRgba){0.0, 0.0, 0.0, 0.25});
        render_rounded_ring(rectangle, radius, pixel, edge, edge);
    }
    double     hole         = r / 2.0;

    render_disc_shaded(c, 0.0, hole, (tRgba){0.02, 0.02, 0.02, 1.0}, (tRgba){0.22, 0.22, 0.22, 1.0});      // in shadow at the top
    render_disc_shaded(c, hole, hole + pixel, (tRgba){0.0, 0.0, 0.0, 0.55}, (tRgba){1.0, 1.0, 1.0, 0.45}); // the lip, lit below
    return retRectangle;
}

// notes §48: a button with no label, filling `rectangle` exactly - shaded and rounded in the Shaded look, flat and
// edged in Classic; drawn pressed when draw_button_next_pressed() was called just before
tRectangle draw_button_face(tArea area, tRectangle rectangle, tRgb colour) {
    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    tRectangle retRectangle = rectangle;

    rectangle      = global_scale_rectangle(rectangle);

    if (dial_style() == eDialStyleShaded) {
        render_button_shaded(rectangle, colour, colour, gButtonPressed);
    } else {
        set_rgb_colour(gButtonPressed ? (tRgb)RGB_GREY_7 : colour);
        internal_render_rectangle(rectangle);
        render_button_border(rectangle, 1.0);
    }
    gButtonPressed = false;
    return retRectangle;
}

static double sGrowMinWidth = 0.0;
static double sGrowBy       = 0.0;

void grow_next_button(double minWidth, double by) {
    sGrowMinWidth = minWidth;
    sGrowBy       = by;
}

tRectangle draw_button_split(tArea area, tRectangle rectangle, const char * text, tRgb topColour, tRgb bottomColour) {
    tRectangle retRectangle    = {0};
    double     borderLineWidth = 1.0;
    double     margin          = DRAW_BUTTON_MARGIN;
    tRectangle textRectangle   = rectangle;

    rectangle.size.w       = rectangle.size.w + (2 * margin);
    rectangle.size.h       = rectangle.size.h + (2 * margin);
    textRectangle.coord.x += margin;
    textRectangle.coord.y += margin;

    if (sGrowBy > 0.0) {   // the face only: the text keeps its size and place
        double growX = fmax(sGrowBy, (sGrowMinWidth - rectangle.size.w) / 2.0);

        rectangle.coord.x -= growX;
        rectangle.size.w  += 2.0 * growX;
        rectangle.coord.y -= sGrowBy;
        rectangle.size.h  += 2.0 * sGrowBy;
        sGrowBy            = 0.0;
    }

    if (sTextCentred && (area == moduleArea) && (text != NULL)) {
        textRectangle.coord.x += fmax(0.0, (textRectangle.size.w - get_text_width(text, textRectangle.size.h, eNoCache)) / 2.0);
    }

    if (area == moduleArea) {
        rectangle     = scale_scroll_adjust_rectangle(rectangle);
        textRectangle = scale_scroll_adjust_rectangle(textRectangle);
    }
    retRectangle           = rectangle;

    rectangle              = global_scale_rectangle(rectangle);
    textRectangle          = global_scale_rectangle(textRectangle);

    //if (isPressed == true) {
    //    set_rgb_colour((tRgb)RGB_GREY_7);
    //}
    bool pressed = gButtonPressed;

    gButtonPressed         = false;

    if (gDialStyle == eDialStyleShaded) {
        render_button_shaded(rectangle, topColour, bottomColour, pressed);

        if (pressed) {   // notes §38: the label goes in with the face
            textRectangle.coord.y += fmax(1.0, round(global_scale(1.0)));
        }
        set_rgb_colour(contrasting_text_colour(topColour));
        internal_render_text(textRectangle, text);
        return retRectangle;
    }
    set_rgb_colour(topColour);
    internal_render_rectangle(rectangle);

    // The whole face is painted in the top colour first and the lower half painted over it, rather
    // than two half-height fills: at these sizes a button is only a dozen-odd pixels tall, and two
    // independently rounded rectangles can leave a background-coloured hairline along the seam.
    if (!rgb_same(topColour, bottomColour)) {
        double     halfHeight = rectangle.size.h / 2.0;
        tRectangle bottomHalf = {{
                                     rectangle.coord.x, rectangle.coord.y + halfHeight
                                 },{
                                     rectangle.size.w, rectangle.size.h - halfHeight
                                 }};

        set_rgb_colour(bottomColour);
        internal_render_rectangle(bottomHalf);
    }
    render_button_border(rectangle, borderLineWidth);

    // Contrast is taken from the TOP colour. The glyph crosses the seam, so no single choice is
    // ideal, but the two colours a split button is ever given are both light enough to want the same
    // black text — and if that ever stops being true, the top half is where the label's mass sits.
    set_rgb_colour(contrasting_text_colour(topColour));
    internal_render_text(textRectangle, text);

    return retRectangle;
}

tRectangle draw_button(tArea area, tRectangle rectangle, const char * text, tRgb backgroundColour) {
    return draw_button_split(area, rectangle, text, backgroundColour, backgroundColour);
}

// a rectangle whose four corners take their own colours (top left, top right, bottom right, bottom left)
static void render_quad_shaded(tRectangle r, tRgba tl, tRgba tr, tRgba br, tRgba bl) {
    float x0 = (float)r.coord.x, y0 = (float)r.coord.y, x1 = (float)(r.coord.x + r.size.w), y1 = (float)(r.coord.y + r.size.h);

    batch_untextured();
    batch_push(x0, y0, 0.0f, 0.0f, tl);
    batch_push(x1, y0, 0.0f, 0.0f, tr);
    batch_push(x1, y1, 0.0f, 0.0f, br);
    batch_push(x0, y0, 0.0f, 0.0f, tl);
    batch_push(x1, y1, 0.0f, 0.0f, br);
    batch_push(x0, y1, 0.0f, 0.0f, bl);
}

// notes §44: an LED in the Shaded look - a small domed lens, lit or dark, with a glow round it when `glow`
tRectangle render_led_shaded(tArea area, tRectangle rectangle, tRgb colour, bool glow) {
    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    tRectangle retRectangle = rectangle;
    double     pixel        = fmax(1.0, round(global_scale(1.0)));

    rectangle = global_scale_rectangle(rectangle);
    double     side         = fmin(rectangle.size.w, rectangle.size.h);
    double     radius       = side * 0.25;

    if (glow) {
        tCoord c = {rectangle.coord.x + (rectangle.size.w / 2.0), rectangle.coord.y + (rectangle.size.h / 2.0)};
        tRgba  g = {colour.red, colour.green, colour.blue, 0.0};

        for (int k = 3; k >= 1; k--) {   // three soft discs, the widest faintest
            g.alpha = 0.10;
            render_disc_shaded(c, 0.0, (side * 0.5) + (k * side * 0.18), g, g);
        }
    }
    render_rounded_gradient(rectangle, radius, rgb_toward(colour, 1.0, glow ? 0.45 : 0.18), rgb_toward(colour, 0.0, glow ? 0.10 : 0.35));
    render_rounded_ring(rectangle, radius, pixel, (tRgba){0.0, 0.0, 0.0, 0.85}, (tRgba){0.0, 0.0, 0.0, 0.60});

    tRectangle shine        = {{rectangle.coord.x + (rectangle.size.w * 0.2), rectangle.coord.y + (rectangle.size.h * 0.12)},
                               {rectangle.size.w * 0.6,                       rectangle.size.h * 0.35                      }};

    render_rounded_gradient(shine, shine.size.h / 2.0, (tRgba){1.0, 1.0, 1.0, glow ? 0.60 : 0.30}, (tRgba){1.0, 1.0, 1.0, 0.0});
    return retRectangle;
}

// notes §45: the Shaded slider - a recessed track and a lit bar
static void render_slider_shaded(tRectangle r, double fillY, double fillHeight, double morphLo, double morphHi, bool morph, tRgb colour) {
    double pixel  = fmax(1.0, round(global_scale(1.0)));
    double radius = fmin(r.size.w / 3.0, global_scale(3.0));
    tRgb   bar    = morph ? gTheme.orange2 : colour;

    render_rounded_gradient(r, radius, (tRgba){0.10, 0.10, 0.10, 1.0}, (tRgba){0.24, 0.24, 0.24, 1.0});   // the hollow
    render_rounded_ring(r, radius, 2.0 * pixel, (tRgba){0.0, 0.0, 0.0, 0.55}, (tRgba){0.0, 0.0, 0.0, 0.0});

    if (fillHeight > 0.0) {
        tRectangle f = {{r.coord.x + pixel, fillY}, {r.size.w - (2.0 * pixel), fillHeight - pixel}};
        tRgba      l = rgb_toward(bar, 1.0, 0.30), m = rgb_toward(bar, 1.0, 0.05), d = rgb_toward(bar, 0.0, 0.40);
        tRectangle left = f, right = f;

        left.size.w   = f.size.w * 0.35;
        right.coord.x = f.coord.x + left.size.w;
        right.size.w  = f.size.w - left.size.w;
        render_quad_shaded(left, l, m, m, l);   // round across, lit from the left
        render_quad_shaded(right, m, d, d, m);
        render_quad_shaded((tRectangle){{f.coord.x, f.coord.y}, {f.size.w, pixel}},
                           (tRgba){1.0, 1.0, 1.0, 0.6}, (tRgba){1.0, 1.0, 1.0, 0.3}, (tRgba){1.0, 1.0, 1.0, 0.3}, (tRgba){1.0, 1.0, 1.0, 0.6});
    }

    if (morph && (morphHi > morphLo)) {
        tRgba o = {gTheme.orange1.red, gTheme.orange1.green, gTheme.orange1.blue, 0.85};

        render_quad_shaded((tRectangle){{r.coord.x + pixel, morphLo}, {r.size.w - (2.0 * pixel), morphHi - morphLo}}, o, o, o, o);
    }
    render_rounded_ring(r, radius, pixel, (tRgba){0.05, 0.05, 0.05, 1.0}, (tRgba){0.05, 0.05, 0.05, 1.0});
}

// notes §46: a graph's screen in the Shaded look - set into the face, with a faint grid and a glassy sheen
tRectangle render_screen_shaded(tArea area, tRectangle rectangle) {
    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    tRectangle retRectangle = rectangle;
    double     pixel        = fmax(1.0, round(global_scale(1.0)));

    rectangle = global_scale_rectangle(rectangle);
    double     radius       = fmin(global_scale(3.0), fmin(rectangle.size.w, rectangle.size.h) / 6.0);
    tRgba      grid         = {0.32, 0.32, 0.32, 0.45};

    render_rounded_ring((tRectangle){{rectangle.coord.x - pixel, rectangle.coord.y - pixel}, {rectangle.size.w + (2.0 * pixel), rectangle.size.h + (2.0 * pixel)}},
                        radius + pixel, pixel, (tRgba){0.0, 0.0, 0.0, 0.35}, (tRgba){1.0, 1.0, 1.0, 0.45});   // the face's lip round the hole
    render_rounded_gradient(rectangle, radius, (tRgba){0.11, 0.11, 0.12, 1.0}, (tRgba){0.20, 0.20, 0.21, 1.0});

    for (int k = 1; k < 4; k++) {
        double x = rectangle.coord.x + ((rectangle.size.w * k) / 4.0), y = rectangle.coord.y + ((rectangle.size.h * k) / 4.0);

        render_quad_shaded((tRectangle){{x, rectangle.coord.y + pixel}, {pixel, rectangle.size.h - (2.0 * pixel)}}, grid, grid, grid, grid);
        render_quad_shaded((tRectangle){{rectangle.coord.x + pixel, y}, {rectangle.size.w - (2.0 * pixel), pixel}}, grid, grid, grid, grid);
    }

    render_rounded_ring(rectangle, radius, 3.0 * pixel, (tRgba){0.0, 0.0, 0.0, 0.50}, (tRgba){0.0, 0.0, 0.0, 0.0}); // in shadow under the top edge
    render_rounded_band(rectangle, radius, rectangle.coord.y, rectangle.coord.y + (rectangle.size.h * 0.45),
                        (tRgba){1.0, 1.0, 1.0, 0.07}, (tRgba){1.0, 1.0, 1.0, 0.0});                                 // the glass
    render_rounded_ring(rectangle, radius, pixel, (tRgba){0.03, 0.03, 0.03, 1.0}, (tRgba){0.03, 0.03, 0.03, 1.0});
    return retRectangle;
}

tRectangle draw_slider(tArea area, tRectangle rectangle, uint32_t value, uint32_t range, uint32_t morphRange, tRgb colour) {
    tRectangle retRectangle    = {0};
    double     borderLineWidth = 1.0;
    double     trackH          = 0.0;
    double     fillHeight      = 0.0;
    double     fillY           = 0.0;
    tRectangle line            = {0};

    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    retRectangle = rectangle;
    rectangle    = global_scale_rectangle(rectangle);

    trackH       = rectangle.size.h;
    fillHeight   = (range > 1) ? ((double)value / (double)(range - 1)) * trackH : 0.0;
    fillY        = rectangle.coord.y + trackH - fillHeight;

    if (dial_style() == eDialStyleShaded) {
        double morphLo = 0.0, morphHi = 0.0;

        if ((morphRange != 0) && (range > 1)) {
            int32_t signedMorphRange = (morphRange < 128) ? (int32_t)morphRange : (int32_t)morphRange - 256;
            int32_t morphPos         = (int32_t)value + signedMorphRange;
            double  morphY;

            morphPos = (morphPos < 0) ? 0 : ((morphPos > (int32_t)(range - 1)) ? (int32_t)(range - 1) : morphPos);
            morphY   = rectangle.coord.y + trackH - (((double)morphPos / (double)(range - 1)) * trackH);
            morphLo  = fmin(fillY, morphY);
            morphHi  = fmax(fillY, morphY);
        }
        render_slider_shaded(rectangle, fillY, fillHeight, morphLo, morphHi, morphRange != 0, colour);
        return retRectangle;
    }
    set_rgb_colour(gTheme.backgroundGrey);
    internal_render_rectangle(rectangle);

    if (morphRange == 0) {
        set_rgb_colour(colour);
    } else {
        set_rgb_colour(gTheme.orange2);
    }

    if (fillHeight > 0.0) {
        internal_render_rectangle((tRectangle){{rectangle.coord.x, fillY}, {rectangle.size.w, fillHeight}});
    }

    if (morphRange != 0) {
        int32_t signedMorphRange = (morphRange < 128) ? (int32_t)morphRange : (int32_t)morphRange - 256;
        int32_t morphPos         = (int32_t)value + signedMorphRange;

        if (morphPos < 0) {
            morphPos = 0;
        } else if (morphPos > (int32_t)(range - 1)) {
            morphPos = (int32_t)(range - 1);
        }
        double  morphHeight      = ((double)morphPos / (double)(range - 1)) * trackH;
        double  morphY           = rectangle.coord.y + trackH - morphHeight;
        double  loY              = (fillY < morphY) ? fillY : morphY;
        double  hiY              = (fillY > morphY) ? fillY : morphY;

        set_rgb_colour(gTheme.orange1);
        internal_render_rectangle((tRectangle){{rectangle.coord.x, loY}, {rectangle.size.w, hiY - loY}});
    }

    if (fillHeight > 0.0) {
        set_rgb_colour((tRgb)RGB_BLACK);
        internal_render_rectangle((tRectangle){{rectangle.coord.x, fillY}, {rectangle.size.w, borderLineWidth}});
    }
    line = (tRectangle){{
                            rectangle.coord.x, rectangle.coord.y + trackH - borderLineWidth
                        }, {
                            rectangle.size.w, borderLineWidth
                        }
    };
    internal_render_rectangle(line); // Bottom
    line = (tRectangle){{
                            rectangle.coord.x, rectangle.coord.y
                        }, {
                            borderLineWidth, trackH
                        }
    };
    internal_render_rectangle(line); // Left
    line = (tRectangle){{
                            rectangle.coord.x, rectangle.coord.y
                        }, {
                            rectangle.size.w, borderLineWidth
                        }
    };
    internal_render_rectangle(line); // Top
    line = (tRectangle){{
                            rectangle.coord.x + rectangle.size.w - borderLineWidth, rectangle.coord.y
                        }, {
                            borderLineWidth, trackH
                        }
    };
    internal_render_rectangle(line); // Right

    return retRectangle;
}

tRectangle render_text(tArea area, tRectangle rectangle, const char * text) {
    tRectangle retRectangle = {0};

    if (area == moduleArea) {
        rectangle = scale_scroll_adjust_rectangle(rectangle);
    }
    retRectangle = rectangle;

    rectangle    = global_scale_rectangle(rectangle);

    internal_render_text(rectangle, text);

    return retRectangle;
}

// One rasterized glyph, held between the FreeType pass and the atlas upload.
typedef struct {
    unsigned char * alpha;      // 8-bit coverage, width * height, NULL for a blank glyph (e.g. space)
    int             width;
    int             height;
    int             atlasX;     // placement, filled in by layout_glyph_atlas()
    int             atlasY;
    double          advanceX;
    int             offsetX;
    int             offsetY;
    bool            valid;
} tGlyphRaster;

static void free_glyph_rasters(tGlyphRaster * raster) {
    for (int charCode = 0; charCode < MAX_GLYPH_CHAR; charCode++) {
        free(raster[charCode].alpha);
        raster[charCode].alpha = NULL;
    }
}

// Row-packs the rasterized glyphs, choosing the atlas that wastes the least memory. Both
// dimensions are powers of two (this is a legacy GL 2.1 context, so NPOT support isn't assumed).
// Returns false if the glyphs won't fit any supported atlas.
static bool layout_glyph_atlas(tGlyphRaster * raster, int * outWidth, int * outHeight) {
    const int padding    = GLYPH_ATLAS_PADDING;
    int       bestWidth  = 0;
    int       bestHeight = 0;

    for (int width = 512; width <= 8192; width *= 2) {
        int  x         = padding;
        int  y         = padding;
        int  rowHeight = 0;
        bool fits      = true;

        for (int charCode = 0; charCode < MAX_GLYPH_CHAR; charCode++) {
            if (!raster[charCode].valid || (raster[charCode].width == 0)) {
                continue;
            }

            if ((raster[charCode].width + (padding * 2)) > width) {
                fits = false;   // a single glyph is wider than this candidate atlas
                break;
            }

            if ((x + raster[charCode].width + padding) > width) {
                x         = padding;            // wrap to the next row
                y        += rowHeight + padding;
                rowHeight = 0;
            }
            raster[charCode].atlasX = x;
            raster[charCode].atlasY = y;
            x                      += raster[charCode].width + padding;

            if (raster[charCode].height > rowHeight) {
                rowHeight = raster[charCode].height;
            }
        }

        if (!fits) {
            continue;
        }
        int height = 1;

        while (height < (y + rowHeight + padding)) {
            height *= 2;
        }

        if (height > 8192) {
            continue;
        }

        if ((bestWidth == 0) || ((width * height) < (bestWidth * bestHeight))) {
            bestWidth  = width;
            bestHeight = height;
        }
    }

    if (bestWidth == 0) {
        return false;
    }
    // Re-run the packing for the chosen width, since the loop above left the placements
    // from whichever candidate it tried last.
    int x         = padding;
    int y         = padding;
    int rowHeight = 0;

    for (int charCode = 0; charCode < MAX_GLYPH_CHAR; charCode++) {
        if (!raster[charCode].valid || (raster[charCode].width == 0)) {
            continue;
        }

        if ((x + raster[charCode].width + padding) > bestWidth) {
            x         = padding;
            y        += rowHeight + padding;
            rowHeight = 0;
        }
        raster[charCode].atlasX = x;
        raster[charCode].atlasY = y;
        x                      += raster[charCode].width + padding;

        if (raster[charCode].height > rowHeight) {
            rowHeight = raster[charCode].height;
        }
    }

    *outWidth  = bestWidth;
    *outHeight = bestHeight;
    return true;
}

// Averages a glyph over one drawn pixel, with room round it, so a linear sample at any position is its true coverage.
static bool soften_glyph(tGlyphRaster * glyph, int across, int down) {
    int             padX   = (across > 1) ? across : 0;
    int             padY   = (down > 1) ? down : 0;
    int             width  = glyph->width + (2 * padX);
    int             height = glyph->height + (2 * padY);
    unsigned char * out    = (unsigned char *)malloc((size_t)width * (size_t)height);

    if (out == NULL) {
        return false;
    }

    // An even count of samples has no middle one: the two at the ends count half each.
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int sum = 0;

            for (int j = -(down / 2); j <= (down / 2); j++) {
                int row     = y - padY + j;
                int weightY = ((down > 1) && (abs(j) == (down / 2))) ? 1 : 2;

                if ((row < 0) || (row >= glyph->height)) {
                    continue;
                }

                for (int i = -(across / 2); i <= (across / 2); i++) {
                    int col     = x - padX + i;
                    int weightX = ((across > 1) && (abs(i) == (across / 2))) ? 1 : 2;

                    if ((col >= 0) && (col < glyph->width)) {
                        sum += weightX * weightY * glyph->alpha[(row * glyph->width) + col];
                    }
                }
            }

            out[(y * width) + x] = (unsigned char)((sum + (2 * across * down)) / (4 * across * down));
        }
    }

    free(glyph->alpha);
    glyph->alpha    = out;
    glyph->width    = width;
    glyph->height   = height;
    glyph->offsetX -= padX;
    glyph->offsetY += padY;
    return true;
}

// notes §26
static bool build_glyph_atlas(const char * fontPath, double fontSize, int across, int down, tSizedAtlas * outAtlas, tTextureFilter filter, GlyphInfo * outMetrics, double * outAscent, double * outDescent) {
    FT_Library   ftLibrary              = {0};
    FT_Face      face                   = {0};
    tGlyphRaster raster[MAX_GLYPH_CHAR] = {};
    double       maxAscent              = 0.0;
    double       maxDescent             = 0.0;

    if (fontPath == NULL) {
        return false;
    }

    if (FT_Init_FreeType(&ftLibrary)) {
        LOG_DEBUG("Failed to initialize FreeType.\n");
        return false;
    }

    if (FT_New_Face(ftLibrary, fontPath, 0, &face)) {
        LOG_DEBUG("Failed to load font: %s\n", fontPath);
        FT_Done_FreeType(ftLibrary);
        return false;
    }
    double       sizeUsed               = (across > 1) ? fontSize : floor(fontSize); // a glyph drawn 1:1 keeps a whole size

    if (FT_Set_Char_Size(face, (FT_F26Dot6)lround(sizeUsed * across * 64.0), (FT_F26Dot6)lround(sizeUsed * down * 64.0), 72, 72)) {
        LOG_DEBUG("Failed to set font size.\n");
        FT_Done_Face(face);
        FT_Done_FreeType(ftLibrary);
        return false;
    }

    for (int charCode = 32; charCode < MAX_GLYPH_CHAR; charCode++) {
        FT_UInt     glyphIndex   = FT_Get_Char_Index(face, charCode);

        if (glyphIndex == 0) {
            LOG_DEBUG("Glyph index not found for character %d %c\n", charCode, charCode);
            continue;
        }

        if (FT_Load_Glyph(face, glyphIndex, FT_LOAD_TARGET_LIGHT)) {
            LOG_DEBUG("Failed to load glyph for character %c\n", charCode);
            continue;
        }

        if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL)) {
            LOG_DEBUG("Failed to render glyph for character %c\n", charCode);
            continue;
        }
        // Track the highest ascent and lowest descent
        double      glyphAscent  = face->glyph->bitmap_top;

        if (glyphAscent < 0.0) {
            glyphAscent = 0.0;
        }

        if (glyphAscent > maxAscent) {
            maxAscent = glyphAscent;
        }
        double      glyphDescent = (double)face->glyph->bitmap.rows - (double)face->glyph->bitmap_top;

        if (glyphDescent < 0.0) {
            glyphDescent = 0.0;
        }

        if (glyphDescent > maxDescent) {
            maxDescent = glyphDescent;
        }
        FT_Bitmap * bitmap       = &face->glyph->bitmap;

        raster[charCode].valid    = true;
        raster[charCode].width    = (int)bitmap->width;
        raster[charCode].height   = (int)bitmap->rows;
        raster[charCode].offsetX  = face->glyph->bitmap_left;
        raster[charCode].offsetY  = face->glyph->bitmap_top;
        // The extra spacing is expressed in atlas pixels, so it has to scale with the
        // rasterization size — otherwise letter spacing would shift between sizes.
        raster[charCode].advanceX = ((double)face->glyph->advance.x / 64.0) + (fontSize / GLYPH_REFERENCE_PX);

        if ((bitmap->width > 0) && (bitmap->rows > 0)) {
            raster[charCode].alpha = (unsigned char *)malloc((size_t)bitmap->width * (size_t)bitmap->rows);

            if (raster[charCode].alpha == NULL) {
                LOG_ERROR("Out of memory rasterizing glyph %c\n", charCode);
                free_glyph_rasters(raster);
                FT_Done_Face(face);
                FT_Done_FreeType(ftLibrary);
                return false;
            }

            for (unsigned int row = 0; row < bitmap->rows; row++) {
                memcpy(&raster[charCode].alpha[row * bitmap->width], &bitmap->buffer[row * bitmap->pitch], bitmap->width);
            }

            if (((across > 1) || (down > 1)) && !soften_glyph(&raster[charCode], across, down)) {
                LOG_ERROR("Out of memory softening glyph %c\n", charCode);
                free_glyph_rasters(raster);
                FT_Done_Face(face);
                FT_Done_FreeType(ftLibrary);
                return false;
            }
        }
    }

    FT_Done_Face(face);
    FT_Done_FreeType(ftLibrary);

    if ((maxAscent + maxDescent) <= 0.0) {
        LOG_ERROR("Font %s produced no usable glyphs\n", fontPath);
        free_glyph_rasters(raster);
        return false;
    }

    if (outAscent != NULL) {
        *outAscent = maxAscent;
    }

    if (outDescent != NULL) {
        *outDescent = maxDescent;
    }

    if (outAtlas == NULL) {
        // Metrics-only build: fill the caller's metrics table straight from the rasters.
        for (int charCode = 0; charCode < MAX_GLYPH_CHAR; charCode++) {
            if (!raster[charCode].valid) {
                continue;
            }
            outMetrics[charCode].advance_x = raster[charCode].advanceX;
            outMetrics[charCode].width     = raster[charCode].width;
            outMetrics[charCode].height    = raster[charCode].height;
            outMetrics[charCode].offset_x  = raster[charCode].offsetX;
            outMetrics[charCode].offset_y  = raster[charCode].offsetY;
        }

        free_glyph_rasters(raster);
        return true;
    }
    int             newWidth    = 0;
    int             newHeight   = 0;

    if (!layout_glyph_atlas(raster, &newWidth, &newHeight)) {
        LOG_ERROR("Glyphs at %.0fpx do not fit a supported atlas\n", fontSize);
        free_glyph_rasters(raster);
        return false;
    }
    // Compose the whole atlas on the CPU and upload it in one go. Every texel is initialised
    // (white, fully transparent) so that bilinear filtering at glyph edges blends towards
    // transparent white rather than towards undefined texture memory.
    unsigned char * atlasBuffer = (unsigned char *)malloc((size_t)newWidth * (size_t)newHeight * 4);

    if (atlasBuffer == NULL) {
        LOG_ERROR("Out of memory allocating %dx%d glyph atlas\n", newWidth, newHeight);
        free_glyph_rasters(raster);
        return false;
    }
    memset(atlasBuffer, 0xFF, (size_t)newWidth * (size_t)newHeight * 4);

    for (size_t texel = 0; texel < ((size_t)newWidth * (size_t)newHeight); texel++) {
        atlasBuffer[(texel * 4) + 3] = 0;
    }

    for (int charCode = 0; charCode < MAX_GLYPH_CHAR; charCode++) {
        if (!raster[charCode].valid) {
            continue;
        }

        for (int row = 0; row < raster[charCode].height; row++) {
            for (int col = 0; col < raster[charCode].width; col++) {
                size_t dest = (((size_t)(raster[charCode].atlasY + row) * (size_t)newWidth) + (size_t)(raster[charCode].atlasX + col)) * 4;
                atlasBuffer[dest + 3] = raster[charCode].alpha[(row * raster[charCode].width) + col];
            }
        }

        outAtlas->info[charCode].u1        = (double)raster[charCode].atlasX / (double)newWidth;
        outAtlas->info[charCode].v1        = (double)raster[charCode].atlasY / (double)newHeight;
        outAtlas->info[charCode].u2        = (double)(raster[charCode].atlasX + raster[charCode].width) / (double)newWidth;
        outAtlas->info[charCode].v2        = (double)(raster[charCode].atlasY + raster[charCode].height) / (double)newHeight;
        outAtlas->info[charCode].advance_x = raster[charCode].advanceX;
        outAtlas->info[charCode].width     = raster[charCode].width;
        outAtlas->info[charCode].height    = raster[charCode].height;
        outAtlas->info[charCode].offset_x  = raster[charCode].offsetX;
        outAtlas->info[charCode].offset_y  = raster[charCode].offsetY;
    }

    free_glyph_rasters(raster);

    if (outAtlas->texture != 0) {
        render_backend_texture_destroy(outAtlas->texture);
        outAtlas->texture = 0;
    }
    outAtlas->texture = render_backend_texture_create(newWidth, newHeight, atlasBuffer, filter);

    free(atlasBuffer);

    outAtlas->width   = newWidth;
    outAtlas->height  = newHeight;

    LOG_DEBUG("Glyph atlas built at %.0fpx (%dx%d)\n", fontSize, newWidth, newHeight);
    return true;
}

// notes §27
static tSizedAtlas * atlas_for_height(int pixelHeight) {
    if ((gFontPath == NULL) || (gCanonEmPx <= 0.0)) {
        return NULL;
    }

    if (pixelHeight < GLYPH_ATLAS_MIN_PX) {
        pixelHeight = GLYPH_ATLAS_MIN_PX;
    }

    if (pixelHeight > GLYPH_ATLAS_MAX_PX) {
        pixelHeight = GLYPH_ATLAS_MAX_PX;
    }
    tSizedAtlas * victim   = &gAtlasCache[0];

    for (int i = 0; i < GLYPH_ATLAS_CACHE_SIZE; i++) {
        if (gAtlasCache[i].pixelHeight == pixelHeight) {
            gAtlasCache[i].lastUsed = ++gAtlasUseCounter;
            return &gAtlasCache[i];
        }

        if ((gAtlasCache[i].pixelHeight == 0) || (gAtlasCache[i].lastUsed < victim->lastUsed)) {
            victim = &gAtlasCache[i];
        }
    }

    // notes §3
    int           across   = (pixelHeight <= GLYPH_FINE_ACROSS_MAX_PX) ? GLYPH_SUPERSAMPLE_FACTOR : 1;
    int           down     = (pixelHeight < GLYPH_SUPERSAMPLE_BELOW_PX) ? GLYPH_SUPERSAMPLE_FACTOR : 1;

    // FreeType is asked for a pixel size, not an em height, so convert through the ratio the
    // reference rasterization actually produced rather than assuming a relationship between them.
    double        fontSize = ((double)pixelHeight * GLYPH_REFERENCE_PX) / gCanonEmPx;

    if (fontSize < 1.0) {
        fontSize = 1.0;
    }
    tSizedAtlas   built    = {};

    built.texture     = victim->texture; // reuse the evicted handle; build_glyph_atlas destroys it

    if (!build_glyph_atlas(gFontPath, fontSize, across, down, &built,
                           (across > 1) ? eTextureLinear : eTextureNearest,
                           NULL, NULL, NULL)) {
        return NULL;
    }
    built.pixelHeight = pixelHeight;
    built.across      = across;
    built.down        = down;
    built.lastUsed    = ++gAtlasUseCounter;
    *victim           = built;
    return victim;
}

// notes §28
bool preload_glyph_textures(const char * fontPath, double fontSize) {
    GlyphInfo canonInfo[MAX_GLYPH_CHAR] = {0};
    double    maxAscent                 = 0.0;
    double    maxDescent                = 0.0;

    (void)fontSize;

    if (fontPath == NULL) {
        return false;
    }

    if (!build_glyph_atlas(fontPath, GLYPH_REFERENCE_PX, 1, 1, NULL, eTextureNearest, canonInfo, &maxAscent, &maxDescent)) {
        return false;
    }
    free_textures();    // drop any atlases built for a previously loaded font

    memcpy(gCanonInfo, canonInfo, sizeof(gCanonInfo));
    gMaxAscent     = maxAscent;
    gMaxDescent    = maxDescent;
    gMetricsHeight = maxAscent + maxDescent;
    gCanonEmPx     = maxAscent + maxDescent;
    gFontPath      = strdup(fontPath);   // retained so atlases can be built per drawn size
    clear_text_width_cache();
    return true;
}

double get_char_width(char ch, double targetHeight) {
    // char is signed here, so anything above 127 would index the glyph table negatively
    unsigned char character = (unsigned char)ch;

    if (character >= MAX_GLYPH_CHAR) {
        character = '?';
    }
    double        width     = gCanonInfo[character].advance_x;

    if ((gMaxAscent + gMaxDescent) <= 0.0) {
        return 0.0;
    }
    double        scaleVal  = targetHeight / (gMaxAscent + gMaxDescent);
    return width * scaleVal;
}

double get_text_width(const char * text, double targetHeight, tCache useCache) {
    if (text == NULL) {
        return 0.0;
    }

    if (useCache == eCache) {
        for (int i = 0; i < gTextWidthCacheCount; i++) {
            if ((gTextWidthCache[i].text == text) && (gTextWidthCache[i].height == targetHeight)) {
                return gTextWidthCache[i].width;
            }
        }
    }
    double       width  = 0.0;
    double       height = targetHeight * gTextScale;
    const char * ch     = text;

    // Walked with next_glyph(), exactly as render_text() walks it. If these two ever disagree about
    // how many glyphs a string is, every centred label and every width-fitted box is wrong by the
    // difference — so the decode lives in one function and both callers use it.
    while (*ch) {
        tGlyphStep step = next_glyph(ch);

        width += get_char_width((char)step.glyph, height);
        ch    += step.bytes;
    }

    if ((useCache == eCache) && (gTextWidthCacheCount < TEXT_WIDTH_CACHE_SIZE)) {
        gTextWidthCache[gTextWidthCacheCount].text   = text;
        gTextWidthCache[gTextWidthCacheCount].height = targetHeight;
        gTextWidthCache[gTextWidthCacheCount].width  = width;
        gTextWidthCacheCount++;
    }
    return width;
}

double largest_text_width(int numItems, const char ** text, double targetHeight, tCache useCache) {
    if (text == NULL) {
        return 0.0;
    }
    int    i       = 0;
    double size    = 0;
    double maxSize = 0;

    for (i = 0; i < numItems; i++) {
        size = get_text_width(text[i], targetHeight, useCache);

        if (size > maxSize) {
            maxSize = size;
        }
    }

    return maxSize;
}

void free_textures(void) {
    for (int i = 0; i < GLYPH_ATLAS_CACHE_SIZE; i++) {
        if (gAtlasCache[i].texture != 0) {
            render_backend_texture_destroy(gAtlasCache[i].texture);
        }
        gAtlasCache[i] = (tSizedAtlas){};
    }

    free(gFontPath);
    gFontPath = NULL;
    clear_text_width_cache();
}

// Converts normalized value [0,127] back to an angle (-135° to 135°)
double clamp_scroll_bar(double value, double max_value) {
    max_value /= gGlobalGuiScale;

    double half_length = SCROLLBAR_LENGTH / 2.0;
    double min_limit   = half_length + SCROLLBAR_MARGIN;
    double max_limit   = max_value - (half_length + SCROLLBAR_MARGIN);

    if (value < min_limit) {
        return min_limit;
    }

    if (value > max_limit) {
        return max_limit;
    }
    return value;
}

double get_scroll_bar_percent(double scrollBar, double renderSize) {
    double half_length = SCROLLBAR_LENGTH / 2.0;
    double low         = half_length + SCROLLBAR_MARGIN;
    double high        = renderSize - (half_length + SCROLLBAR_MARGIN);

    return ((scrollBar - low) / (high - low)) * 100.0;
}

double set_scroll_bar_percent(double percent, double renderSize) {
    double half_length = SCROLLBAR_LENGTH / 2.0;
    double low         = half_length + SCROLLBAR_MARGIN;
    double high        = renderSize - (half_length + SCROLLBAR_MARGIN);

    // Convert percentage back to actual position on the scrollbar
    return low + (percent / 100.0) * (high - low);
}

// Both act on the CURRENT pane, so the scrollbar drag that calls them scrolls whichever pane is
// selected — which, once the split bar exists, is the one the user is working in.
void set_x_scroll_percent(double percent) {
    gModulePane[gCurrentModulePane].xScrollPercent = percent;
}

void set_y_scroll_percent(double percent) {
    gModulePane[gCurrentModulePane].yScrollPercent = percent;
}

// Read back the current pane's scroll, so a caller drawing that pane's own scrollbar can put the
// thumb where the pane actually is rather than tracking it separately and drifting.
double get_x_scroll_percent(void) {
    return gModulePane[gCurrentModulePane].xScrollPercent;
}

double get_y_scroll_percent(void) {
    return gModulePane[gCurrentModulePane].yScrollPercent;
}

// notes §29

static bool       sListScrollbarDragging    = false;
static double     sListScrollbarGrabOffset  = 0.0; // distance from the thumb's own top edge to the
                                                   // initial click Y, so the thumb doesn't jump to
                                                   // re-centre under the cursor on grab
static tRectangle sListScrollbarListRect    = {0};
static int32_t    sListScrollbarTotalRows   = 0;
static int32_t    sListScrollbarVisibleRows = 0;

// Thumb height, shared by the rect builder and the drag handler. These MUST agree: the drag maps the
// cursor onto (trackH - thumbH) of travel, so if the two ever computed different heights the thumb
// would drift away from the cursor as it was dragged. Hence one helper rather than two expressions.
static double list_scrollbar_thumb_height(double trackH, int32_t totalRows, int32_t visibleRows) {
    double proportional = (trackH * (double)visibleRows) / (double)totalRows;

    return fmin(trackH, fmax(proportional, LIST_SCROLLBAR_MIN_THUMB));
}

tRectangle list_scrollbar_thumb_rect(tRectangle listRect, int32_t totalRows, int32_t visibleRows, double scrollOffset) {
    double trackX    = listRect.coord.x + listRect.size.w - LIST_SCROLLBAR_WIDTH;
    double trackH    = listRect.size.h;
    double thumbH    = list_scrollbar_thumb_height(trackH, totalRows, visibleRows);
    double maxScroll = (double)(totalRows - visibleRows);
    double travel    = trackH - thumbH;
    double thumbY    = listRect.coord.y + ((maxScroll > 0.0) ? (travel * (scrollOffset / maxScroll)) : 0.0);

    return (tRectangle){{
                            trackX, thumbY
                        }, {
                            LIST_SCROLLBAR_WIDTH, thumbH
                        }
    };
}

void render_list_scrollbar(tRectangle listRect, int32_t totalRows, int32_t visibleRows, double scrollOffset) {
    if (totalRows <= visibleRows) {
        return; // Nothing to scroll - no scrollbar shown, matching native list behaviour.
    }
    double     trackX    = listRect.coord.x + listRect.size.w - LIST_SCROLLBAR_WIDTH;
    tRectangle trackRect = {{trackX, listRect.coord.y}, {LIST_SCROLLBAR_WIDTH, listRect.size.h}};

    set_rgb_colour((tRgb)RGB_GREY_3);
    render_rectangle(mainArea, trackRect);

    set_rgb_colour((tRgb)RGB_GREY_7);
    render_rectangle(mainArea, list_scrollbar_thumb_rect(listRect, totalRows, visibleRows, scrollOffset));
}

bool list_scrollbar_mouse_down(tRectangle listRect, int32_t totalRows, int32_t visibleRows, double scrollOffset, tCoord coord) {
    if (totalRows <= visibleRows) {
        return false;
    }
    tRectangle thumbRect = list_scrollbar_thumb_rect(listRect, totalRows, visibleRows, scrollOffset);

    if (!within_rectangle(coord, thumbRect)) {
        return false;
    }
    sListScrollbarDragging    = true;
    sListScrollbarGrabOffset  = coord.y - thumbRect.coord.y;
    sListScrollbarListRect    = listRect;
    sListScrollbarTotalRows   = totalRows;
    sListScrollbarVisibleRows = visibleRows;
    return true;
}

bool list_scrollbar_dragging(void) {
    return sListScrollbarDragging;
}

double list_scrollbar_mouse_drag(tCoord coord) {
    double trackH    = sListScrollbarListRect.size.h;
    double thumbH    = list_scrollbar_thumb_height(trackH, sListScrollbarTotalRows, sListScrollbarVisibleRows);
    double travel    = trackH - thumbH;
    double maxScroll = (double)(sListScrollbarTotalRows - sListScrollbarVisibleRows);

    if (travel <= 0.0) {
        return 0.0;
    }
    double thumbY    = (coord.y - sListScrollbarGrabOffset) - sListScrollbarListRect.coord.y;
    double percent   = fmax(0.0, fmin(1.0, thumbY / travel));

    return percent * maxScroll;
}

void list_scrollbar_mouse_up(void) {
    sListScrollbarDragging = false;
}

void set_zoom_factor(double newZoom, tCoord mouseCoord) {
    if (newZoom < 0.25) {
        newZoom = 0.25;
    }

    if (newZoom > 2.0) {
        newZoom = 2.0;
    }
    double     oldZoom     = gModulePane[gCurrentModulePane].zoom;
    tRectangle area        = module_area();
    double     totalWidth  = (double)(MAX_COLUMNS + 1) * MODULE_X_SPAN;
    double     totalHeight = (double)((MAX_ROWS + 1) + (MAX_ROWS_MODULE - 1)) * MODULE_Y_SPAN;

    // Mouse position relative to module area origin
    double     mouseRelX   = mouseCoord.x - area.coord.x;
    double     mouseRelY   = mouseCoord.y - area.coord.y;

    // Clamp to module area bounds
    if (mouseRelX < 0.0) {
        mouseRelX = 0.0;
    }

    if (mouseRelY < 0.0) {
        mouseRelY = 0.0;
    }

    if (mouseRelX > area.size.w) {
        mouseRelX = area.size.w;
    }

    if (mouseRelY > area.size.h) {
        mouseRelY = area.size.h;
    }
    // Content point under cursor in unscaled coords
    double     oldScrollX  = calc_scroll_x();
    double     oldScrollY  = calc_scroll_y();
    double     cx          = (oldScrollX + mouseRelX) / oldZoom;
    double     cy          = (oldScrollY + mouseRelY) / oldZoom;

    // Apply new zoom
    gModulePane[gCurrentModulePane].zoom = newZoom;

    // Scroll to keep cx/cy under the cursor
    double     newScrollX  = cx * newZoom - mouseRelX;
    double     newScrollY  = cy * newZoom - mouseRelY;

    // Max scroll at new zoom
    double     maxScrollX  = newZoom * totalWidth - area.size.w;
    double     maxScrollY  = newZoom * totalHeight - area.size.h;

    // Clamp
    if (newScrollX < 0.0) {
        newScrollX = 0.0;
    }

    if (newScrollY < 0.0) {
        newScrollY = 0.0;
    }

    if (maxScrollX > 0.0 && newScrollX > maxScrollX) {
        newScrollX = maxScrollX;
    }

    if (maxScrollY > 0.0 && newScrollY > maxScrollY) {
        newScrollY = maxScrollY;
    }
    // Convert back to percent, in the pane being zoomed
    gModulePane[gCurrentModulePane].xScrollPercent = (maxScrollX > 0.0) ? (newScrollX / maxScrollX) * 100.0 : 0.0;
    gModulePane[gCurrentModulePane].yScrollPercent = (maxScrollY > 0.0) ? (newScrollY / maxScrollY) * 100.0 : 0.0;

    // Sync scrollbar thumb positions to match new percent
    double renderWidth  = get_render_width() / gGlobalGuiScale;
    double renderHeight = get_render_height() / gGlobalGuiScale;

    gScrollState.xBar                              = set_scroll_bar_percent(gModulePane[gCurrentModulePane].xScrollPercent, renderWidth);
    gScrollState.yBar                              = set_scroll_bar_percent(gModulePane[gCurrentModulePane].yScrollPercent, renderHeight);
}

double get_zoom_factor(void) {
    return gModulePane[gCurrentModulePane].zoom;
}

void set_render_width(int width) {
    gRenderWidth = width;
}

void set_render_height(int height) {
    gRenderHeight = height;
}

int get_render_width(void) {
    return gRenderWidth;
}

int get_render_height(void) {
    return gRenderHeight;
}

double scale_from_percent(double val) {
    return (val * MODULE_WIDTH) / 100;
}

tRectangle rectangle_scale_from_percent(tRectangle rectangle) {
    // Scaling is done by module width, so Y percentage may be greater than 100% in some cases

    rectangle.coord.x = scale_from_percent(rectangle.coord.x);
    rectangle.coord.y = scale_from_percent(rectangle.coord.y);
    rectangle.size.w  = scale_from_percent(rectangle.size.w);
    rectangle.size.h  = scale_from_percent(rectangle.size.h);

    return rectangle;
}


#define X_POS_FROM_PERCENT(x)    ((MODULE_WIDTH * (double)x) / 100.0)
#define Y_POS_FROM_PERCENT(x)    ((MODULE_HEIGHT * (double)x) / 100.0)

void set_dial_style(tDialStyle style) {
    gDialStyle = style;
}

tDialStyle dial_style(void) {
    return gDialStyle;
}

static void dial_pointer_segment(tArea area, tCoord centre, double angle, double from, double to, double thickness) {
    double radians = angle * (M_PI / 180.0);
    double dx      = sin(radians);
    double dy      = -cos(radians);

    render_line(area, (tCoord){centre.x + (dx * from), centre.y + (dy * from)},
                (tCoord){centre.x + (dx * to), centre.y + (dy * to)}, thickness);
}

// Where a morph takes the dial: morphRange is a signed byte (128-255 down), clamped to the dial's travel
static uint32_t dial_morph_end(uint32_t value, uint32_t range, uint32_t morphRange) {
    int32_t signedMorphRange = (morphRange < 128) ? (int32_t)morphRange : ((int32_t)morphRange - 256);
    int32_t morphPos         = (int32_t)value + signedMorphRange;

    if (morphPos < 0) {
        morphPos = 0;
    } else if (morphPos > (int32_t)(range - 1)) {
        morphPos = (int32_t)range - 1;
    }
    return (uint32_t)morphPos;
}

// notes §35
static bool render_dial_shaded(tArea area, tRectangle rectangle, uint32_t value, uint32_t range, uint32_t morphRange, tRgb colour, tRectangle * drawn) {
    tKnobCells cells     = {0};
    double     radius    = rectangle.size.w / 2.0;
    double     knob      = radius / KNOB_SHADE_SKIRT_OUTER;    // the picture's radius: its skirt meets the dial's edge
    double     pixels    = ((area == moduleArea) ? scale(rectangle.size.w) : rectangle.size.w) / KNOB_SHADE_SKIRT_OUTER;
    tCoord     centre    = {rectangle.coord.x + radius, rectangle.coord.y + radius};
    double     angle     = value_to_angle(value, range);
    double     thickness = fmax(1.5, radius * 0.10);
    tRectangle picture   = {{centre.x - knob, centre.y - knob}, {knob * 2.0, knob * 2.0}};
    tRectangle placed    = {0};

    if (!knob_shade_cells((int)lround(global_scale(pixels)), &cells)) {
        return false;
    }
    set_rgb_colour((tRgb)RGB_WHITE);
    placed = render_texture_region(area, picture, cells.texture, cells.body);
    set_rgb_colour(colour);
    render_texture_region(area, picture, cells.texture, cells.cap);
    set_rgb_colour((tRgb)RGB_WHITE);
    render_texture_region(area, picture, cells.texture, cells.shine);

    // The dial's own square, as placed, for the caller's hit test: the picture shrunk back to the skirt
    *drawn = (tRectangle){
        {
            placed.coord.x + (placed.size.w * (1.0 - KNOB_SHADE_SKIRT_OUTER) / 2.0), placed.coord.y + (placed.size.h * (1.0 - KNOB_SHADE_SKIRT_OUTER) / 2.0)
        },
        {
            placed.size.w * KNOB_SHADE_SKIRT_OUTER, placed.size.h * KNOB_SHADE_SKIRT_OUTER
        }
    };

    if (morphRange != 0) {    // notes §36
        double morphAngle = value_to_angle(dial_morph_end(value, range, morphRange), range);
        double from       = fmin(angle, morphAngle);
        double to         = fmax(angle, morphAngle);

        set_rgb_colour(gTheme.orange1);
        render_ring_part_angle(area, centre, knob * (KNOB_SHADE_SKIRT_INNER + 0.02), knob * (KNOB_SHADE_SKIRT_OUTER - 0.02),
                               from, to, 4 + (int)((to - from) / 8.0));
        set_rgb_colour((tRgb)RGB_WHITE);
        dial_pointer_segment(area, centre, morphAngle, knob * (KNOB_SHADE_SKIRT_INNER - 0.02), knob * (KNOB_SHADE_SKIRT_OUTER + 0.02),
                             thickness * 0.8);
    }
    set_rgb_colour(contrasting_text_colour(colour));
    dial_pointer_segment(area, centre, angle, knob * 0.16, knob * (KNOB_SHADE_CAP_RADIUS - 0.06), thickness);
    set_rgb_colour((morphRange != 0) ? (tRgb)RGB_GREY_2 : (tRgb)RGB_GREY_7);
    dial_pointer_segment(area, centre, angle, knob * (KNOB_SHADE_SKIRT_INNER + 0.03), knob * (KNOB_SHADE_SKIRT_OUTER - 0.03), thickness);
    set_rgb_colour((tRgb)RGB_BLACK);
    return true;
}

tRectangle render_dial(tArea area, tRectangle rectangle, uint32_t value, uint32_t range, uint32_t morphRange, tRgb colour) {
    tRectangle drawn      = {0};

    if ((gDialStyle == eDialStyleShaded) && render_dial_shaded(area, rectangle, value, range, morphRange, colour, &drawn)) {
        return drawn;
    }
    double     angle      = 0.0;
    double     morphAngle = 0.0;
    double     radius     = 0.0;
    double     x          = 0;
    double     y          = 0;

    radius = (rectangle.size.w / 2.0);
    x      = rectangle.coord.x + radius;
    y      = rectangle.coord.y + radius;
    angle  = value_to_angle(value, range);

    if (morphRange == 0) {
        set_rgb_colour(colour);
    } else {
        set_rgb_colour(gTheme.orange2);
    }
    render_circle_part_angle(area, (tCoord){x, y}, radius, 0.0, 360.0, 25);

    if (morphRange != 0) {
        morphAngle = value_to_angle(dial_morph_end(value, range, morphRange), range);
        set_rgb_colour(gTheme.orange1);

        if (morphAngle > angle) {
            render_circle_part_angle(area, (tCoord){x, y}, radius, angle, morphAngle, 25);
        } else {
            render_circle_part_angle(area, (tCoord){x, y}, radius, morphAngle, angle, 25);
        }
    }
    set_rgb_colour((tRgb)RGB_BLACK);
    render_radial_line(area, (tCoord){x, y}, radius, angle, 2.0);
    set_rgb_colour((tRgb)RGB_BLACK);
    return render_circle_line(area, (tCoord){x, y}, radius, 25, 1.0);
}

// ─── Shared panel chrome ─────────────────────────────────────────────────────

#define PANEL_CLOSE_INSET         6.0  // from the panel's top-left corner to the button
#define PANEL_CLOSE_SIZE          14.0 // the button is square
#define PANEL_CLOSE_CROSS         4.0  // how far the cross is inset inside the button
// notes §30
#define PANEL_CLOSE_BOX_LINE      1.0
#define PANEL_CLOSE_CROSS_LINE    1.5
#define PANEL_TITLE_GAP           8.0 // between the close button and the title text

tRectangle panel_close_button_rect(tRectangle box) {
    return (tRectangle){
        {
            box.coord.x + PANEL_CLOSE_INSET + BORDER_LINE_WIDTH,
            box.coord.y + PANEL_CLOSE_INSET
        },
        {
            PANEL_CLOSE_SIZE, PANEL_CLOSE_SIZE
        }
    };
}

tRectangle draw_panel_close_button(tArea area, tRectangle box, bool closePressed) {
    tRectangle rectangle = panel_close_button_rect(box);
    double     inset     = PANEL_CLOSE_CROSS;
    double     right     = rectangle.coord.x + rectangle.size.w;
    double     bottom    = rectangle.coord.y + rectangle.size.h;

    // notes §31
    tRgb       banner    = (tRgb)RGB_GREY_3;    // must stay the colour draw_panel_chrome() fills
    tRgb       fill      = closePressed ? (tRgb)RGB_GREY_7 : banner;
    tRgb       stroke    = contrasting_text_colour(fill);

    if (closePressed) {
        set_rgb_colour(fill);
        render_rectangle(area, rectangle);
    }
    // Outlined by hand rather than through render_rectangle_with_border(), which has no say over
    // its line width.
    set_rgb_colour(stroke);
    render_line(area, (tCoord){rectangle.coord.x, rectangle.coord.y}, (tCoord){right, rectangle.coord.y}, PANEL_CLOSE_BOX_LINE);
    render_line(area, (tCoord){rectangle.coord.x, bottom}, (tCoord){right, bottom}, PANEL_CLOSE_BOX_LINE);
    render_line(area, (tCoord){rectangle.coord.x, rectangle.coord.y}, (tCoord){rectangle.coord.x, bottom}, PANEL_CLOSE_BOX_LINE);
    render_line(area, (tCoord){right, rectangle.coord.y}, (tCoord){right, bottom}, PANEL_CLOSE_BOX_LINE);

    // Two drawn diagonals rather than the character 'X'. A glyph would sit on the text baseline
    // instead of centred in the box, and wouldn't scale with the button - it has to be lines.
    render_line(area,
                (tCoord){rectangle.coord.x + inset, rectangle.coord.y + inset},
                (tCoord){right - inset, bottom - inset},
                PANEL_CLOSE_CROSS_LINE);
    render_line(area,
                (tCoord){right - inset, rectangle.coord.y + inset},
                (tCoord){rectangle.coord.x + inset, bottom - inset},
                PANEL_CLOSE_CROSS_LINE);
    return rectangle;
}

tRectangle draw_panel_chrome(tArea area, tRectangle box, double titleH, const char * title) {
    tRectangle titleBar  = {box.coord, {box.size.w, titleH}};

    set_rgb_colour((tRgb)RGB_GREY_5);
    render_rectangle_with_border(area, box);

    set_rgb_colour((tRgb)RGB_GREY_3);
    render_rectangle(area, (tRectangle){
        {box.coord.x + BORDER_LINE_WIDTH, box.coord.y + BORDER_LINE_WIDTH},
        {box.size.w - (2.0 * BORDER_LINE_WIDTH), titleH - BORDER_LINE_WIDTH}
    });

    // Indented past the close button, which now occupies the corner the title used to start in.
    tRectangle closeRect = panel_close_button_rect(box);

    set_rgb_colour((tRgb)RGB_WHITE);
    render_text(area, (tRectangle){
        {closeRect.coord.x + closeRect.size.w + PANEL_TITLE_GAP, box.coord.y + 6.0},
        {BLANK_SIZE, STANDARD_TEXT_HEIGHT}
    }, title);

    return titleBar;
}

// notes §32
static bool sDialTextHidden = false;

void set_dial_text_hidden(bool hidden) {
    sDialTextHidden = hidden;
}

// The text's left edge, so that it sits in the middle of a widget `width` wide
static double centred_text_x(double x, double width, const char * text, double textH) {
    return x + ((width - get_text_width(text, textH, eNoCache)) / 2.0);
}

tRectangle render_dial_with_text(tArea area, tRectangle rectangle, const char * label, const char * buff, double labelH, uint32_t value, uint32_t range, uint32_t morphRange, tRgb colour) {
    bool centred = sTextCentred && (area == moduleArea);

    set_rgb_colour((tRgb)RGB_BLACK);

    if ((buff != NULL) && !sDialTextHidden) {
        render_text(area, (tRectangle){{centred ? centred_text_x(rectangle.coord.x, rectangle.size.w, buff, labelH) : rectangle.coord.x, rectangle.coord.y - labelH}, {BLANK_SIZE, labelH}}, buff);
    }

    if ((label != NULL) && !sDialTextHidden) {
        render_text(area, (tRectangle){{centred ? centred_text_x(rectangle.coord.x, rectangle.size.w, label, labelH) : rectangle.coord.x, rectangle.coord.y - (labelH * 2.0)}, {BLANK_SIZE, labelH}}, label);
    }
    return render_dial(area, (tRectangle){{rectangle.coord.x, rectangle.coord.y}, {rectangle.size.w, rectangle.size.w}}, value, range, morphRange, colour);
}

#ifdef __cplusplus
}
#endif

// Dims the whole canvas behind a modal panel. Was in G2Alike's graphics.c; it is six lines of
// drawing with no window in it, and the VST3 plug-in needs it for the same panels.
void draw_dialog_background_overlay(void) {
    double renderW = get_render_width() / gGlobalGuiScale;
    double renderH = get_render_height() / gGlobalGuiScale;

    set_rgb_colour((tRgb)RGB_GREY_2);
    render_rectangle(mainArea, (tRectangle){{0.0, 0.0}, {renderW, renderH}});
}
