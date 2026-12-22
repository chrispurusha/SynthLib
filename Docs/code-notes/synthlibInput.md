# synthlibInput.c - a host's side-chain at an engine's own rate

## 1. What it is for
An engine that runs at one rate of its own (synthlibResample) makes as many of its frames as a host's block needs, which
is seldom the same number twice. A side-chain comes at the host's rate, a block at a time. This keeps the host frames
not yet used, and gives the engine exactly the frames it is about to render, two channels. A mono side-chain is heard on
both. First users: Sn2Alike and TiAlike (2026-12-22). A plug-in whose engine runs at the host's rate needs none of this.

## 2. Never running out
The engine's count is rounded for each block, so it may ask for a little more than the block has brought: at most three
engine frames' worth. That much silence stands ahead of the first block, and nothing is ever missing after it. The
input's delay is that and the resampler's own (its notes §1): at 48 kHz about 1.1 ms, on top of the output's, which the
host already knows of.

## 3. When it is not wanted
Call it only while something plays the input, and `synthlib_input_reset()` when nothing does: the filter's memory would
otherwise start the next sound with the last one's end.
