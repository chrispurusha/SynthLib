# synthlibFpu.h

## 1. Denormals (2026-12-08)
A decaying filter, reverb or envelope ends in numbers too small for a normal float. On Intel, and under Rosetta, the
processor handles those in microcode, a hundred times slower, so a plug-in going quiet can cost more than one playing.
Every wrapper (VST2, VST3, AU) sets flush-to-zero for the length of its render call and puts the host's own mode back
before returning: the mode belongs to the host's thread, and other plug-ins in the same thread may want it otherwise.
On Intel the MXCSR gets FTZ and DAZ; on ARM the FZ bit of FPCR (64-bit) or FPSCR (32-bit, the MPC). Apple's ARM cores
handle denormals at full speed, so there it changes only results some 700 dB down. Integer paths (the firmware-exact
FIXED modes) are not touched.
