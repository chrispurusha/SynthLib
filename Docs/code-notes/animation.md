# animation.c, animation.h

Things that move for a while (2026-12-23).

## 1. Frames only while something moves

Every application here draws only when a redraw is asked for. `animation_progress()` asks for the next frame itself while
the animation runs, and once more when it ends. So an animated thing needs only to read its progress as it is drawn; the
loop needs no timer, and nothing is drawn when all is still. The frame rate is whatever the display's vsync gives.

An animation that nobody draws never asks, and simply is finished when next looked at.

## 2. A route

`animation_along()` shares the time out by distance, so a piece crossing several short steps and one long one does not
seem to rush the long one.
