# knobShade.c

## 1. What it makes
A lit knob for `render_dial()` (utilsGraphics.h notes §15), as three pictures per pixel size in one
1024-square atlas texture: the **body** (shadow, fluted skirt if any, metal rim), the **cap** in grey, and the **shine**
(highlights). `render_dial()` draws body and shine white and the cap in the dial's own colour - the shader multiplies
texture by colour - so one set of pictures serves every colour, and the highlights stay white on any cap. The light
is fixed and the pictures never turn: only the pointer, drawn as lines on top, moves.

## 2. The shape
`knob_shape()` has the radii, with a skirt and without (§7). With one, in units of the dial's radius: the cap to 0.645, a
shallow dome; a metal rim rising to it from 0.725; a dark skirt falling away to `KNOB_SHADE_EDGE` (0.90), ribbed (12-32 ribs by
size, §6) and rounded at its edge; a soft shadow a little below. `render_dial()` draws the picture enlarged so the knob's edge
meets the dial's square; the shadow spills just outside the dial's square (utilsGraphics.c notes §35). The light comes from the upper left; each part is lit as ambient + diffuse + a Blinn highlight.

## 3. Edges
Each pixel averages 4 x 4 samples, accumulated premultiplied and stored as straight alpha, which is what the
session-wide blend expects. A 1-pixel transparent border round each picture keeps linear sampling from reading its
neighbour.

## 4. Normals
Every part is a height field h(r, theta). With slopeR = dh/dr and slopeTheta = (1/r) dh/dtheta, the screen-space
gradient is (slopeR cos t - slopeTheta sin t, slopeR sin t + slopeTheta cos t) and the normal is (-hx, -hy, 1)
normalised, y pointing down the screen.

## 5. The atlas
Shelf-packed, one row of three pictures per size (and per shape, §7), up to 32 sizes; a dial over 256 px draws the 256 px pictures scaled.
When it is full it starts again from empty, and each size still in use is shaded again on its next draw - a zoom
sweep through many sizes costs a re-shade, never a failure. Below `KNOB_SHADE_MIN_PIXELS` (4; 14 until
2027-01-01) there is too little to shade and the dial is a plain disc. The texture lives for the process, as the render backend's device does.

## 6. The skirt's ribs
Rounded ridges with flat grooves between them: across the skirt the height goes as depth x max(0, cos(n theta))^2,
with little gloss (owner's choice, 2026-12-10, from five rendered side by side). The first version used a plain sine
and a glossy highlight; where the ribs point at the light (top left) both sides of each rib caught it, so every rib
showed two lines there and they looked bunched. A rounded ridge catches the light on its crest only, one line per rib
all round. The others tried were the same ridges matte (ribs nearly vanish at 40 px), a fine knurl of twice as many
shallow ribs, and a smooth satin skirt.

The skirt was 0.68-0.90 at first; the owner narrowed it to about 80 % of that width (2026-12-10) and gave the space
to the rim and cap, which moved out by the same 0.045.

## 7. Without the skirt (owner, 2027-01-01)
The default since that day: the skirt made the dials look small, its cap being 72 % of the knob's width. Without it the cap
goes to 0.82 (91 % of the width) and the metal rim takes the rest, out to the same `KNOB_SHADE_EDGE`, so the dial is the same
size on the panel either way. Chosen over a thin dark edge with no rim, which looked flatter. The pointer starts further out
(0.30) and is one line, there being no skirt to carry a second. A morph range's ring runs over the cap's edge and the rim,
0.74 to the edge. The skirt stays as a choice: `tDialLook`, utilsGraphics.h notes §15.
