# audioFile.c

Audio files read into memory, and a resampler for them. Plain C, no platform. First user: 909Alike (its hats' and
cymbals' samples). OneShot's `osSample.c` and UltraAlike have readers of their own that could move here.

## 1. Reading

`audio_file_load()` takes WAV (integer PCM at 8, 16, 24 and 32 bits, float at 32 and 64, plain or extensible) and AIFF or
AIFF-C (integer PCM, `sowt`, `fl32`, `fl64`). The result is mono, full scale 1.0: the first two channels are averaged,
the rest left out. A sample that is not a finite number becomes 0. A file is at most 256 MB, and what lies past
`maxSeconds` is not read.

## 2. Resampling

`audio_resample()` is a Kaiser-windowed sinc, cut at the lower of the two rates' half; equal rates give an exact copy.
Checked 2026-12-21 with a 1 kHz sine in 14 files (every format above, mono and stereo, 22.05 to 192 kHz) brought to 96
and 88.2 kHz: the level within 0.0001, the phase within 0.0001 rad, the length exact, and the error at or below each
format's own rounding (-92 dB at 16 bits, -111 dB or lower at 24 and 32). Damaged and empty files are refused.
