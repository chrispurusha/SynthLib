# synthlibThrough

Added 2026-12-24, for plug-ins that are also the editor of a real instrument.

## 1. Two variants, one bundle
The instrument goes on a MIDI track. The effect goes on the audio track the real instrument comes in on, so one track holds
both the sound and its editor. Both are in one bundle (`tSynthLibPluginSet`), so there is nothing more to install, and both have
the same parameters, presets, panel and saved state.

A product keeps one description, copies it with `synthlib_through_describe()`, lists the effect in its `do-plugin`'s
`MORE_AUDIO_UNITS`, and sets `on` in create() from `desc->isInstrument`. It offers the effect only where the instrument can be linked,
macOS so far.

The Audio Unit is an `aufx`, not an `aumf`: Logic offers an `aumf` on instrument tracks only. So as an Audio Unit it may be given no
notes; as a VST3 it takes them.

## 2. The sound
The input goes out unchanged, to the bit, with no latency, whatever the switches say. The engine still runs, into a spare buffer
and with no input: it is what takes in presets, program changes and automation, and with no notes it is asleep. A block
longer than the host promised passes the sound and skips the engine.

A mono input goes to both sides. The channels are copied from the last to the first, and a host may use one buffer for input
and output.
