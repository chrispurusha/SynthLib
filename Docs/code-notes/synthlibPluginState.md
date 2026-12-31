
## 7a. The wheel opens at rest (2026-12-21)

The owner changed the rule: a saved mod wheel no longer comes back where it was, waiting to be picked up. Every
SYNTHLIB_PARAM_PICKUP control now resets to its default (rest) when a project or state is loaded, like the hidden
performer controls; the first CC from the controller moves it from there. Pick-up stays armed only for a value away
from its default, which after this reset is none.

## 7b. Keep Wheel (2026-12-28)

A plug-in may offer the older behaviour as a choice: an On/Off parameter flagged `SYNTHLIB_PARAM_KEEP_WHEEL`, in its
global section, off by default. While it is on, a load leaves every SYNTHLIB_PARAM_PICKUP control where the project
saved it, and §7's pick-up then holds it there until the real wheel reaches or passes it. Bend, pedals and pressure
always rest. A project saved before the switch existed has none, so it opens at rest.

`synthlib_params_reset_on_load()` decides, after the saved values are in the store; all three wrappers and the VST3
controller ask it. The VST2 wrapper has no pick-up, so there the first move of the wheel takes over at once.

## 8. Numbers with no unit (2026-12-30)

Hosts and hardware screens show `synthlib_param_text()` as it is, and "64.000" in large figures is hard to read. A plain number has no decimals when its steps are
whole or its range is 50 or more, one from 10, else two. A plug-in's own `paramText` still comes first.

## 9. Values an older build saved (2026-12-31)
A value is saved as its share of the range (0 to 1), so a parameter whose range or list has grown since reads an old project wrongly: the third of four choices becomes the fourth of five.
A plug-in that has to lengthen a list gives `stateRead`: it gets what was read, before anything is set and before `synthlib_state_fill()` adds the parameters the project does not name, and
corrects the values in place. The parameters present say which build wrote it, since a build saves every one it has. Where no list ever grows, leave it NULL.
