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
// Notes: Docs/code-notes/synthlibTap.c.md - "// notes §k" refers there.

#include <math.h>
#include <string.h>

#include "synthlibTap.h"

#define MASK    (SYNTHLIB_TAP_LENGTH - 1)

void synthlib_tap_init(tSynthLibTap * tap, double rate) {
    memset(tap->ring, 0, sizeof(tap->ring));
    atomic_store(&tap->written, 0);
    atomic_store(&tap->peakL, 0.0f);
    atomic_store(&tap->peakR, 0.0f);
    atomic_store(&tap->period, 0.0f);
    atomic_store(&tap->rate, (float)rate);
    atomic_store(&tap->readAt, 0);
    tap->scopeLevel   = 0.0f;
    tap->scopeLevelAt = 0.0;
}

// notes §5: no panel has read the tap for a quarter of a second (closed, hidden or covered), so the audio
// thread need not fill it; the next read starts it again
static bool tap_unwatched(tSynthLibTap * tap, uint32_t at) {
    uint32_t idle = at - atomic_load_explicit(&tap->readAt, memory_order_relaxed);

    return (float)idle > (0.25f * atomic_load_explicit(&tap->rate, memory_order_relaxed));
}

static void tap_mark_read(const tSynthLibTap * tap) {
    tSynthLibTap * t = (tSynthLibTap *)tap;

    atomic_store_explicit(&t->readAt, atomic_load_explicit(&t->written, memory_order_relaxed), memory_order_relaxed);
}

static void raise_peak(_Atomic float * peak, float level) {
    float was = atomic_load_explicit(peak, memory_order_relaxed);

    while ((level > was) && !atomic_compare_exchange_weak(peak, &was, level)) {
    }
}

void synthlib_tap_write(tSynthLibTap * tap, const float * left, const float * right, uint32_t frames) {
    uint32_t at = atomic_load_explicit(&tap->written, memory_order_relaxed);
    float    peakL = 0.0f, peakR = 0.0f;

    if (tap_unwatched(tap, at)) {   // notes §5: the peaks still run, so a panel knows there is sound to show
        for (uint32_t i = 0; i < frames; i++) {
            peakL = fmaxf(peakL, fabsf(left[i]));
            peakR = fmaxf(peakR, fabsf((right != NULL) ? right[i] : left[i]));
        }

        raise_peak(&tap->peakL, peakL);
        raise_peak(&tap->peakR, peakR);
        return;
    }

    for (uint32_t i = 0; i < frames; i++) {
        float l = left[i], r = (right != NULL) ? right[i] : l;

        peakL                      = fmaxf(peakL, fabsf(l));
        peakR                      = fmaxf(peakR, fabsf(r));
        tap->ring[(at + i) & MASK] = 0.5f * (l + r);
    }

    atomic_store_explicit(&tap->written, at + frames, memory_order_release);
    raise_peak(&tap->peakL, peakL);
    raise_peak(&tap->peakR, peakR);
}

// notes §4
void synthlib_tap_write_interleaved(tSynthLibTap * tap, const float * frames, uint32_t count, uint32_t channels, uint32_t left, uint32_t right) {
    float    l[256], r[256];
    uint32_t done = 0;

    if ((frames == NULL) || (channels == 0)) {
        return;
    }
    left  = (left < channels) ? left : 0;
    right = (right < channels) ? right : left;

    while (done < count) {
        uint32_t n = ((count - done) < 256u) ? (count - done) : 256u;

        for (uint32_t i = 0; i < n; i++) {
            l[i] = frames[((done + i) * channels) + left];
            r[i] = frames[((done + i) * channels) + right];
        }

        synthlib_tap_write(tap, l, r, n);
        done += n;
    }
}

// notes §2
void synthlib_tap_note(tSynthLibTap * tap, double hz) {
    if (hz > 0.0) {
        atomic_store(&tap->period, (float)(atomic_load(&tap->rate) / hz));
    }
}

void synthlib_tap_take_peaks(tSynthLibTap * tap, float * left, float * right) {
    tap_mark_read(tap);
    *left  = atomic_exchange(&tap->peakL, 0.0f);
    *right = atomic_exchange(&tap->peakR, 0.0f);
}

bool synthlib_tap_sounding(const tSynthLibTap * tap) {
    tSynthLibTap * t = (tSynthLibTap *)tap;

    return (atomic_load(&t->peakL) > 1e-4f) || (atomic_load(&t->peakR) > 1e-4f);
}

uint32_t synthlib_tap_read(const tSynthLibTap * tap, float * out, uint32_t count) {
    uint32_t end = atomic_load_explicit(&((tSynthLibTap *)tap)->written, memory_order_acquire);

    tap_mark_read(tap);

    count = (count > (SYNTHLIB_TAP_LENGTH / 2)) ? (SYNTHLIB_TAP_LENGTH / 2) : count;   // notes §1: the writer has half the ring to lap into
    count = (count > end) ? end : count;

    for (uint32_t i = 0; i < count; i++) {
        out[i] = tap->ring[(end - count + i) & MASK];
    }

    return count;
}

int synthlib_held_notes_change(tSynthLibHeldNotes * notes, int note, bool on) {
    if ((note >= 0) && (note < 128)) {
        uint64_t bit = 1ull << (note & 63);

        notes->held[note >> 6] = on ? (notes->held[note >> 6] | bit) : (notes->held[note >> 6] & ~bit);
    }

    for (int n = 0; n < 128; n++) {
        if (notes->held[n >> 6] & (1ull << (n & 63))) {
            return n;
        }
    }

    return -1;
}
