# synthlibTap.c

## 1. A tap (2026-12-12)

One point in a plug-in's signal that its panel can look at: the audio thread writes each block, the panel reads
whenever it draws, and neither waits for the other. The ring keeps the mono sum (enough for an oscilloscope); the
peaks of each side are kept as atomics, raised by the writer and taken (exchanged with zero) by the reader, so a
meter sees every peak since its last frame however long that was.

There is no lock. The reader copies the newest samples behind the write count, and asks for at most half the ring,
so the writer can run a whole block ahead without lapping what is being copied. A torn read can only happen if the
panel stalls for more than half the ring's length mid-copy, and costs one wrong frame of the trace.

## 2. The note's period

`synthlib_tap_note()` gives the oscilloscope a period to look for: samples per cycle of the lowest key held. The
plug-in calls it from its note callbacks. It is a hint, not the answer - the oscillators may be detuned, an octave
away, or synced - which is why the drawing searches near it and its multiples (meterView notes §3). The last
period stays after the keys are let go, so a release is still drawn steady.

## 3. The lowest key held

128 bits, one per key; each change returns the lowest set, or -1 when none is.

## 4. Interleaved

`synthlib_tap_write_interleaved()` takes a device's interleaved buffer and the two channels that are left and right
(G2Alike's CoreAudio output, whose channels are chosen in its settings), a short run at a time. A channel past the
count falls back to the first.

## 5. Nobody watching, no work (2026-12-12, CT)
A panel reads its taps only while it draws, and a panel draws only while its window is open and on screen
(synthlibPanelView stops its timer when the view is hidden, closed or covered). Every read stamps `readAt` with the
count written so far. When a quarter of a second of samples has been written with no read, the writers return at
once: no copying into the ring. The peaks still run (one compare a sample), because a panel that draws only when
something changes needs them to know there is sound worth a frame: `synthlib_tap_sounding()` peeks at them. Without
that, G2Alike's top bar, which draws on events and meter changes only, let its scope go unread for a quarter of a
second under a steady sound, the ring stopped, and the scope vanished until something else asked for a frame. The
next read stamps `readAt` again, and writing starts on the following block - the first frame after a panel reopens
may show the scope from when it closed, the next is live.
