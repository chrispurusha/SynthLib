# synthlibFixed.h notes

24-bit fixed-point arithmetic: 24-bit words and 56-bit accumulators, the arithmetic of the digital
instruments the Alikes reproduce. A product's Fixed arithmetic runs its converted stages through
this, word for word; its Float arithmetic is the same laws in doubles. Moved here 2026-12-16 from
TiAlike's `tiFixed.h` and Nl3Alike's `nl3Fixed.h`, which were the same arithmetic written twice;
this is the superset of the two, with each function's result unchanged. A product's own constants
(TiAlike's voice level on full scale, `TI_FIXED_UNIT`) stay in that product.

## 1. The units
A word is a fraction of full scale, 1.0 = 2^23. An accumulator holds 56 bits, 1.0 = 2^47: a word
sits in its middle 24 bits, with 24 below it and 8 above for headroom.

## 2. Words into accumulators
A word moved into an accumulator fills the middle, the low part cleared and the top extended by the
sign. A left shift keeps 56 bits; anything shifted past the top is lost.

## 3. Multiplying
Two words multiply as fractions, so the product is doubled (TiAlike's `ti_mac`).

## 4. Moving out
An accumulator moved to a word is limited first - beyond +-1 it gives the largest word of that sign -
then the middle 24 bits are kept, truncating towards minus infinity.

## 5. Rounding
A rounded multiply rounds convergently: exact halves go to the even word. `synthlib_round()` keeps
the accumulator, its low word cleared (Nl3Alike's `nl3_round`); `synthlib_round_word()` moves the
rounded result out as a limited word (TiAlike's `ti_round`).
