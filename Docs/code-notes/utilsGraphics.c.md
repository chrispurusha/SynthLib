# utilsGraphics.c notes

The longer comments from `utilsGraphics.c`, moved here 2026-09-12 so the code reads cleanly. The code points at each as `// notes §k`. Verbatim and in file order; each is titled by what it documents.

## 1. file scope

NO GRAPHICS HEADER, and that is the point of the split (2026-08-28). Everything this file used
to do with OpenGL directly now goes through renderBackend.h's nine gfx_* calls, which exactly
one renderBackend*.c implements. FreeType stays: rasterizing a glyph produces a buffer in RAM
and is not a graphics-API operation.

The compiler enforces it. A drawing primitive here cannot reach for a GL call, because there is
no declaration for one — which is the same guarantee moduleGraphics.c and paramOverlay.c got
when the seam was first drawn, now extended to the file that drew it.

## 2. `GLYPH_ATLAS_PADDING`

Glyph atlases.

Text is rendered from a glyph bitmap rasterized at the integer pixel height it is actually
drawn at, and blitted 1:1 to integer framebuffer pixels. Anything else resamples the glyph:
a fixed rasterization size has to be scaled to fit, and that final bilinear resample at an
arbitrary sub-pixel phase smears away exactly the stem alignment FreeType's hinter just
produced. On a 2x display there are enough pixels to hide it; at 1x, where the UI can scale
text down to ~6px, it turns small text to mush.

So atlases are keyed by integer drawn height and cached (in practice a running app needs only
two or three: G2-Edit at a 700px window on a 1x display draws text at just 6.6px and 4.6px).
The height is the drawn height rather than anything derived from gGlobalGuiScale, because
module text is additionally scaled by gZoomFactor and only the drawn height sees both.

The cache must hold every height one frame draws. It held 6 until 2026-12-22; a panel with more than that rebuilt several atlases in
every frame, most of its drawing time. An unused place costs nothing.

Layout is deliberately NOT driven by these atlases. get_text_width() and everything built on
it stay on one canonical set of metrics (gCanonInfo, taken once at a reference size), so text
widths remain continuous and proportional and boxes fit exactly as before. Only the glyph
images and their final pixel positions come from the sized atlas.

## 3. `GLYPH_SUPERSAMPLE_BELOW_PX` and `GLYPH_FINE_ACROSS_MAX_PX`

SMALL TEXT IS RASTERIZED FINER THAN IT IS DRAWN (2026-12-22). Up to 32 pixels high, four times as fine across; under 12, four
times as fine both ways; above 32, one texel to a pixel.

Across, because letters land between pixels. Snapped to whole ones, the gaps between them differ by up to a pixel, which shows in a
small word ("TiA like"). Down it stays at the drawn size from 12 pixels up, so the hinter's sharp tops and baselines are kept.

Down too under 12 pixels, because a glyph's height there is a whole number of very few pixels: at 6, one pixel of rounding is 17% of
the text's height. The glyphs are then drawn at the true fractional height.

Each glyph is averaged over one drawn pixel when the atlas is made (`soften_glyph()`), with room left round it. One linear sample
is then the letter's true coverage of that pixel, wherever it falls. Before this, twice the size was sampled with nothing averaged and
no room, so thin strokes came and went with their position and the outermost ones were cut. No renderer needs mipmaps for it.

THE TRIGGER IS THE DRAWN HEIGHT, NOT THE DISPLAY. gGlobalGuiScale runs continuously with the window's size, so a small window on a
Retina display draws 6 pixel text too, and wants the same as a 1x display.

## 4. in `module_area_for_pane()`

Sliced by fraction rather than by pixels so a window resize redistributes the split
proportionally instead of stranding one pane at a fixed height. With pane 0 at {0.0, 1.0}
this is arithmetically the whole band, i.e. exactly the rectangle this function used to
return before panes existed.

## 5. `gBatchVerts`

── Geometry batching ────────────────────────────────────────────────────────

Every primitive below used to be a glBegin/glVertex/glEnd burst — immediate mode, one GL call
per vertex. Nothing after OpenGL has an immediate mode: Metal, D3D and Vulkan all want a buffer
of vertices and one submission. So the primitives no longer talk to GL at all; they append
triangles here, and the batch is submitted as a single array.

