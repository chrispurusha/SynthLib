
## 7a. The wheel opens at rest (2026-12-21)

The owner changed the rule: a saved mod wheel no longer comes back where it was, waiting to be picked up. Every
SYNTHLIB_PARAM_PICKUP control now resets to its default (rest) when a project or state is loaded, like the hidden
performer controls; the first CC from the controller moves it from there. Pick-up stays armed only for a value away
from its default, which after this reset is none.
