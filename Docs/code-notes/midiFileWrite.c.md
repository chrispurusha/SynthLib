# midiFileWrite.c

A Standard MIDI File of one track, for a sequencer's pattern dragged out of a plug-in's editor onto a host's track
as a clip (SynthLib's panel view, `dragOut`).

## 1. The file

Format 0, one track, 96 ticks a beat; a track name (the clip's), the tempo the pattern was playing at and 4/4, the
events, and the end-of-track at `endTick`, which a host takes as the clip's length, so a pattern that ends in rests
still loops at its bar. The events are sorted first, keeping the order of those at one tick except that note-offs
come first, then controllers, then note-ons: a note that ends where the next begins, or a controller meant for the
note it shares a tick with, arrives in time.

## 2. Where it is written

The system's temporary folder, under the product's name, as `<product> <pattern>.mid` with anything a file name
cannot hold replaced. A host copies a dropped MIDI file into its clip, so the file is not needed after the drop;
the next drag of the same pattern writes over it.
