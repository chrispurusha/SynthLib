# envelopeView.c notes

An envelope's shape, drawn from its dials, with points that drag (2026-12-11, owner: envelope drawings with
draggable, shaded points wherever there are envelopes). The design, and the products it is for, are in
`AllAlike/Docs/envelope-editor-design.md`. Nothing here names a product.

## 1. Stages
An envelope is a run of stages from `startLevel`, each a time going to a level. A stage's time is a parameter, or
none for the held stage (the sustain), which is drawn a fixed width. Its level is a parameter or fixed. Its curve is
linear, falling (fast then slow, as an exponential decay: drawn as 1 - e^-4t, normalised) or rising (slow then fast:
t cubed, an exponential attack), and a switch parameter can swap one for another (Exp Attack). Each stage's end is
a point; dragging it sets the stage's time and level. The start level may be a dial too (`startParam`, ProphAlike's
Start): its point is numbered after the stages' and moves only up and down.

## 2. The time scale
Every timed stage has the same width to grow into, and time is drawn on a log scale (linear below 10 ms) up to
`maxSeconds`, so 1 ms and 10 s are both visible and a point does not move when its neighbours do. What is left
over at the right is left empty rather than stretched, for the same reason.

## 3. What the plug-in supplies
The parameters' values (normalised), and optionally a stage's seconds from its dial (the engine's own law, so the
drawing is the sound), a level from its dial (the amplifier's own law), and a dial's steps (127 when not given).

## 4. Drawing
A frame sunk into the panel (dark, shaded at the top and left), the area under the curve in the section's colour,
faint, the curve over it, and the points: raised, shaded circles lit from the upper left, as the knobs and Shaded
buttons are. The point under the pointer, and the one held, are larger and lit.

## 5. Dragging
A point follows the pointer: the time is the dial step whose drawing lands nearest the pointer, and the level the
step whose level does, so the point snaps to the dial's own values and sits under the pointer. Shift moves it a
fifth as far from where the drag began. A point at a fixed level moves only sideways, the held stage's only up and
down.
