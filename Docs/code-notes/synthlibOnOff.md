# synthlibOnOff.h - notes

A plug-in switched off and on, without a click: the host's own bypass, and a host that simply stops calling and
starts again. One small state per instance, used by the VST3 and Audio Unit wrappers. 10 ms each way.

## 1. A pause
A host that switches a plug-in off may just stop calling it. There is no call left to fade out in, but the way back
can fade in: when a block comes after more than four blocks (at least 50 ms) of nothing, or after the host said it
was starting again, the output rises from 0 over 10 ms.

Not faded:
- the first block of all - there is nothing to come back to, and the first note keeps its attack;
- a bounce, where the time between calls means nothing;
- a block whose place on the timeline carries straight on from the last: a busy machine was late, nothing stopped;
- a first sample under 1e-4: the plug-in starts from silence, or its attack begins later in the block.

## 2. Bypass
`synthlib_on_off_runs()` before the plug-in's block, `synthlib_on_off_apply()` after it. While the fade is going the
plug-in runs and its output is mixed with the input behind it (an effect) or with nothing (an instrument, and any
extra output bus). Once it is all the way off the plug-in is not run at all. `apply` returns true for the one block
that finished the fade out, which is when a wrapper silences the voices. The state opens settled: a project saved
bypassed is silent from its first sample.

## 3. The input behind it
Kept in a ring as long as the plug-in's latency plus a block, and read that much late, so bypassing does not shift
the track and the crossfade is of two lined-up signals. It is copied before the plug-in runs, because a host may use
one buffer for input and output. Allocated when the plug-in is made active; a host that never does gets silence.

## 4. The input fades too
An effect's delay lines keep what was in them when it stopped, and `reset()` need not clear them. Coming back, the old
sound in the line would run into the new one mid-wave: a step inside the effect, after the output's own fade had let
it through (ModAlike's was five times the signal's own slope). So the main input falls and rises with the output: what
stays in the line ends at nothing and what follows starts from nothing. The input behind it, in the crossfade, is not
touched. A copy, because the host's buffer is not ours to change.
