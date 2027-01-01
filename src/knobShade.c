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
// Notes: Docs/code-notes/knobShade.c.md - "// notes §k" refers there.

#ifdef __cplusplus
extern "C" {
#endif

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "knobShade.h"
#include "renderBackend.h"
#include "utilsGraphics.h"

#define ATLAS_SIZE      (1024)
#define MAX_DIAMETER    (256)         // larger dials draw this cell scaled up
#define CELL_PAD        (1)           // transparent border, so linear sampling never reads a neighbour
#define MAX_SIZES       (32)
#define SUBSAMPLES      (4)           // per axis, for the edges (notes §3)

typedef struct {
    int        diameter;
    bool       skirt;
    tKnobCells cells;
} tSizedKnob;

typedef struct {
    double x, y, z;
} tVec3;

// The skirt: rounded ridges with flat grooves between them (notes §6)
#define SKIRT_PIXELS_PER_FLUTE    (3)
#define SKIRT_MIN_FLUTES          (12)
#define SKIRT_MAX_FLUTES          (32)
#define SKIRT_DEPTH               (0.70)    // tangential slope at its steepest
#define SKIRT_GLOSS               (0.15)
#define SKIRT_SHININESS           (12.0)

static const tKnobShape kShapeSkirt = {0.645, 0.725, 0.16, 0.745, 0.88};
static const tKnobShape kShapePlain = {0.82, KNOB_SHADE_EDGE, 0.30, 0.74, KNOB_SHADE_EDGE};    // notes §7

static uint32_t         gAtlas      = 0;
static tSizedKnob       gSizes[MAX_SIZES];
static int              gSizeCount  = 0;
static int              gShelfX     = 0;
static int              gShelfY     = 0;
static int              gShelfH     = 0;

const tKnobShape * knob_shape(bool skirt) {
    return skirt ? &kShapeSkirt : &kShapePlain;
}

static tVec3 vec_norm(tVec3 v) {
    double len = sqrt((v.x * v.x) + (v.y * v.y) + (v.z * v.z));

    return (tVec3){
        v.x / len, v.y / len, v.z / len
    };
}

static double vec_dot(tVec3 a, tVec3 b) {
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}

static double smooth_step(double edge0, double edge1, double x) {
    double t = (x - edge0) / (edge1 - edge0);

    t = (t < 0.0) ? 0.0 : ((t > 1.0) ? 1.0 : t);
    return t * t * (3.0 - (2.0 * t));
}

// notes §4: from the slope of a height field in polar form to a surface normal, screen y down
static tVec3 normal_from_slope(double x, double y, double r, double slopeR, double slopeTheta) {
    double cosT = (r > 1e-9) ? (x / r) : 1.0;
    double sinT = (r > 1e-9) ? (y / r) : 0.0;
    double hx   = (slopeR * cosT) - (slopeTheta * sinT);
    double hy   = (slopeR * sinT) + (slopeTheta * cosT);

    return vec_norm((tVec3){-hx, -hy, 1.0});
}

typedef struct {
    double r, g, b, a;    // premultiplied while accumulating
} tAccum;

static void accum_over(tAccum * dst, double grey, double alpha) {    // "over", premultiplied
    dst->r = (grey * alpha) + (dst->r * (1.0 - alpha));
    dst->g = dst->r;
    dst->b = dst->r;
    dst->a = alpha + (dst->a * (1.0 - alpha));
}

// notes §2: one sample of the three layers at (x, y), in units of the dial's radius
static void shade_sample(const tKnobShape * shape, double x, double y, int flutes, tAccum * body, tAccum * cap, tAccum * shine) {
    const tVec3 light   = vec_norm((tVec3){-0.45, -0.65, 0.62});
    const tVec3 half    = vec_norm((tVec3){light.x, light.y, light.z + 1.0});
    double      r       = sqrt((x * x) + (y * y));
    double      theta   = atan2(y, x);
    tAccum      b       = {0};
    tAccum      c       = {0};
    tAccum      s       = {0};

    // Shadow: a soft disc a little below the knob
    double      shadowR = sqrt((x * x) + ((y - 0.06) * (y - 0.06)));
    double      shadowA = 0.55 * (1.0 - smooth_step(0.78, 1.0, shadowR));

    accum_over(&b, 0.0, shadowA);

    if (r <= KNOB_SHADE_EDGE) {
        double slopeR     = 0.0;
        double slopeTheta = 0.0;
        double albedo     = 0.0;
        double gloss      = 0.0;

        bool   rim        = r <= shape->rim;

        if (rim) {                            // the rim, rising to the cap; under the cap too
            slopeR = (r < shape->cap) ? 0.0 : -0.9;
            albedo = 0.62;
            gloss  = 0.5;
        } else {                              // the fluted skirt, falling away, rounded at its edge
            double phase = (double)flutes * theta;

            slopeR     = -0.35 - (2.5 * smooth_step(KNOB_SHADE_EDGE - 0.04, KNOB_SHADE_EDGE, r));

            slopeTheta = -SKIRT_DEPTH * 2.0 * fmax(0.0, cos(phase)) * sin(phase);    // of depth x max(0, cos)^2
            albedo     = 0.11;
            gloss      = SKIRT_GLOSS;
        }
        tVec3  n          = normal_from_slope(x, y, r, slopeR, slopeTheta);
        double diff       = fmax(0.0, vec_dot(n, light));
        double spec       = gloss * pow(fmax(0.0, vec_dot(n, half)), rim ? 24.0 : SKIRT_SHININESS);
        double grey       = (albedo * (0.35 + (0.85 * diff))) + spec;

        accum_over(&b, fmin(grey, 1.0), 1.0);
    }

    if (r <= shape->cap) {    // a shallow dome, so the dial's colour shows across it
        double rc    = shape->cap;
        double slope = -2.0 * 0.15 * r / (rc * rc);
        tVec3  n     = normal_from_slope(x, y, r, slope, 0.0);
        double diff  = fmax(0.0, vec_dot(n, light));
        double grey  = (0.62 + (0.38 * diff)) * (1.0 - (0.22 * smooth_step(rc - 0.06, rc, r)));
        double spec  = (0.55 * pow(fmax(0.0, vec_dot(n, half)), 40.0)) + (0.10 * pow(fmax(0.0, vec_dot(n, half)), 6.0));

        accum_over(&c, fmin(grey, 1.0), 1.0);
        accum_over(&s, 1.0, fmin(spec, 1.0));
    }
    body->r  += b.r;
    body->a  += b.a;
    cap->r   += c.r;
    cap->a   += c.a;
    shine->r += s.r;
    shine->a += s.a;
}

static void store(uint8_t * px, tAccum sum, double samples) {
    double alpha = sum.a / samples;
    double grey  = (sum.a > 0.0) ? (sum.r / sum.a) : 0.0;    // back to straight alpha
    long   g     = lround(fmin(grey, 1.0) * 255.0);
    long   a     = lround(fmin(alpha, 1.0) * 255.0);

    px[0] = (uint8_t)g;
    px[1] = (uint8_t)g;
    px[2] = (uint8_t)g;
    px[3] = (uint8_t)a;
}

// Fills three (diameter + 2 * CELL_PAD)-square RGBA cells laid side by side in one buffer
static void shade_knob(int diameter, bool skirt, uint8_t * rgba, int stride) {
    int    flutes  = diameter / SKIRT_PIXELS_PER_FLUTE;

    flutes = (flutes < SKIRT_MIN_FLUTES) ? SKIRT_MIN_FLUTES : ((flutes > SKIRT_MAX_FLUTES) ? SKIRT_MAX_FLUTES : flutes);
    int    cell    = diameter + (2 * CELL_PAD);
    double samples = (double)(SUBSAMPLES * SUBSAMPLES);

    for (int j = 0; j < diameter; j++) {
        for (int i = 0; i < diameter; i++) {
            tAccum    body  = {0};
            tAccum    cap   = {0};
            tAccum    shine = {0};

            for (int sj = 0; sj < SUBSAMPLES; sj++) {
                for (int si = 0; si < SUBSAMPLES; si++) {
                    double x = (((double)i + (((double)si + 0.5) / SUBSAMPLES)) / (double)diameter * 2.0) - 1.0;
                    double y = (((double)j + (((double)sj + 0.5) / SUBSAMPLES)) / (double)diameter * 2.0) - 1.0;

                    shade_sample(knob_shape(skirt), x, y, flutes, &body, &cap, &shine);
                }
            }

            uint8_t * row   = rgba + ((size_t)(j + CELL_PAD) * (size_t)stride);

            store(row + ((size_t)(i + CELL_PAD) * 4), body, samples);
            store(row + ((size_t)(cell + i + CELL_PAD) * 4), cap, samples);
            store(row + ((size_t)((2 * cell) + i + CELL_PAD) * 4), shine, samples);
        }
    }
}

static void atlas_reset(void) {
    gSizeCount = 0;
    gShelfX    = 0;
    gShelfY    = 0;
    gShelfH    = 0;
}

static bool atlas_place(int width, int height, int * x, int * y) {
    if (gShelfX + width > ATLAS_SIZE) {
        gShelfY += gShelfH;
        gShelfX  = 0;
        gShelfH  = 0;
    }

    if (gShelfY + height > ATLAS_SIZE) {
        return false;
    }
    *x       = gShelfX;
    *y       = gShelfY;
    gShelfX += width;
    gShelfH  = (height > gShelfH) ? height : gShelfH;
    return true;
}

static tRectangle cell_uv(int x, int y, int diameter) {
    return (tRectangle){
        {
            (double)(x + CELL_PAD) / ATLAS_SIZE, (double)(y + CELL_PAD) / ATLAS_SIZE
        },
        {
            (double)diameter / ATLAS_SIZE, (double)diameter / ATLAS_SIZE
        }
    };
}

bool knob_shade_cells(int diameterPixels, bool skirt, tKnobCells * cells) {
    int diameter = (diameterPixels > MAX_DIAMETER) ? MAX_DIAMETER : diameterPixels;

    if (diameter < KNOB_SHADE_MIN_PIXELS) {
        return false;
    }

    for (int i = 0; i < gSizeCount; i++) {
        if ((gSizes[i].diameter == diameter) && (gSizes[i].skirt == skirt)) {
            *cells = gSizes[i].cells;
            return true;
        }
    }

    if (gAtlas == 0) {
        uint8_t * blank = (uint8_t *)calloc((size_t)ATLAS_SIZE * ATLAS_SIZE, 4);

        if (blank == NULL) {
            return false;
        }
        gAtlas = render_backend_texture_create(ATLAS_SIZE, ATLAS_SIZE, blank, eTextureLinear);
        free(blank);

        if (gAtlas == 0) {
            return false;
        }
    }
    int          cell  = diameter + (2 * CELL_PAD);
    int          width = 3 * cell;
    int          x     = 0;
    int          y     = 0;

    // notes §5: full - start again; the sizes still in use come back on their next draw
    if ((gSizeCount == MAX_SIZES) || !atlas_place(width, cell, &x, &y)) {
        atlas_reset();

        if (!atlas_place(width, cell, &x, &y)) {
            return false;
        }
    }
    uint8_t *    rgba  = (uint8_t *)calloc((size_t)width * (size_t)cell, 4);

    if (rgba == NULL) {
        return false;
    }
    shade_knob(diameter, skirt, rgba, width * 4);
    render_backend_texture_update(gAtlas, x, y, width, cell, rgba);
    free(rgba);

    tSizedKnob * entry = &gSizes[gSizeCount++];

    entry->diameter      = diameter;
    entry->skirt         = skirt;
    entry->cells.texture = gAtlas;
    entry->cells.body    = cell_uv(x, y, diameter);
    entry->cells.cap     = cell_uv(x + cell, y, diameter);
    entry->cells.shine   = cell_uv(x + (2 * cell), y, diameter);
    *cells               = entry->cells;
    return true;
}

#ifdef __cplusplus
}
#endif
