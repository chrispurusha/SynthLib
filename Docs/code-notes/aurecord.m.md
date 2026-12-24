# Notes for `tools/aurecord.m`

What the code points at with `// notes §k`. How to use the tool is in [../aurecord.md](../aurecord.md).

## §1 One block, one picture
The block is as long as one picture, so sound and film cannot drift. Notes carry their offset into the block.

## §2 The pre-roll
Twelve blocks are rendered and thrown away before the score starts. Several of the instruments lose a setting made before their
first block (seen 2026-12-24), so a score's settings at time 0 would do nothing. The plug-in's clock runs on through the pre-roll;
the transport and the score start after it.

## §3 Letting the window draw
The editors repaint on a 30 Hz timer, and only while the window server says they are visible. That news arrives as an event, so the
loop has to take events from the application, not just run the run loop: with the run loop alone every picture is blank. 36 ms is a
little over one repaint.

## §4 The picture
`CGWindowListCreateImage` is marked unavailable in the current SDK but still works, and the replacement is asynchronous and needs a
stream for each window. It is looked up by name.

## §5 Leaving
`_exit()`, because the editor's timers and Metal layer have no window to close in an orderly way, and the files are already written.