WHAT THIS IS NOT: a reordering. A 2D UI is painted back to front and every overlap depends on
draw order, so the batch is flushed the moment anything that would change how subsequent
vertices rasterize changes — the bound texture, the scissor rect, a clear, a read-back, or the
end of the frame. Consecutive draws that share all of those merge; nothing else does. That keeps
the pixels bit-identical while still collapsing the common runs (a module face's rectangles, a
string's glyphs) into one call.

The four topologies the old code used (GL_QUADS, GL_POLYGON, GL_TRIANGLE_FAN, GL_TRIANGLE_STRIP)
all become plain triangle lists, which is the one topology every backend agrees on. Winding is
not normalised because nothing in any of the three apps enables face culling.

## 6. `render_backend_flush()`

The batch's public face, and the whole of its dealing with the backend: one array of finished
triangles and the texture they sample. WHICH triangles ended up in it — the merging rules, the
sticky texture, the forced submissions — is decided above and is identical on every platform,
which is why none of it is in renderBackend.h.

## 7. `batch_untextured()`

UNTEXTURED geometry has to say so, and this is the one thing about the batch that is not
obvious: the texture is STICKY. In immediate mode every draw stated its own texturing —
internal_render_text() and internal_render_texture() each ended by unbinding and disabling
GL_TEXTURE_2D, so a rectangle drawn afterwards was untextured because the last textured draw
had cleaned up after itself. Nothing cleans up here: the batch carries whatever texture was
last selected until something selects another. Without this call every shape drawn after the
first string samples texel (0,0) of the glyph atlas — which is empty, so alpha 0, so the
entire UI except its text renders INVISIBLE. Called from the two places that append plain
triangles, which is every primitive that is not text or render_texture().

## 8. in `module_pane_clip_begin()`

ROUNDED HERE, ONCE, so that every backend clips the same whole pixels. Truncating both
EDGES — rather than the origin and the size separately — makes the rectangle cover exactly
the pixels whose top-left corner lies inside it, which is the obvious reading of a
fractional rect and, unlike leaving it to each backend, one they cannot disagree about.
They did disagree: it was the single defect the Metal port turned up, two rows out of 1704
at the pane boundary. See gfx_scissor() in renderBackend.h.

## 9. in `module_pane_clip_begin()`

The CLICK regions get the same clip as the pixels, set here so the two cannot drift apart. A
module scrolled past the bottom of its pane is not drawn there — and must not be clickable
there either, which it was: in the split view a Voice Area module scrolled under the FX pane
could still be selected through it. See set_click_region_clip().

## 10. `rectangle_visible_in_module_area()`

Returns true if any part of `rectangle` (moduleArea-local coordinates, i.e. the same
space passed to render_rectangle(moduleArea, ...) / render_module()'s own moduleRectangle)
would land within the currently visible, scrolled/zoomed module canvas. Callers can use
this to skip rendering work for things that are entirely off-screen — it applies the exact
same scale/scroll transform real rendering does, so it can't drift out of sync with what's
actually drawn. A rectangle straddling the edge of the viewport still counts as visible.

## 11. in `internal_render_texture()`

White, so the texture blits untinted. The old code set the GL colour here and never
put it back, leaving white current for whatever drew next; that is kept rather than
tidied — this is EmuUtility's LCD, its only caller, and what follows it on screen was
drawn against that colour.

## 12. `tGlyphStep`

── UTF-8, reduced to the glyph table ────────────────────────────────────────

THE ATLAS HOLDS ASCII ONLY (see MAX_GLYPH_CHAR), and every byte above it used to be replaced by
'?' one byte at a time. A single em dash is three bytes of UTF-8, so a perfectly ordinary status
line — "Sent — the connected device's live edit buffer..." — reached the screen as "Sent ??? the
connected...". Owner-reported on SynthPatchLibEdit's restore alert, but nothing about it was specific to
that string: the source of all three apps carries around ninety em dashes inside string literals,
and any of them that reaches a drawn string does the same thing.

So a whole UTF-8 sequence is consumed at once and turned into ONE glyph. The handful of
codepoints that actually occur in these apps' strings get a sensible ASCII stand-in; anything
else still becomes a single '?', which is a fair report of "this font has no such character"
rather than a count of how many bytes it took to encode.

Not a general Unicode layer, and deliberately not: the fix needed is that non-ASCII punctuation
stops multiplying, and a transliteration table does that in one place. Real non-Latin text would
need a real font atlas, which is a different job.

## 13. in `internal_render_text()`

No blend enable/disable here: render_backend_init() turns blending on for the
whole session. This function used to enable it and then DISABLE it on the way
out, which revoked the session-wide enable the moment the first string was
drawn — see the invariant in utilsGraphics.h.

The atlas is SELECTED, not bound: batch_set_texture() flushes whatever is queued against
the previous texture and records this one, and render_backend_flush() does the binding.
Consecutive strings drawn at the same size therefore leave as a single call.

## 14. in `internal_render_text()`

The baseline comes from the CANONICAL ascent, exactly where it sat before glyphs were
rasterized per size, and is rounded once. Deriving it from the atlas's own ascent instead
would round a second time against a rasterization whose em height only approximates the
requested one — which drops the text up to a pixel, and by differing amounts for different
text sizes, so some labels sit low and others don't.

## 15. in `internal_render_text()`

The pen advances by the CANONICAL advance, scaled to this size, so a string occupies
exactly the width get_text_width() predicted for it. Only the position each glyph is
finally drawn at is rounded, which costs sub-pixel letter spacing and buys pixel
alignment — the right trade at these sizes.

## 16. in `internal_render_text()`

How much to shrink this atlas's bitmaps by when drawing them, across and down apart (§3); 1.0 for a 1:1 atlas. Where the atlas is finer
down as well, both are corrected by the ratio between the height asked for and the whole number the atlas was built for.

## 17. in `internal_render_text()`

Placement. In a 1:1 atlas the pen is snapped to a whole pixel, so the glyph lands on exact texels. In a finer one the position stays
fractional, which keeps the letter spacing even.

## 18. `render_backend_texture_create()`

glColor3f/4f, as a plain variable. Nothing is submitted here — the colour is written into
each vertex as it is appended, so a colour change between two draws no longer splits them
into separate submissions the way a GL state change would have.
Creating one has no bearing on queued geometry — nothing can be sampling a texture that does
not exist yet — so this is a straight pass-through.

## 19. in `render_backend_texture_update()`

A HAZARD THAT DID NOT EXIST BEFORE BATCHING: in immediate mode every draw was submitted
before the next statement ran, so an upload could never overtake one. Queued vertices now
outlive the call that appended them, and they were appended to sample what this texture
held THEN. Uploading underneath them would redraw already-issued geometry with new pixels.

The rule lives HERE rather than in the backend, so that a new backend cannot forget it:
gfx_texture_write() is handed a texture nothing is waiting on.

## 20. in `contrasting_text_colour()`

These three sit just under the 0.5 luminance line but read fine with
the black text draw_button() always used pre-luminance — pinned here
rather than following the general rule below, since flipping already-
fine buttons to white wasn't asked for (2026-07-13 user call):
```
  - SynthPatchLibEdit's RGB_GREEN_ON (0.0, 0.8, 0.0) — the on/off toggle
    "on" state, explicitly meant to be left alone by that same call.
  - G2-Edit's RGB_GREEN_7 (0.0, 0.7, 0.0) — comms Online / Tx / Rx.
  - G2-Edit's RGB_RED_5 (0.7, 0.2, 0.2) — voice-count conflict.
```
Compared by literal value, not the macros, since not all of these
names are defined outside their own app's synthlibDefs.h branch.

## 21. in `contrasting_text_colour()`

>= not > : RGB_GREY_5 (0.5 exactly, e.g. render_page_tabs()'s pressed
state) sits right on the boundary and every caller of draw_button()
used to get fixed black text, so the midpoint keeps resolving to black
rather than flipping existing UI to white on a change nobody asked for.

## 22. in `render_bezier_curve()`

The base colour the lighting is derived from. This used to be READ BACK OUT OF GL with
glGetFloatv(GL_CURRENT_COLOR) — the one place in the file that queried the graphics API
rather than driving it, and a pipeline stall to recover a value the caller had just set.
The colour is ours now, so it is simply read.

## 23. in `render_bezier_curve()`

Normal perpendicular to tangent: (-ty, tx)
Vertex A: normal pointing in (-ty, tx) direction
Vertex B: normal pointing in (+ty, -tx) direction
In screen space, negative y = upward = towards light source

## 24. in `render_bezier_curve()`

The vertex whose normal has a more negative y component faces the light
ny for vertex A = tx * thickness * 0.5
ny for vertex B = -tx * thickness * 0.5
So if tx > 0, vertex A faces up (highlight); if tx < 0, vertex B faces up

## 25. `draw_button_bounds()`

draw_button() draws a box DRAW_BUTTON_MARGIN pixels larger than the rect it is
handed (padding around the text), anchored at the same top-left — so the button
visually extends DRAW_BUTTON_MARGIN*2 further right and down than the input rect.
draw_button() RETURNS that true drawn rect, and callers must hit-test against it,
not the pre-expansion rect, or the bottom/right padding strip is visible-but-dead.
draw_button_bounds() reports the same rect without drawing, for the many hit-test
sites that recompute a button's rect separately from where it is drawn (the popup
dialogs, panel buttons) rather than storing draw_button()'s return value.

## 26. `build_glyph_atlas()`

Rasterizes the font at fontSize pixels into a self-contained atlas. Nothing global is touched
until it has fully succeeded, so a failure here leaves existing text rendering untouched.
When outAtlas is NULL only the metrics are produced (used for the canonical layout metrics,
which never need a texture).

## 27. `atlas_for_height()`

Returns the atlas rasterized for text of this drawn pixel height, building it on first use and
evicting the least recently used entry when the cache is full. In practice an app settles on
two or three sizes, so this builds a handful of times at startup and then never again until the
window is resized or zoomed.

## 28. `preload_glyph_textures()`

Establishes the canonical layout metrics. fontSize is only the size those metrics are measured
at — it no longer fixes how text is rasterized, since widths are normalised by the em height
and the drawn glyphs come from an atlas built per drawn size. Validating the font here keeps
the existing "try each path until one loads" behaviour in the embedding apps working.

## 29. in `get_y_scroll_percent()`

── List scrollbar (bankBrowser.cpp, fileBrowser.cpp, and similar) ──────────────────────────────

Drag state is file-static rather than passed in/out by each caller — safe only because the
callers are mutually exclusive modals, so at most one list scrollbar can ever be mid-drag.

## 30. `PANEL_CLOSE_BOX_LINE`

BORDER_LINE_WIDTH is sized for a whole panel and reads as a slab around a button this small.
The cross is drawn slightly heavier than its frame: the frame's lines are axis-aligned and stay
crisp, while the diagonals get antialiased and would otherwise look the lighter of the two, so
matching the numbers makes the box dominate the mark it exists to present.

## 31. in `draw_panel_close_button()`

Deliberately NOT RGB_BACKGROUND_GREY. This file compiles without G2ALIKE defined, so that
macro resolves to the dark 0.30 of synthlibDefs.h's other branch - the very same value as
the RGB_GREY_3 title bar drawn below, which made the button vanish into the banner and left
a black cross on dark grey. RGB_GREY_3 and RGB_GREY_7 are 0.30 and 0.70 in BOTH branches, so
deriving from those and letting contrasting_text_colour() choose the stroke is stable
whichever app is compiling.

## 32. `render_dial_with_text()`

The rectangle IS THE DIAL: its coord is the top-left of the circle's bounding square and its
width the diameter. The value string is drawn one row directly above the dial and the label one
row above that, growing upwards, so the dial sits exactly where the caller put it whatever text
it does or doesn't carry.

That anchoring is the point. This used to take the top-left of the whole label+value+dial block
and work downwards, which made the dial's position depend on how many of the two strings were
non-NULL - a dial with no label rode a row higher than its neighbours, and the only way to line
a row of them up was to pass "" instead of NULL so the row was reserved but blank. NULL and ""
now do the same thing, because neither can move the dial.

## 33. `render_texture_region()`

Draws one cell of a texture: `uv` is the cell in texture coordinates, 0-1, origin top left. It is
how many small pictures share ONE texture (an atlas). The batch flushes whenever the texture
changes, so a page of a few hundred dials drawn from one texture each would become a few hundred
submits; from one atlas it stays one.

Unlike `render_texture()` (§11), the quad takes the current colour, which the shader multiplies
with the texture: white draws the picture as it is, any other colour tints it, and the alpha
fades it. It leaves the current colour alone. The texture is straight (not premultiplied) alpha,
as the blend expects; pass `eTextureLinear` when creating it if the cell is drawn at other than
its own size.

## 34. `render_ring_part_angle()`

A band between two radii, from `startAngle` to `endAngle` in degrees, 0 at the top and clockwise,
as `render_circle_part_angle()`; an end below the start wraps through 0. Made for a range drawn
around a knob without covering its face - the morph range on a shaded dial. `numSteps` is per
arc, so a short arc can take fewer.

## 35. `render_dial_shaded()`
The Shaded path of `render_dial()` (utilsGraphics.h notes §15). The knob's pictures are fetched for the dial's size in
framebuffer pixels (after the module and global scales), then drawn body white, cap in the caller's colour, shine white -
in a square 1/`KNOB_SHADE_SKIRT_OUTER` times the dial's, centred on it, so the skirt's edge is the dial's edge and the
knob is as big as the Classic dial (owner, 2026-12-10: drawn inside the square it looked smaller, and was - 90 %). Only
the soft shadow reaches past the dial's square. What it returns is still the dial's square, so hit tests and layout
are unchanged; ring, tick and pointer radii are fractions of the picture's radius. The pointer is two segments - on the cap in `contrasting_text_colour()` of the cap, on
the skirt in light grey - since one line would vanish against one or the other. It returns the square as drawn, like
the Classic path, and leaves black current, as that path does. It answers false, and the Classic dial is drawn, when
no picture can be had.

## 36. in `render_dial_shaded()`: the morph range
A morph range shows as an arc in `gTheme.orange1` in the skirt's band, from the dial's value to where the morph takes
it (`dial_morph_end()`: the signed byte, clamped to the dial's travel, as the Classic slice has always been), with a
white tick across the band at the morph's end. The cap keeps the dial's colour - the owner chose the ring alone over
ring plus an orange cap (2026-12-10). With a ring under it, the pointer's skirt part is dark grey instead of light, so
it shows against the orange. The arc's steps grow with its span, about one per 8 degrees.

## 37. `render_button_shaded()`
The Shaded button (owner, 2026-12-10; rounded and raised 2026-12-11, owner: "slightly rounded corners", "3D when not
depressed"). Corners rounded by `BUTTON_CORNER_RADIUS` (3 points, never more than a quarter of the button's height, so
a label still fits); the face shades from its colour lightened 22 % at the top to darkened 18 % at the bottom; a band
two points wide inside the edge is lit along the top (white, 50 %) and shaded along the bottom (black, 25 %); the edge
itself is near-black, one framebuffer pixel, not Classic's black square; and the button casts a soft shadow a point
down and right, from the knobs' light (upper left). A split button shades each half the same way, the rounded shape
clipped at the seam (`render_rounded_band`), so the seam stays. The rounded shapes are fans of a convex outline,
five steps to a corner. The label and the returned rectangle are exactly Classic's, so hit tests and layout are
unchanged. Classic is untouched.

## 38. A held button, pressed in
While held (owner, 2026-12-11: "emulate a real button being pressed"), a Shaded button casts no shadow, its face
shades the other way (darker at the top, as if lit from above into a hollow), a shadow lies inside its top edge in
place of the lit band, and the label `draw_button()` draws itself moves down a point with the face. Callers already
ask for `synthlib_button_held_colour()` just before drawing a held button, so that call marks the next button drawn
as pressed (`draw_button_next_pressed()`), and no product needed changing; the mark is used by the next
`draw_button()` and cleared there. A product that draws its own label over an empty button (the Alikes'
`fitted_button`) keeps that label still. The held colour itself is unchanged, so Classic looks as before.

## 39. `render_panel_shaded()`
A module face or panel in the Shaded look (owner, 2026-12-11: "module surrounds with slightly rounded corners and a
better 3D edge than the black and white one"; first user G2Alike's modules, 2026-12-12). Corners rounded by
`PANEL_CORNER_RADIUS` (6 points, never more than a quarter of the shorter side); a soft shadow a pixel down and right;
the face shading from its colour lightened 10 % at the top to darkened 8 % at the bottom; a band two pixels wide inside
the edge, lit (white, up to 55 %) where it faces the upper left and shaded (black, up to 35 %) where it faces away, the
strength following how squarely each part faces the light (`render_rounded_ring_lit`), so the long sides of a tall
face stay clean instead of fading through grey; and an edge one pixel wide in the face's own colour darkened 70 %, in
place of Classic's black line. Returns what `render_rectangle_with_border()` returns, so hit tests are unchanged.
`render_panel_overlay()` fills the same rounded shape, for a tint laid over a face.

## 40. `render_jack_shaded()`
A socket in the Shaded look (owner, 2026-12-12, with §39). An input is a round bezel, an output a square with corners
rounded by a fifth of its width, as Classic's circle and square: each casts the same small shadow, its face shades
from its colour lightened 35 % to darkened 30 %, it is edged in its colour darkened 75 %, and a hole half its radius
sits in the middle, black at the top and dark grey at the bottom (in shadow, as a hollow lit from above), with a
pixel-wide lip lit along its lower side. Discs are fans of 28 steps; Classic's ten-step circles looked faceted once
shaded. Returns the rectangle Classic's circle or square returns.

## 41. `draw_power_button()` in the Shaded look
The On/Off button is `render_button_shaded()` in green or grey (2026-12-12). It stands raised whether On or Off -
green says On - and is drawn pressed only while held (`draw_button_next_pressed()`), as every other button is (CT,
2026-12-12; it was drawn pressed whenever On at first). The power symbol is drawn over it as before, without Classic's black
square edge.

## 42. `render_bar_shaded()`
§39's face and lit edge with square corners and no shadow, for a bar that runs the width of the window (G2Alike's
topbar, owner 2026-12-12: its black and white border "needs similar improvement"). Rounded corners there would show
the window behind them at both ends.

## 43. `render_cable_shaded()`
A patch cable in the Shaded look (owner, 2026-12-12: "improved cable graphics ... the primitive lighting mechanism in
there can be replaced"). `render_bezier_curve()` lit a cable with two colours, one per edge (§22-24), so it looked like
a flat ribbon. This one treats the cable as round: across its width it is split into eight bands, each vertex taking
the colour of the cylinder's surface there - the light comes from the upper left and out of the screen (as for the
dials, buttons and panels), diffuse from 30 % to 115 % of the cable's colour and a white highlight (exponent 28, up to
55 %) where the surface faces halfway between the light and the eye, so the shine runs along the upper side and moves
round as the cable turns. Along its length a step is at most five pixels (12 to 160 steps), as the shading shows
facets that the flat colour hid. Under it lies a soft shadow, a quarter wider than the cable, 30 % black fading to
nothing at its edges, dropped down and right by about half the cable's width. Each end is a plug: a disc 0.85 of the
width in radius, shaded from the colour lightened at the top to darkened at the bottom, a dark rim and a small shine
at the upper left - it sits in the socket's hole (§40). The current colour's alpha applies to all of it, so a
transparent or dimmed cable works as before. `render_bezier_curve()` is unchanged and still draws Classic.

## 44. `render_led_shaded()`
An LED in the Shaded look (2026-12-12): a small lens with corners rounded by a quarter of its side, shaded from its
colour lightened at the top to darkened at the bottom, a dark rim and a shine across its upper third. Lit
(`glow`), the lens is brighter, its shine stronger, and three faint discs of its colour round it make a glow; unlit,
it is darker and has no glow. A meter's segments use it without the glow, so a bar of them does not smear.

## 45. The Shaded slider (`draw_slider()`)
Under Shaded Look the bar slider is a track set into the face - near-black at the top to dark grey at the bottom,
with a shadow inside its top edge - holding a bar round across its width (its colour lightened on the left, darkened
on the right) with a lit top edge. A morph range is laid over it in translucent orange, and the slider is edged in
near-black. Classic is unchanged.

## 46. `render_screen_shaded()`
A graph's box in the Shaded look (2026-12-12): a dark screen set into the face - the face's lip round it, dark at the
top and lit at the bottom, a gradient from near-black to dark grey, a faint grid at quarters, a shadow inside its top
edge and a glassy sheen over its upper half. The product draws its traces over it as before.

## 47. `render_rectangle_with_border()` in the Shaded look
Under Shaded Look a bordered box is §39's shaded panel in the current colour - rounded, lit edge, shadow - so every
box a product draws through it (lists in the file and bank browsers, G2Alike's Mutator boxes) takes the new look
with no change at the call. A caller wanting square corners and no shadow uses `render_bar_shaded()`.

## 48. `draw_button_face()`
A button with no label, filling its rectangle exactly: `render_button_shaded()` in the Shaded look, a flat box with
the button edge in Classic, drawn pressed after `draw_button_next_pressed()`. For a product that draws its own text
or symbol over the face, or none (graph handles, a palette's group buttons).

## 49. `render_rounded_band()` clips in floats
The outline's points are floats; the band's limits came in as doubles. At a scale whose products are not exact in a
float (G2Alike's plug-in draws at 2.236) a corner on the band's own top edge rounded to just above the double and
was dropped, the crossing test (in floats) found no crossing, and a square bar's fill lost its corners and drew
nothing - the topbar's grey never reached the plug-in (2026-12-12). Both sides of the test are floats now.

## 50. Centred widget text and larger buttons
`set_widget_text_centred(true)` centres a dial's name and value over it instead of starting them at its left edge;
`widget_text_centred()` lets a product place its own captions to match. Off unless a product asks.
`grow_next_button(minWidth, by)` enlarges the next button's face by `by` on every side, and widens it further if that
leaves it narrower than `minWidth`. The text keeps its size and place; the returned rectangle is the enlarged one, so
the click area grows with it. One call, one button.
