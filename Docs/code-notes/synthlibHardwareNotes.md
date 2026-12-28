# synthlibHardwareNotes.c

A plug-in's Notes switch: what the host plays to the plug-in goes to its linked instrument as well, so one track does for
both. Off, nothing is sent, as a MIDI track may be playing the instrument already.

## 1. When it is sent
The callbacks only collect; `synthlib_hardware_notes_block()`, called with the block's audio, sends all of it at the times
hardwareLink notes §9 gives. A wrapper may bring notes and controls in any order before that; they are kept in the order of their time. Nothing is sent in an offline
render. The switch, the link and the port are judged on the main thread and reach the audio thread as one number, the
channel. A full list keeps its last 128 places for keys let go, so that none is left sounding.

## 2. Controls
Whichever parameters the table gives a MIDI control go out as that control, on a change only:
points at their places in the block, and a parameter set from any thread as the next block starts. Pressure on a single key goes
as channel pressure while that key is held, which every instrument takes.

## 3. Letting go
Switched off, moved to another channel, stopped or deleted: every held key is let go on the channel it was played on, the
sustain pedal is lifted and the bend put back to its centre. The port found stays in use until another look for it, so
that these still get there after the link has ended. A host that stops processing calls no block, so a
plug-in has to call `synthlib_hardware_notes_stop()` then, from its `setProcessing`.
