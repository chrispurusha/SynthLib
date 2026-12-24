# synthlibIdle.c

A host opens a project without opening any window, and the panel's 30 Hz sync runs only while one is drawn. What must
happen anyway - a linked instrument given the project's sound - runs from here: one timer on the main run loop for all
of a plug-in's instances, made with the first and ended with the last. On the main thread because the ports, the claim
and the parameter edits belong to it.

`synthlib_idle_remove()` takes the same lock as a tick, so once it returns the instance may be freed. The lock is
recursive, as a tick may add or remove. Call remove first in destroy(). A host that never runs the main run loop (an
offline renderer) gets no ticks, and nothing is sent, which is right there.

macOS only: the other systems have no link to an instrument yet.
