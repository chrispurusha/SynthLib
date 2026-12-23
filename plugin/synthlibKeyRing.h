/*
 * SynthLib - notes played on a drawn panel's keys, on their way to the audio thread.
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
// One writer, the panel; one reader, the audio thread. Notes: Docs/code-notes/synthlibFrontPanel.md §9
#ifndef SYNTHLIB_KEY_RING_H
#define SYNTHLIB_KEY_RING_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#define SYNTHLIB_KEY_RING    (64)

typedef struct {
    uint16_t         slot[SYNTHLIB_KEY_RING];   // note << 8 | velocity 0-127
    _Atomic uint32_t written, taken;
} tSynthLibKeyRing;

// velocity 0..1; 0 lets the key go
static inline void synthlib_key_ring_put(tSynthLibKeyRing * r, int note, double velocity) {
    uint32_t at = atomic_load_explicit(&r->written, memory_order_relaxed);

    if ((note < 0) || (note > 127) || ((at - atomic_load_explicit(&r->taken, memory_order_acquire)) >= SYNTHLIB_KEY_RING)) {
        return;
    }
    r->slot[at % SYNTHLIB_KEY_RING] = (uint16_t)((note << 8) | (int)(velocity * 127.0));
    atomic_store_explicit(&r->written, at + 1u, memory_order_release);
}

static inline bool synthlib_key_ring_take(tSynthLibKeyRing * r, uint8_t * note, float * velocity) {
    uint32_t at = atomic_load_explicit(&r->taken, memory_order_relaxed);

    if (at == atomic_load_explicit(&r->written, memory_order_acquire)) {
        return false;
    }
    *note     = (uint8_t)(r->slot[at % SYNTHLIB_KEY_RING] >> 8);
    *velocity = (float)(r->slot[at % SYNTHLIB_KEY_RING] & 127) / 127.0f;
    atomic_store_explicit(&r->taken, at + 1u, memory_order_release);
    return true;
}

#endif // SYNTHLIB_KEY_RING_H
