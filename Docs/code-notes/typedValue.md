# typedValue.c

A dial is chosen by a click, and what is typed next is its new value. What was chosen, where the box is drawn and how the value is put are the product's; this file holds the rest.

## 1. The box

`synthlib_typing_aim()` says what kind of value the chosen dial takes and whether it may be below 0. From then on each character is taken only if the text with it is a value of that kind or could still become one
(`synthlib_typed_may()`): one point, a minus only first and only where it may be negative, no point in a whole number, a unit only after a number and only that field's own. Nothing wrong can be in the box, so
nothing has to be said about it afterwards.

A digit, a point or a minus starts it, and a letter only for a key (`C3`), so the other letters stay the product's own keys until then. While it is on every key belongs to it: Return gives the text, Escape leaves the
dial as it was, Backspace takes the last away. A value out of range is the product's to hold at the end of the range.

## 2. A dial found by its text

`synthlib_typed_match()` needs only the function that writes the dial's text, so it works for any dial, a hosted plug-in's too, without knowing its law. It looks along the dial, and where the text passes what was typed it looks
finer. Many places say the same, as the text is rounded: it takes the middle of them, so 50 % on an even dial is one half exactly. What lies beyond the ends gives the end.

What it is asked to match has to have come from a box of the right kind. k (kHz) and ms are understood on either side. A number typed with no unit is in the one the dial shows now: 800 over `1.2 s` is 800 s, over `300 ms` it is 800 ms.

A dial with steps is looked at step by step. One whose text is no number, or only here and there, is matched where it has one; with none at all nothing is.

A product that knows a dial's law can turn the number round itself and be exact.
