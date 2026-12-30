# synthlibCcIn notes

The code points at each as `// notes §k`.

## 1. One hidden parameter per controller (2026-12-16)

So an instrument's own knobs and switches can play its plug-in: the owner's Voyager first, then every Alike with a
CC chart (owner, 2026-12-16). A product adds a Receive CCs switch and 120 hidden, unsaved parameters at the END of
its table (`SYNTHLIB_CC_IN_ROWS(base)`), and its MIDI mapping hands every controller nothing else claims to its own
one (`synthlib_cc_in_mapping()`). The mapping never changes, so a VST3 host, which reads it once, never has to be
told; an Audio Unit or VST2 takes raw controllers through the same mapping. The switch decides whether a value
arriving there moves anything.

## 1a. Where they rest (2026-12-30)

A host may send every parameter's value again at load, and a load puts the unsaved ones back to their default. With a
default of 0 that reads as each controller sending 0. A product whose controllers land on the patch itself defines
`SYNTHLIB_CC_IN_REST` before the include as a value no controller can send, between two of the 128, and ignores it.

## 2. Applying one (2026-12-16)

`synthlib_cc_in_set()` goes first in the product's setParam. It keeps the value, ignores one equal to the last (a host
sending its values again at load moves nothing), and with the switch On asks the product's translator what the
controller moves: up to four parameters, each as a normalized value. Each that differs goes into the engine through
the product's own setter and to the host as an edit (`synthlib_plugin_param_edited()`), so the panel follows and
the host can record it. It runs on whichever thread delivers the parameter, the audio thread usually, so it is not
an undo step.

## 3. NRPN (2026-12-16)

With `nrpn` set, controllers 99 and 98 select a parameter number and 6 sends its value, which reaches the
translator as `SYNTHLIB_CC_IN_NRPN(n)`. The fine byte (38) is not used. No Alike needs it yet: the Supernova's NRPN
tables were never published.
