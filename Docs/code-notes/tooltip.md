# tooltip.c - notes

## 1. What it is

The text beside a control once the pointer has rested on it, for anything drawn with `utilsGraphics`, a plug-in's panel or an
application's window. The first version (2027-01-01) was part of synthlibPanelUi.c and could not reach a product that draws
its own screen.

Whatever draws a thing says its text just after, with `tooltip_at()`. Nothing is kept from frame to frame but which place the
pointer is in, so there is no list to keep in step with what is on show. The last one said wins; what is drawn over the window
(a dialogue, a browser) calls `tooltip_cover()` first. A text that has to be put together is made only where `tooltip_wanted()`.

A frame is: `tooltip_begin()`, the drawing, `tooltip_draw()`, the popups. Coordinates are the ones the pointer comes in.

## 2. When and where

After 0.65 s over one thing; the next follows at once while moving along a row. A press sends it away until the pointer has
left. It goes under the thing, or above it near the window's foot, never outside the window. A text with a line break has its
name in the first line, brighter.

## 3. Several windows

One set of state per process, as the pointer is in one window only. The others' frames say `here` false and touch nothing.
A window that draws only when something happens asks `tooltip_due()` how long it may sleep.

## 4. The words

What it does to the sound, or for the user, in a sentence or two, in plain words. Not how to turn a dial. Names of other
instruments, and anything the product keeps to itself, stay out. A new control gets one.

## 5. The key (2027-01-01)

`?` turns them on and off in every product, as well as the menu, which shows the key. `tooltip_key()` is given a typed character only
after everything else has declined it, so one typed into a name stays text. Not on a repeat or with Cmd or Ctrl held. The
caller saves the setting. A plug-in's window has the keyboard only after a click in it, and a host may keep the key.
