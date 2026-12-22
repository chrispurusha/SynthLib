# synthlibBetween.c - reading a sound between its samples

A Kaiser-windowed sinc of 32 samples, 512 phases, blended between the two nearest. At a whole position with the shared kernel the sample
itself is returned. A sound read faster than it was made (pitched up, or at a lower rate) needs a kernel of its own that keeps less of the
band, or what is above the new Nyquist folds back.
