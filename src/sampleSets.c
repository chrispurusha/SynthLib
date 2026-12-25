/*
 * SynthLib - sample sets: a drum's hits rendered ahead on a worker thread, held in memory, played at random.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If not, see
 * <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/sampleSets.c.md - "// notes §k" refers there.

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "sampleSets.h"

#define KEYS_PER_VOICE    (2 * 128)   // the alternate, then the velocity
#define RING              (1024)
#define REST_MS           (3)         // notes §1: the worker's wait when it has just finished, doubling
#define REST_MOST_MS      (50)        // to this while nothing moves
#define REST_OFF_MS       (500)       // with the sets off

typedef struct tSsetSet {
    uint32_t          sig;
    atomic_int        count;          // notes §4: grows as the worker adds to it
    bool              same;           // every render the same: one is all
    int               length[SSET_VARIANTS];
    float *           data[SSET_VARIANTS];
    size_t            bytes;
    atomic_int        refs;           // notes §3: hits still playing it
    uint64_t          retiredAt;      // the epoch when it left the table
    struct tSsetSet * next;           // the retired list
} tSsetSet;

struct tSset {
    int                voices, variants, maxLength, keys;
    size_t             budget;
    tSsetSig           sig;
    tSsetRender        render;
    void *             ctx;
    _Atomic(tSsetSet *) * entry;       // a set per voice, alternate and velocity, or NULL
    _Atomic uint64_t * used;           // notes §5: when each was last taken
    atomic_bool *      asked;          // a request in the ring, or rendering
    atomic_uint        ring[RING];     // notes §2: keys asked for, the audio thread's to write
    atomic_uint        ringIn, ringOut;
    _Atomic uint64_t   epoch;          // notes §3: odd inside a render
    _Atomic uint64_t   clock;
    _Atomic size_t     bytes;
    atomic_int         ready;
    atomic_bool        on, quit;
    bool               nearest;         // notes §8
    tSsetSet *         retired;         // the worker's
    float *            scratch;
    uint32_t           rng;
    pthread_t          thread;
    pthread_mutex_t    lock;            // for the wait alone: it guards nothing
    pthread_cond_t     wake;
    bool               threadOk;
};

static void set_free(tSsetSet * s) {
    for (int k = 0; k < atomic_load(&s->count); k++) {
        free(s->data[k]);
    }

    free(s);
}

static void retire(tSset * p, tSsetSet * s) {   // notes §3
    if (s == NULL) {
        return;
    }
    atomic_fetch_sub(&p->bytes, s->bytes);   // s->bytes counted as each render was added
    atomic_fetch_sub(&p->ready, 1);
    s->retiredAt = atomic_load(&p->epoch);
    s->next      = p->retired;
    p->retired   = s;
}

static void reclaim(tSset * p) {   // notes §3: free what no hit can still reach
    uint64_t    now = atomic_load(&p->epoch);
    tSsetSet ** at  = &p->retired;

    while (*at != NULL) {
        tSsetSet * s    = *at;
        bool       past = ((s->retiredAt & 1u) == 0) || (now > s->retiredAt);

        if (past && (atomic_load(&s->refs) == 0)) {
            *at = s->next;
            set_free(s);
        } else {
            at = &s->next;
        }
    }
}

static bool add_variant(tSset * p, tSsetSet * s, int key) {   // notes §4: one more render into a set; false when the settings moved
    int      voice = key / KEYS_PER_VOICE, alt = (key % KEYS_PER_VOICE) / 128, velocity = key % 128;
    int      k   = atomic_load(&s->count);
    uint32_t sig = 0;
    int      n   = p->render(p->ctx, voice, alt, velocity, p->scratch, p->maxLength, &sig);

    n            = (n < 1) ? 1 : n;

    if (k == 0) {   // before any hit can see the set
        s->sig = sig;
    } else if (sig != s->sig) {
        return false;
    }

    if ((k == 1) && (n == s->length[0]) && (memcmp(p->scratch, s->data[0], (size_t)n * sizeof(float)) == 0)) {
        s->same = true;   // the same every time, so one will do
        return true;
    }
    float *  d   = malloc((size_t)n * sizeof(float));

    if (d == NULL) {
        s->same = true;
        return true;
    }
    memcpy(d, p->scratch, (size_t)n * sizeof(float));
    s->data[k]   = d;
    s->length[k] = n;
    s->bytes    += (size_t)n * sizeof(float);
    atomic_fetch_add(&p->bytes, (size_t)n * sizeof(float));
    atomic_store_explicit(&s->count, k + 1, memory_order_release);
    return true;
}

static void render_set(tSset * p, int key) {   // notes §4: a set with its first render, published at once
    tSsetSet * s = calloc(1, sizeof(tSsetSet));

    if (s == NULL) {
        atomic_store(&p->asked[key], false);
        return;
    }

    if (!add_variant(p, s, key) || (atomic_load(&s->count) == 0)) {
        set_free(s);
        atomic_store(&p->asked[key], false);
        return;
    }
    atomic_fetch_add(&p->ready, 1);
    retire(p, atomic_exchange(&p->entry[key], s));
    atomic_store(&p->asked[key], false);
}

static bool grow(tSset * p) {   // notes §4: one more render for the set taken most lately that wants one
    int        best = -1;
    uint64_t   when = 0;

    for (int k = 0; k < p->keys; k++) {
        tSsetSet * s = atomic_load(&p->entry[k]);

        if ((s != NULL) && !s->same && (atomic_load(&s->count) < p->variants) && (atomic_load(&p->used[k]) >= when)) {
            when = atomic_load(&p->used[k]);
            best = k;
        }
    }

    if (best < 0) {
        return false;
    }
    tSsetSet * s    = atomic_load(&p->entry[best]);

    if (!add_variant(p, s, best)) {   // moved: a fresh set in its place
        atomic_store(&p->asked[best], true);
        render_set(p, best);
    }
    return true;
}

static void evict(tSset * p) {   // notes §5: the least recently taken first
    while (atomic_load(&p->bytes) > p->budget) {
        int      oldest = -1;
        uint64_t when   = UINT64_MAX;

        for (int k = 0; k < p->keys; k++) {
            if ((atomic_load(&p->entry[k]) != NULL) && (atomic_load(&p->used[k]) < when)) {
                when   = atomic_load(&p->used[k]);
                oldest = k;
            }
        }

        if (oldest < 0) {
            return;
        }
        retire(p, atomic_exchange(&p->entry[oldest], NULL));
    }
}

static void rest(tSset * p, int ms) {   // notes §1: until asked, or ms
    struct timespec until;

    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += (long)ms * 1000000L;

    if (until.tv_nsec >= 1000000000L) {
        until.tv_nsec -= 1000000000L;
        until.tv_sec++;
    }
    pthread_mutex_lock(&p->lock);

    if (!atomic_load(&p->quit) && (atomic_load(&p->ringOut) == atomic_load(&p->ringIn))) {
        pthread_cond_timedwait(&p->wake, &p->lock, &until);
    }
    pthread_mutex_unlock(&p->lock);
}

static void * worker(void * arg) {   // notes §1
    tSset * p    = arg;
    int     idle = REST_MS;

    while (!atomic_load(&p->quit)) {
        if (!atomic_load(&p->on)) {
            reclaim(p);
            rest(p, REST_OFF_MS);
            continue;
        }
        bool busy = false;

        while (atomic_load(&p->ringOut) != atomic_load(&p->ringIn)) {   // the hits asked for
            unsigned key = atomic_load(&p->ring[atomic_load(&p->ringOut) % RING]);

            atomic_fetch_add(&p->ringOut, 1u);
            render_set(p, (int)key);
            busy = true;

            if (atomic_load(&p->quit) || !atomic_load(&p->on)) {
                break;
            }
        }

        if (!busy) {
            busy = grow(p);
        }

        if (!busy) {   // notes §4: a set whose voice has moved since, freshest first
            int      stale = -1;
            uint64_t when  = 0;

            for (int k = 0; k < p->keys; k++) {
                tSsetSet * s = atomic_load(&p->entry[k]);

                if ((s != NULL) && !atomic_load(&p->asked[k]) && (s->sig != p->sig(p->ctx, k / KEYS_PER_VOICE)) && (atomic_load(&p->used[k]) >= when)) {
                    when  = atomic_load(&p->used[k]);
                    stale = k;
                }
            }

            if (stale >= 0) {
                atomic_store(&p->asked[stale], true);
                render_set(p, stale);
                busy = true;
            }
        }
        evict(p);
        reclaim(p);

        if (busy) {
            idle = REST_MS;
        } else {
            rest(p, idle);
            idle = (idle * 2 < REST_MOST_MS) ? idle * 2 : REST_MOST_MS;
        }
    }
    return NULL;
}

tSset * sset_create(int voices, int variants, int maxLength, size_t budget, tSsetSig sig, tSsetRender render, void * ctx) {
    tSset * p = calloc(1, sizeof(tSset));

    if (p == NULL) {
        return NULL;
    }
    p->voices    = voices;
    p->variants  = (variants < 1) ? 1 : ((variants > SSET_VARIANTS) ? SSET_VARIANTS : variants);
    p->maxLength = maxLength;
    p->keys      = voices * KEYS_PER_VOICE;
    p->budget    = budget;
    p->sig       = sig;
    p->render    = render;
    p->ctx       = ctx;
    p->rng       = 0x9e3779b9u;
    pthread_mutex_init(&p->lock, NULL);
    pthread_cond_init(&p->wake, NULL);
    p->entry     = calloc((size_t)p->keys, sizeof(*p->entry));
    p->used      = calloc((size_t)p->keys, sizeof(*p->used));
    p->asked     = calloc((size_t)p->keys, sizeof(*p->asked));
    p->scratch   = malloc((size_t)maxLength * sizeof(float));

    if ((p->entry == NULL) || (p->used == NULL) || (p->asked == NULL) || (p->scratch == NULL) || (pthread_create(&p->thread, NULL, worker, p) != 0)) {
        sset_free(p);
        return NULL;
    }
    p->threadOk  = true;
    return p;
}

void sset_free(tSset * p) {
    if (p == NULL) {
        return;
    }

    if (p->threadOk) {
        pthread_mutex_lock(&p->lock);
        atomic_store(&p->quit, true);
        pthread_cond_signal(&p->wake);
        pthread_mutex_unlock(&p->lock);
        pthread_join(p->thread, NULL);
    }
    pthread_cond_destroy(&p->wake);
    pthread_mutex_destroy(&p->lock);

    for (int k = 0; (p->entry != NULL) && (k < p->keys); k++) {
        tSsetSet * s = atomic_load(&p->entry[k]);

        if (s != NULL) {
            set_free(s);
        }
    }

    while (p->retired != NULL) {
        tSsetSet * s = p->retired;

        p->retired = s->next;
        set_free(s);
    }
    free(p->entry);
    free(p->used);
    free(p->asked);
    free(p->scratch);
    free(p);
}

void sset_enable(tSset * p, bool on) {
    if (p != NULL) {
        if (atomic_exchange(&p->on, on) != on) {
            pthread_cond_signal(&p->wake);
        }
    }
}

bool sset_enabled(const tSset * p) {
    return (p != NULL) && atomic_load(&p->on);
}

void sset_block(tSset * p, bool inside) {   // notes §3
    if (p != NULL) {
        atomic_fetch_add(&p->epoch, 1u);
        (void)inside;
    }
}

static void ask(tSset * p, int key) {   // notes §2: the ring's one writer
    if (!atomic_exchange(&p->asked[key], true)) {
        unsigned in = atomic_load(&p->ringIn);

        if (in - atomic_load(&p->ringOut) < RING) {
            atomic_store(&p->ring[in % RING], (unsigned)key);
            atomic_store(&p->ringIn, in + 1u);
            pthread_cond_signal(&p->wake);   // notes §1: without the lock
        } else {
            atomic_store(&p->asked[key], false);
        }
    }
}

void sset_nearest(tSset * p, bool on) {
    if (p != NULL) {
        p->nearest = on;
    }
}

void sset_ask(tSset * p, int voice, int alt, int velocity) {
    if ((p != NULL) && (voice >= 0) && (voice < p->voices)) {
        ask(p, voice * KEYS_PER_VOICE + ((alt != 0) ? 128 : 0) + (velocity & 127));
    }
}

static tSsetSet * nearest_set(tSset * p, int key) {   // notes §8: the same sound at the velocity closest, its settings of a moment ago or not
    int first = key - (key % 128);

    for (int away = 0; away < 128; away++) {
        for (int side = -1; side <= 1; side += 2) {
            int        at = key + away * side;
            tSsetSet * s  = ((at >= first) && (at < first + 128)) ? atomic_load(&p->entry[at]) : NULL;

            if (s != NULL) {
                return s;
            }
        }
    }

    return NULL;
}

bool sset_take(tSset * p, int voice, int alt, int velocity, uint32_t sig, int avoid, tSsetHit * hit, int * variant) {   // notes §2
    if ((p == NULL) || !atomic_load_explicit(&p->on, memory_order_relaxed) || (voice < 0) || (voice >= p->voices)) {
        return false;
    }
    int        key   = voice * KEYS_PER_VOICE + ((alt != 0) ? 128 : 0) + (velocity & 127);
    tSsetSet * s     = atomic_load(&p->entry[key]);

    atomic_store_explicit(&p->used[key], atomic_fetch_add_explicit(&p->clock, 1u, memory_order_relaxed) + 1u, memory_order_relaxed);

    if ((s == NULL) || (s->sig != sig)) {
        ask(p, key);
        s = p->nearest ? nearest_set(p, key) : NULL;

        if (s == NULL) {
            return false;
        }
    }
    atomic_fetch_add(&s->refs, 1);
    int        count = atomic_load_explicit(&s->count, memory_order_acquire);

    p->rng     ^= p->rng << 13;
    p->rng     ^= p->rng >> 17;
    p->rng     ^= p->rng << 5;
    int        k     = (count > 1) ? (int)(p->rng % (uint32_t)(count - ((avoid >= 0) && (avoid < count) ? 1 : 0))) : 0;

    if ((count > 1) && (avoid >= 0) && (avoid < count) && (k >= avoid)) {   // notes §2: never the one just played
        k++;
    }
    hit->data   = s->data[k];
    hit->length = s->length[k];
    hit->set    = s;
    *variant    = k;
    return true;
}

void sset_release(tSset * p, void * set) {
    (void)p;

    if (set != NULL) {
        atomic_fetch_sub(&((tSsetSet *)set)->refs, 1);
    }
}

size_t sset_bytes(const tSset * p) {
    return (p == NULL) ? 0 : atomic_load(&p->bytes);
}

int sset_ready(const tSset * p) {
    return (p == NULL) ? 0 : atomic_load(&p->ready);
}

// ---- A voice's record - notes §6 -------------------------------------------------------------------------------

static uint32_t row_hash(uint32_t set, const double * v) {   // FNV-1a over what the voice was given
    uint32_t        h = 2166136261u ^ set;
    const uint8_t * b = (const uint8_t *)v;

    for (size_t i = 0; i < SSET_ROW * sizeof(double); i++) {
        h = (h ^ b[i]) * 16777619u;
    }

    return (h == 0) ? 1u : h;
}

void sset_row_put(tSsetRow * r, int at, const double * x, int n, uint32_t set) {
    atomic_fetch_add(&r->seq, 1u);
    memcpy(&r->v[at], x, (size_t)n * sizeof(double));
    r->set |= set;
    r->sig  = row_hash(r->set, r->v);
    atomic_fetch_add(&r->seq, 1u);
}

bool sset_row_read(tSsetRow * r, uint32_t * set, uint32_t * sig, double * v) {
    for (int tries = 0; tries < 64; tries++) {
        unsigned a = atomic_load(&r->seq);

        if (a & 1u) {
            continue;
        }
        *set = r->set;
        *sig = r->sig;
        memcpy(v, r->v, sizeof(r->v));
        atomic_thread_fence(memory_order_acquire);

        if (atomic_load(&r->seq) == a) {
            return true;
        }
    }

    return false;
}

uint32_t sset_row_sig(tSsetRow * r) {
    uint32_t set, sig;
    double   v[SSET_ROW];

    return sset_row_read(r, &set, &sig, v) ? sig : 0u;
}

// ---- A sound's playback - notes §7 -----------------------------------------------------------------------------

static void play_stop(tSset * p, tSsetPlay * y) {
    sset_release(p, y->set);
    y->data = NULL;
    y->set  = NULL;
}

bool sset_sound_start(tSset * p, tSsetSound * s, int voice, int alt, int velocity, uint32_t sig, float cutFade) {
    tSsetHit h;
    int      k;

    if (!sset_take(p, voice, alt, velocity, sig, s->last, &h, &k)) {
        return false;
    }

    if (s->play[1].data != NULL) {
        play_stop(p, &s->play[1]);
    }
    s->play[1]        = s->play[0];
    s->play[1].fade   = cutFade;
    s->play[0].data   = h.data;
    s->play[0].set    = h.set;
    s->play[0].length = h.length;
    s->play[0].pos    = 0;
    s->play[0].gain   = 1.0f;
    s->play[0].fade   = 1.0f;
    s->last           = (int8_t)k;
    return true;
}

float sset_sound_step(tSset * p, tSsetSound * s, bool * more) {
    float out = 0.0f;

    for (int k = 0; k < 2; k++) {
        tSsetPlay * y = &s->play[k];

        if (y->data != NULL) {
            out     += y->data[y->pos++] * y->gain;
            y->gain *= y->fade;

            if ((y->pos >= y->length) || (y->gain < 1e-6f)) {
                play_stop(p, y);
            } else {
                *more = true;
            }
        }
    }

    return out;
}

void sset_sound_fade(tSsetSound * s, float fade) {
    s->play[0].fade = fade;
    s->play[1].fade = fade;
}

void sset_sound_cut(tSset * p, tSsetSound * s) {
    for (int k = 0; k < 2; k++) {
        if (s->play[k].data != NULL) {
            play_stop(p, &s->play[k]);
        }
    }
}

