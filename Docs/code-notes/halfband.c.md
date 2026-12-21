# halfband.c

A half-band low-pass that halves a signal's rate, for voices run at twice the host's rate (88.2 or 96 kHz for a host at
44.1 or 48 kHz). First users the x0x drum machines' circuit voices (2026-12-21), whose solvers want the higher rate.

## 1. The filter

139 taps (4k + 3, so the end taps are not zero), a sinc at a quarter of the input rate under a Kaiser window, beta 10.06
for 100 dB. Every other tap is zero but the middle one, so an output costs 70 multiplies. Measured at 88.2 kHz in:
flat to 20 kHz (within 0.01 dB), -100 dB at 24.1 kHz, the first frequency that folds onto 20 kHz, and further down above.
Its delay is 69 input samples, 34.5 output; `HALFBAND_LATENCY` reports 34.

The taps are designed once, on the first `hb_reset()`; a filter is its 278-float history and nothing else.
