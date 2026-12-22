# synthlibFft.c - a real Fourier transform in plain C

One source for every platform: nothing here is Apple's, so a sound comes out the same on each.

## 1. The complex transform

Stockham's: each stage reads one pair of arrays and writes the other, so there is no reordering at the end and every inner loop runs
straight through memory, which the compiler turns into vector code. Four points at a time, and a last pass of two where the length is
not a power of four. The factors of each stage are laid out one after another as they are read.

Measured on an M4 (2026-12-22), forward and back: 512 points 0.5 us, 1024 1.0, 2048 2.2, 4096 4.7, 8192 10.0; Apple's vDSP takes 1.0, 1.4,
2.2, 3.3 and 6.0 for the same. The two agree to -134 dB or better.

## 2. The real one

2^order real samples go through as half as many complex ones, even samples real and odd imaginary, and are taken apart after. The
inverse is the forward transform with real and imaginary exchanged on the way in and out.
