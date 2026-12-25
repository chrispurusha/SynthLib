# synthlibPluginState.h notes

The longer comments from `synthlibPluginState.h`, moved here 2026-09-12 so the code reads cleanly. The code points at each as `// notes §k`. Verbatim and in file order; each is titled by what it documents.

## 1. file scope

WHAT BOTH WRAPPERS NEED AND NEITHER FORMAT DEFINES: the parameter store, the saved-state blob, and
the formatting of a value. Plain C, so the C++ VST3 wrapper and the C Audio Unit wrapper share one
copy - which is the only way a project saved from one format reads back identically in the other.

THE SAVED STATE

A VST3 stores it as an IBStream and an Audio Unit as CFData inside its ClassInfo dictionary, but
the BYTES are the same either way - so a project saved in Live and one saved in Logic hold the
identical thing, and the two wrappers cannot drift apart over what a saved plug-in means.

Layout, as written since 2026-09-11:

```
    0   4    magic "SLP2"
    4   4    record count, little-endian
    8   12*N records: parameter id (u32, little-endian) and normalized value (IEEE-754 double)
    ..  4    length of the plug-in's own blob
    ..  n    the plug-in's own blob, exactly as getState() produced it

```
BY ID, NOT BY POSITION, and only the parameters worth saving. "SLP1", its predecessor, stored every
parameter's value in index order. That was fine for ten morphs; it is not fine for a plug-in with
two thousand controller pass-throughs, none of which mean anything a moment later, and it tied a
saved value to a POSITION - so inserting a parameter anywhere but at the end would have handed
every later one its neighbour's value. SLP1 blobs are still read.

A PLUG-IN THAT SAVES NO PARAMETERS THROUGH THE WRAPPER GETS ITS OWN BYTES BACK, UNWRAPPED - no
magic, no count, nothing but what getState() made. GenBridge is the case: every setting is in its
own blob, keyed by device, and every parameter is NO_SAVE. Wrapping that would change nothing it
restores and would make a project saved by this build unreadable to an older build of the same
plug-in, which knows nothing of a header. It reads back through the same path a project from before
the header does. The one rule this imposes: a plug-in's own blob must never begin with "SLP".

LITTLE-ENDIAN AND NATIVE DOUBLES, deliberately: every machine these run on is little-endian
(arm64 and x86_64 both), and a universal binary's two halves agree, so a project moves between
them intact. Should a big-endian target ever appear this needs byte swapping and a bumped magic.

A BLOB THAT DOES NOT START WITH EITHER MAGIC IS NOT AN ERROR. It is a project saved against an
earlier build, when the state was nothing but the plug-in's own bytes - G2Alike's was a bare
patch path - so it is handed to the plug-in whole and the parameters stay at their defaults, or
at whatever stateParams() says the bytes imply. That is what stops this from emptying a slot in
somebody's existing project.

## 2. `tSynthLibParamSlot`

EVERY VALUE A WRAPPER HOLDS FOR ONE HALF OF ONE INSTANCE, BY INDEX, FOUND BY ID.

A host walks parameters by index and names them by id, and the two are not the same number - see
tSynthLibParamDesc. Both wrappers used to keep a plain array indexed by id, which worked while every
id was its own index and would have written GenBridge's pass-through at id 1000 past the end of a
twelve-entry array.

Built ONCE, from paramCount()/paramInfo(), which the contract says never change their count or ids
for the life of a variant. The values are read and written through the accessors below, which are
atomic: a host sets parameters from its UI thread while the audio thread reads them.

## 3. `synthlib_state_read()`

Parses a blob. `values` receives up to `capacity` saved parameters, and `*countOut` says how many;
an id `layout` does not know is skipped rather than guessed at. `*pluginData` points INTO `data`, so
it is valid only as long as that buffer is.

`layout` is what an SLP1 blob's positions are resolved against - it stored values, not ids.

Returns false only for a blob that is malformed - one truncated mid-value, or claiming more
parameters than could possibly fit in it. A short but consistent blob reads back what it has.

