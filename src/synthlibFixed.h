/*
 * SynthLib - common library for synthesizer editor applications.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/synthlibHeadroom.h.md - "// notes §k" refers there.
// Notes: Docs/code-notes/synthlibFixed.h.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_FIXED_H__
#define __SYNTHLIB_FIXED_H__

#include <math.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SYNTHLIB_Q23         (8388608.0)
#define SYNTHLIB_WORD_MAX    (8388607)
#define SYNTHLIB_WORD_MIN    (-8388608)
#define SYNTHLIB_ACC_ONE     (INT64_C(1) << 47)

typedef int32_t   tSynthLibWord;    // notes §1: 24 bits, 1.0 = 2^23
typedef int64_t   tSynthLibAcc;     // notes §1: 56 bits, 1.0 = 2^47

static inline tSynthLibWord synthlib_word_limit(int64_t x) {
    return (x > SYNTHLIB_WORD_MAX) ? SYNTHLIB_WORD_MAX : ((x < SYNTHLIB_WORD_MIN) ? SYNTHLIB_WORD_MIN : (tSynthLibWord)x);
}

static inline tSynthLibWord synthlib_word(double x) {
    return synthlib_word_limit((int64_t)llround(x * SYNTHLIB_Q23));
}

static inline double synthlib_word_value(tSynthLibWord w) {
    return (double)w / SYNTHLIB_Q23;
}

// notes §2: a word into an accumulator
static inline tSynthLibAcc synthlib_acc(tSynthLibWord w) {
    return (tSynthLibAcc)w * (INT64_C(1) << 24);
}

// notes §2: the accumulator keeps 56 bits; a left shift drops what passes the top
static inline tSynthLibAcc synthlib_acc_wrap(tSynthLibAcc a) {
    return (tSynthLibAcc)((uint64_t)a << 8) >> 8;
}

static inline tSynthLibAcc synthlib_asl(tSynthLibAcc a, int n) {
    return synthlib_acc_wrap((tSynthLibAcc)((uint64_t)a << n));
}

// notes §3: two words multiply as fractions, so the product is doubled
static inline tSynthLibAcc synthlib_mul(tSynthLibWord a, tSynthLibWord b) {
    return ((tSynthLibAcc)a * (tSynthLibAcc)b) * 2;
}

// notes §4: moving an accumulator out limits it, then keeps the top word
static inline tSynthLibWord synthlib_move(tSynthLibAcc a) {
    if (a >= SYNTHLIB_ACC_ONE) {
        return SYNTHLIB_WORD_MAX;
    }

    if (a < -SYNTHLIB_ACC_ONE) {
        return SYNTHLIB_WORD_MIN;
    }
    return (tSynthLibWord)(a >> 24);
}

// notes §5: convergent rounding to a word, for mpyr; the low word is cleared
static inline tSynthLibAcc synthlib_round(tSynthLibAcc acc) {
    int64_t word = acc >> 24;
    int64_t rest = acc & 0xFFFFFF;

    if ((rest > 0x800000) || ((rest == 0x800000) && ((word & 1) != 0))) {
        word++;
    }
    return (tSynthLibAcc)word * (INT64_C(1) << 24);
}

// notes §5: rounded and moved out in one - the rounded word, limited
static inline tSynthLibWord synthlib_round_word(tSynthLibAcc acc) {
    return synthlib_word_limit(synthlib_round(acc) >> 24);
}

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_FIXED_H__
