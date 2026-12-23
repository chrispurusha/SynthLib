# synthlibTails - notes

A preset change moves every value under whatever still sounds, so a ringing note turns into the new preset half way
through. A plug-in with this keeps two voices (or engines, or circuits): the change hands the sounding one over as the
tail, which finishes with the values it had, and the other starts at rest with the new ones. First users: 101Alike,
303Alike, 808Alike and 909Alike (2026-12-22). PpgAlike has the same thing written out in its own `wvPlugin.c`.
`synthlibSwapFade` is the cheaper answer: a short dip in the output instead of a second voice.

## 1. The two threads

From the panel, `synthlib_tails_begin()` runs on the main thread before the first value moves (`slpb_set_around()`) and
waits up to 100 ms for the audio thread, which looks at `wanted` at the start of a block, puts the old sound aside and
calls `start`. A host that is not playing never answers, and the values then move as they always did.

A program change is already on the audio thread: it asks `ready`, and takes the tail as the first value moves.

## 2. One tail at a time

A second change while a tail still sounds makes `ready` false and fades that tail over 5 ms; the change follows in the
next block or two. So nothing is rendered ahead of time and two voices are always enough.

A tail is over when every channel has stayed under -100 dB for the time the caller gives, which has to be longer than
the longest gap in the sound: an echo's, for a plug-in with a delay.

A plug-in that finds nothing sounding calls `none` in place of `start`: the change goes ahead with no tail. One that
knows when each of its voices has finished (808Alike, 909Alike) drops them one by one, and turns the tail off itself
after the last, so it gives an endless silence time and never waits on this one.