## 3a. `synthlib_state_fill()` (2026-12-25)
A state saved by an older build does not name the parameters added since. In a fresh instance they are at their defaults
already, but a state put into a running one (the host's undo, a preset, a host that changes programs) left them where the
last sound had them. Both wrappers now give them their defaults, the controller too. Found with Pulse2Alike, TiAlike and Sn2Alike, whose
levels stayed up to 24 dB from their own sound. A blob with nothing of the wrapper's in it is left to the plug-in.

## 4. `synthlib_param_text()`

How a value reads, for a host that wants to print it. Asks the plug-in first; falls back to the
plain value with the parameter's own unit after it, which is right for most parameters.

Always writes something null-terminated when len > 0. Returns false only for a NULL parameter.

## 5. `synthlib_run_on_main()`

RUN `fn` ON THE MAIN THREAD: now, when that is where the caller already is, and otherwise as soon
as the main thread is next free. Both formats want their host notifications made from there, and a
plug-in that works out a new latency on a worker thread should not have to know that.

A POSTED CALL OUTLIVES ITS CALLER, so `ctx` must be heap memory `fn` frees, and `fn` must look its
instance up again rather than trust a pointer that may since have been destroyed.

## 6. Controllers back to rest on load (owner, 2026-11-16)
A plug-in only knows the last controller value it was sent, and a host may hold an old one (a wheel lowered while the
track was not taking MIDI), so a project could open with the wheel up and a sound behaving wrongly until it moved -
seen on Nl3Alike. Every load now puts back to its default each parameter that is unsaved, driven by a performance
controller (wheel, bend, sustain, foot, breath, expression, channel pressure), and hidden - or is the bend. Hidden is
the line because a visible one may be part of the sound that a controller merely drives: G2Alike's morph groups are,
and its patch sets them. Bank select is not a performance controller and is left alone.
The mod wheel left this rule on 2026-12-07 (owner): it is saved and picked up instead (§7).

## 7. Picked up after a restore (owner, 2026-12-07)
A parameter flagged SYNTHLIB_PARAM_PICKUP - the mod wheel - is saved and restored like any other, because a sound may
rely on where the wheel was. A real wheel is rarely where the project left it, so after a restore an incoming value
is not taken until the controller reaches the restored position: until then the plug-in plays at the restored value.
- Armed by both wrappers once a restore is complete, and only when the restored value is away from the default - a
  wheel at rest needs no pick-up, and one arming at rest would trap a wheel that never comes back to exactly 0.
- A value exactly equal to the restored one is ignored and leaves it waiting: hosts re-send parameter values freely,
  on load among other times, and a re-send is not the wheel arriving there.
- Picked up only when the controller reaches or passes the restored value, from either side: a value on it, or on the
  other side of it from the last value seen. Coming near is not enough (owner, 2026-12-07). The first value after a
  restore is only remembered, since it says which side the wheel is on.
- Applies to every value a host delivers: the VST3 parameter queue, and the Audio Unit's controllers, scheduled
  parameters and SetParameter. A move on the plug-in's own panel is not a delivery and is always taken.
- A wheel left at exactly the restored position and then moved away stays waiting until it comes back across.

## 8. Static destructors on Linux (2026-12-19)
A shared object's C++ static destructors are registered with `__cxa_atexit(fn, obj, &__dso_handle)`, and something
in the object must call `__cxa_finalize(&__dso_handle)` when it is unloaded: normally crtbeginS's
`__do_global_dtors_aux`, from `.fini_array`. A zig link leaves that out, so the object had neither: a host that
dlclose()s the plug-in kept the destructors on its exit list, and exit() later called them in unmapped code. REAPER
crashed on every quit (found in the VM, 2026-12-19). This destructor does crtbeginS's job. It runs at dlclose, or at
exit if the object was never unloaded, and is harmless beside a real crtbeginS: `__cxa_finalize` takes each entry
off the list as it runs it. Here rather than in a wrapper, so the VST3 and the MPC's VST2 both have it.

## 9. The wrapper's own parameter (2026-12-22)
With `wantsBypass` the count is one more than the plug-in's, and the last one is described here. It comes after the
plug-in's, so none of their indices move, and `synthlib_params_index()` still finds an id that is its own index at
once. Every place that hands a value to the plug-in or asks for one checks `synthlib_param_is_wrapper()` first.
