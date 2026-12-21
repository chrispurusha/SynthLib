# synthlibScaleKeys.c

## 1. The keyboard

A scale as one octave of keys, drawn from where a SCALE NOTES section's heading sits: seven white
keys 30 wide and 56 high, the black ones over them, 30 below the heading. A lit key (its parameter at 0.5 or more)
is orange; an unlit one is the key's own colour. A click is tested on the black keys first, as they lie over the
white. Each product using it records the heading's
position and turns a key on and off through its own parameters.
