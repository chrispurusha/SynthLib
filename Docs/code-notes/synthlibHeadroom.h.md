# synthlibHeadroom - notes

## 1. Headroom
Every AllAlike plug-in plays under its instrument's own level, so a loud sound or a chord stays under a host's full
scale; the GLOBAL page's Headroom dial says how far: 0, -3, -6 (the default), -9, -12, -18, -24 or -30 dB (owner,
2026-12-13; until then a -6 / 0 dB switch). A product's parameter holds the step, 0-7; these turn it into dB and a
gain, so every product's dial means the same.

## 2. Clockwise raises the level (2026-12-21)

The dial ran from 0 dB at its left end down to -30 dB at its right, so turning it clockwise made the plug-in quieter,
the opposite of every other level control (owner). The steps now run -30, -24, -18, -12, -9, -6, -3, 0 dB, left to
right; the default is still -6 dB (step 5), and every product's labels and its own default (VoyAlike's -12 dB, step 3;
the MPC builds' 0 dB, the top) moved with it. A project stores the step, so one saved before this opens at the
mirrored setting (a saved -6 dB comes back at -18 dB, 0 dB at -30 dB): set Headroom again in those.
