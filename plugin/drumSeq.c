/*
 * SynthLib - a drum machine's step sequencer: the pattern, its timing on the host's clock, its saved forms.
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
// Notes: Docs/code-notes/drumSeq.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "midiFileWrite.h"
#include "drumSeq.h"

#define NORMAL_V       (100)         // notes §5: the engines' normal step
#define SOFT_V         (64)
#define ACCENT_ONE     (0.7)         // one accent, the step's or the row's; both reach the top
#define GRACE_SHARE    (0.55)        // a flam's first hit against its main one
#define EDGE           (1e-7)        // samples: an event exactly on a sample lands on it
#define JUMP_BACK      (0.01)        // quarters: a host's position this far back is a relocation, not jitter
#define TEMPO          (120.0)       // until the host gives one
#define STATE_MAGIC    "DSQ1"
#define CLIP_NOTE      (MFW_PPQ / 8) // a hit's note in a clip, a 1/32 at most
#define CLIP_EVENTS    (8192)

static const double kScaleQuarters[eDsScales] = {0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0};

// ---- The pattern ------------------------------------------------------------------------------------------------

void dseq_clear(tDsPattern * p) {
    memset(p, 0, sizeof(*p));
    memset(p->last, DSEQ_STEPS - 1, sizeof(p->last));
    p->chain = 1;
}

uint16_t dseq_silent(uint16_t mutes, uint16_t solos) {   // notes §9
    return (uint16_t)(mutes | ((solos != 0) ? (uint16_t) ~solos : 0u));
}

int dseq_velocity(uint8_t s, bool total, double accent) {   // notes §5
    int n = ((s & DS_ACCENT) ? 1 : 0) + (total ? 1 : 0);

    if (n == 0) {
        return (ds_level(s) == eDsSoft) ? SOFT_V : NORMAL_V;
    }
    return NORMAL_V + (int)lround(27.0 * fmin(fmax(accent, 0.0), 1.0) * ((n == 1) ? ACCENT_ONE : 1.0));
}

double dseq_step_quarters(int scale) {
    return kScaleQuarters[((scale < 0) || (scale >= eDsScales)) ? eDsScale16 : scale];
}

static int chain_list(uint8_t chain, int list[DSEQ_VARIATIONS]) {   // the variations played, in order
    int m = 0;

    for (int v = 0; v < DSEQ_VARIATIONS; v++) {
        if (chain & (1u << v)) {
            list[m++] = v;
        }
    }

    if (m == 0) {
        list[m++] = 0;
    }
    return m;
}

typedef void (*tHitFn)(void * ctx, int track, double at, int velocity);

typedef struct {   // a track's timing, notes §3-§5
    double step, delay, flam;
    int    len, m, list[DSEQ_VARIATIONS];
} tTrackTime;

static void track_time(const tDsPattern * p, const tDsKnobs * k, double tempo, int i, tTrackTime * t) {
    int    scale   = (p->scale[i] > 0) ? p->scale[i] - 1 : k->scale;
    double shuffle = (p->shuffle[i] > 0) ? p->shuffle[i] : k->shuffle;

    scale    = ((scale < 0) || (scale >= eDsScales)) ? eDsScale16 : scale;
    shuffle  = fmin(fmax(shuffle, 50.0), 75.0);
    t->step  = kScaleQuarters[scale];
    t->delay = ((scale == eDsScale16) || (scale == eDsScale32)) ? (shuffle / 100.0 - 0.5) * 2.0 * t->step : 0.0;
    t->flam  = fmax(k->flamMs, 0.0) / 1000.0 * tempo / 60.0;
    t->len   = 1 + (p->last[i] % DSEQ_STEPS);
    t->m     = chain_list(p->chain, t->list);
}

static void place(const tTrackTime * t, long n, int * v, int * s) {   // step n of the track's time, from quarter 0
    long cycle = (long)t->m * t->len, k = n % cycle;

    k  = (k < 0) ? k + cycle : k;
    *v = t->list[k / t->len];
    *s = (int)(k % t->len);
}

static void track_hits(const tDsPattern * p, const tDsKnobs * k, double tempo, int i, double lo, double hi, tHitFn fn, void * ctx) {
    tTrackTime t;

    track_time(p, k, tempo, i, &t);
    long       first = (long)floor((lo - t.flam) / t.step) - 1, end = (long)floor(hi / t.step) + 1;

    for (long n = first; n <= end; n++) {   // notes §4, §5
        int     v, s;

        place(&t, n, &v, &s);
        uint8_t st   = p->step[v][i][s];

        if (ds_level(st) == eDsOff) {
            continue;
        }
        bool    odd  = (n % 2) != 0;
        double  at   = n * t.step + (odd ? t.delay : 0.0);
        double  span = odd ? t.step - t.delay : t.step + t.delay;
        int     vel  = dseq_velocity(st, (p->accent[v] >> s) & 1u, k->accent);
        int     hits = ds_hits(st);

        if ((st & DS_FLAM) && (at - t.flam > lo) && (at - t.flam <= hi)) {
            fn(ctx, i, at - t.flam, (int)fmax(1.0, lround(vel * GRACE_SHARE)));
        }

        for (int j = 0; j < hits; j++) {
            double h = at + j * span / hits;

            if ((h > lo) && (h <= hi)) {
                fn(ctx, i, h, vel);
            }
        }
    }
}

// ---- Playing - notes §7 -----------------------------------------------------------------------------------------

void dseq_init(tDseq * q, int tracks) {
    dseq_clear(&q->live);
    q->tracks  = (tracks > DSEQ_TRACKS) ? DSEQ_TRACKS : tracks;
    q->tempo   = TEMPO;
    q->doneTo  = -INFINITY;
    q->expect  = NAN;
    q->hostRan = false;
    q->free    = false;
    atomic_store(&q->running, false);

    for (int i = 0; i < DSEQ_TRACKS; i++) {
        atomic_store(&q->shownStep[i], -1);
        atomic_store(&q->shownVar[i], 0);
    }
}

typedef struct {         // a run of the block's samples on one stretch of the timeline
    uint32_t from, to;
    double   origin, at; // a (fractional) sample of the block and its position, quarters
    bool     reset;      // a jump: nothing has played here yet
} tSegment;

typedef struct {
    tDsEvent * events;
    int        count, max;
    double     origin, at, spq;
    uint32_t   from, to;
} tCollect;

static void collect(void * ctx, int track, double at, int velocity) {
    tCollect * c = ctx;
    double     x = ceil(c->origin + (at - c->at) * c->spq - EDGE);
    uint32_t   o = (x < c->from) ? c->from : ((x >= c->to) ? c->to - 1 : (uint32_t)x);

    if (c->count < c->max) {
        c->events[c->count++] = (tDsEvent){
            o, (uint8_t)track, (uint8_t)((velocity > 127) ? 127 : velocity)
        };
    }
}

static void segment(tDseq * q, const tSegment * g, const tDsKnobs * k, double spq, tCollect * c) {
    double lo = g->at + ((double)g->from - 1.0 - g->origin + EDGE) / spq;
    double hi = g->at + ((double)g->to - 1.0 - g->origin + EDGE) / spq;

    if (g->to <= g->from) {
        return;
    }

    if (!g->reset) {   // notes §7: from where the last block ended, so jitter neither repeats nor drops a hit
        lo = q->doneTo;
    }
    c->origin = g->origin;
    c->at     = g->at;
    c->from   = g->from;
    c->to     = g->to;

    for (int i = 0; (i < q->tracks) && (hi > lo); i++) {
        if (!((k->silent >> i) & 1u)) {
            track_hits(&q->live, k, q->tempo, i, lo, hi, collect, c);
        }
    }

    q->doneTo = hi;
}

static void show(tDseq * q, const tDsKnobs * k, double at, bool running) {   // where each track is, for the panel
    atomic_store(&q->running, running);

    for (int i = 0; i < DSEQ_TRACKS; i++) {
        tTrackTime t;
        int        v = 0, s = -1;

        if (running && (i < q->tracks)) {
            track_time(&q->live, k, q->tempo, i, &t);
            place(&t, (long)floor(at / t.step + 1e-9), &v, &s);
        }
        atomic_store(&q->shownStep[i], s);
        atomic_store(&q->shownVar[i], v);
    }
}

int dseq_block(tDseq * q, const tSynthLibTransport * tr, bool sync, const tDsKnobs * k, int command, uint32_t frames, double rate,
               tDsEvent * events, int max) {
    tSegment g[2];
    int      n = 0, cmd = command & 0xff;
    uint32_t cmdAt = (uint32_t)command >> 8;
    double   spq, endAt = 0.0;
    bool     hostPlays;

    if ((tr != NULL) && tr->valid && tr->tempoValid && (tr->tempo > 0.0)) {
        q->tempo = tr->tempo;   // the host's always; the last it gave once it stops
    }
    spq       = rate * 60.0 / q->tempo;
    hostPlays = (tr != NULL) && tr->valid && tr->playing && tr->musicTimeValid;
    cmdAt     = (cmdAt >= frames) ? ((frames > 0) ? frames - 1 : 0) : cmdAt;

    if ((cmd >= 3) && (cmd < 3 + DSEQ_VARIATIONS)) {   // notes §6: a variation alone
        q->live.chain = (uint8_t)(1u << (cmd - 3));
    }

    if (sync && hostPlays) {   // notes §7: the host's clock
        double at = tr->projectTimeMusic, end = at + frames / spq;
        bool   reset = !q->hostRan || isnan(q->expect) || (at < q->expect - JUMP_BACK) || (at > q->expect + JUMP_BACK);

        q->free    = false;

        if (tr->cycleActive && tr->cycleValid && (tr->cycleEndMusic > tr->cycleStartMusic) && (at < tr->cycleEndMusic) && (end > tr->cycleEndMusic + 1e-9)) {
            double   b  = (tr->cycleEndMusic - at) * spq;   // notes §7: a loop's end inside the block
            uint32_t sb = (uint32_t)ceil(b - EDGE);

            g[n++]    = (tSegment){
                0, sb, 0.0, at, reset
            };
            g[n++]    = (tSegment){
                sb, frames, b, tr->cycleStartMusic, true
            };
            q->expect = tr->cycleStartMusic + (frames - b) / spq;
        } else {
            g[n++]    = (tSegment){
                0, frames, 0.0, at, reset
            };
            q->expect = end;
        }
        q->hostRan = true;
    } else {
        uint32_t stop = frames;

        if (q->hostRan) {   // the host stopped, and so do we
            q->hostRan = false;
            q->free    = false;
        }
        q->expect = NAN;

        if (cmd == 1) {
            q->free   = true;
            q->freeAt = 0.0;
            g[n++]    = (tSegment){
                cmdAt, frames, cmdAt, 0.0, true
            };
        } else if (q->free) {
            stop   = (cmd == 2) ? cmdAt : frames;
            g[n++] = (tSegment){
                0, stop, 0.0, q->freeAt, false
            };
        }

        if (q->free) {
            q->freeAt += (frames - (double)g[0].origin) / spq;
            q->free    = (cmd != 2);
        }
    }
    tCollect c = {events, 0, max, 0.0, 0.0, spq, 0, 0};

    for (int s = 0; s < n; s++) {
        segment(q, &g[s], k, spq, &c);
        endAt = g[s].at + ((double)frames - g[s].origin) / spq;
    }

    for (int a = 1; a < c.count; a++) {   // by offset, each track's in time
        tDsEvent e = events[a];
        int      b = a - 1;

        for ( ; (b >= 0) && (events[b].offset > e.offset); b--) {
            events[b + 1] = events[b];
        }

        events[b + 1] = e;
    }

    show(q, k, endAt, (n > 0) && (sync && hostPlays ? true : q->free));
    return c.count;
}

// ---- In a plug-in - notes §8 ------------------------------------------------------------------------------------

void dsq_init(tDsPlug * p, int tracks) {
    pthread_mutex_init(&p->lock, NULL);
    dseq_init(&p->seq, tracks);
    p->shown     = p->seq.live;
    p->chainSeen = p->shown.chain;
    atomic_store(&p->dirty, false);
    atomic_store(&p->command, 0);
    p->knobs     = (tDsKnobs){
        eDsScale16, 50.0, 20.0, 0.5, 0
    };
}

void dsq_free(tDsPlug * p) {
    pthread_mutex_destroy(&p->lock);
}

int dsq_block(tDsPlug * p, const tSynthLibTransport * tr, bool sync, const tDsKnobs * k, uint32_t frames, double rate, tDsEvent * events, int max) {
    int command = atomic_exchange(&p->command, 0), n;

    if (atomic_load(&p->dirty) && (pthread_mutex_trylock(&p->lock) == 0)) {   // never waits for the editor
        p->seq.live  = p->shown;
        p->chainSeen = p->shown.chain;
        atomic_store(&p->dirty, false);
        pthread_mutex_unlock(&p->lock);
    }
    p->knobs = *k;
    n        = dseq_block(&p->seq, tr, sync, k, command, frames, rate, events, max);

    if ((p->seq.live.chain != p->chainSeen) && (pthread_mutex_trylock(&p->lock) == 0)) {   // a variation key, shown on the tab
        p->shown.chain = p->seq.live.chain;
        p->chainSeen   = p->seq.live.chain;
        pthread_mutex_unlock(&p->lock);
    }
    return n;
}

bool dsq_key(tDsPlug * p, uint8_t key, uint32_t offset) {   // notes §6
    int cmd = 0;

    if ((key >= DSEQ_KEY_FIRST) && (key < DSEQ_KEY_FIRST + DSEQ_VARIATIONS)) {
        cmd = 3 + (key - DSEQ_KEY_FIRST);
    } else if (key == DSEQ_KEY_START) {
        cmd = 1;
    } else if (key == DSEQ_KEY_STOP) {
        cmd = 2;
    }

    if (cmd != 0) {
        atomic_store(&p->command, (int)((offset & 0xffffffu) << 8) | cmd);
    }
    return cmd != 0;
}

tDsPattern * dsq_lock(tDsPlug * p) {
    pthread_mutex_lock(&p->lock);
    return &p->shown;
}

void dsq_unlock(tDsPlug * p, bool changed) {
    if (changed) {
        atomic_store(&p->dirty, true);
    }
    pthread_mutex_unlock(&p->lock);
}

void dsq_play(tDsPlug * p, bool start) {
    atomic_store(&p->command, start ? 1 : 2);
}

size_t dsq_get_state(tDsPlug * p, void * out, size_t len) {   // notes §11
    size_t need = 4 + sizeof(tDsPattern);

    if ((out != NULL) && (len >= need)) {
        memcpy(out, STATE_MAGIC, 4);
        memcpy((uint8_t *)out + 4, dsq_lock(p), sizeof(tDsPattern));
        dsq_unlock(p, false);
    }
    return need;
}

void dsq_set_state(tDsPlug * p, const void * data, size_t len) {   // anything else holds no pattern
    tDsPattern * pattern = dsq_lock(p);

    if ((data != NULL) && (len == 4 + sizeof(tDsPattern)) && (memcmp(data, STATE_MAGIC, 4) == 0)) {
        memcpy(pattern, (const uint8_t *)data + 4, sizeof(tDsPattern));
    } else {
        dseq_clear(pattern);
    }
    pattern->chain = (pattern->chain == 0) ? 1 : pattern->chain;
    dsq_unlock(p, true);
}

// ---- A preset's lines - notes §10 -------------------------------------------------------------------------------

void dseq_write(const tDsPattern * p, FILE * f) {
    fprintf(f, "seq chain %d\n", p->chain);

    for (int i = 0; i < DSEQ_TRACKS; i++) {
        if ((p->last[i] != DSEQ_STEPS - 1) || (p->scale[i] != 0) || (p->shuffle[i] != 0)) {
            fprintf(f, "seq track %d %d %d %d\n", i, p->last[i], p->scale[i], p->shuffle[i]);
        }
    }

    for (int v = 0; v < DSEQ_VARIATIONS; v++) {
        if (p->accent[v] != 0) {
            fprintf(f, "seq accent %d %04x\n", v, p->accent[v]);
        }

        for (int i = 0; i < DSEQ_TRACKS; i++) {
            char hex[2 * DSEQ_STEPS + 1];
            bool any = false;

            for (int s = 0; s < DSEQ_STEPS; s++) {
                snprintf(&hex[2 * s], 3, "%02x", p->step[v][i][s]);
                any = any || (p->step[v][i][s] != 0);
            }

            if (any) {
                fprintf(f, "seq steps %d %d %s\n", v, i, hex);
            }
        }
    }
}

bool dseq_read_line(tDsPattern * p, const char * line) {
    int  a, b, c, d;
    char hex[2 * DSEQ_STEPS + 2];

    if (strncmp(line, "seq ", 4) != 0) {
        return false;
    }

    if (sscanf(line, "seq chain %d", &a) == 1) {
        p->chain = (uint8_t)(((a & 0xff) == 0) ? 1 : (a & 0xff));
    } else if ((sscanf(line, "seq track %d %d %d %d", &a, &b, &c, &d) == 4) && (a >= 0) && (a < DSEQ_TRACKS)) {
        p->last[a]    = (uint8_t)((b < 0) ? 0 : ((b >= DSEQ_STEPS) ? DSEQ_STEPS - 1 : b));
        p->scale[a]   = (uint8_t)(((c < 0) || (c > eDsScales)) ? 0 : c);
        p->shuffle[a] = (uint8_t)(((d < 50) || (d > 75)) ? 0 : d);
    } else if ((sscanf(line, "seq accent %d %x", &a, (unsigned *)&b) == 2) && (a >= 0) && (a < DSEQ_VARIATIONS)) {
        p->accent[a] = (uint16_t)b;
    } else if ((sscanf(line, "seq steps %d %d %33s", &a, &b, hex) == 3) && (a >= 0) && (a < DSEQ_VARIATIONS) && (b >= 0) && (b < DSEQ_TRACKS)) {
        for (int s = 0; (s < DSEQ_STEPS) && (hex[2 * s] != 0) && (hex[2 * s + 1] != 0); s++) {
            char two[3] = {hex[2 * s], hex[2 * s + 1], 0};

            p->step[a][b][s] = (uint8_t)strtoul(two, NULL, 16);
        }
    }
    return true;
}

// ---- The pattern as a clip - notes §12 --------------------------------------------------------------------------

typedef struct {
    tMfwEvent *     ev;
    size_t          n;
    const uint8_t * keys;
    uint32_t        end;
} tClip;

static void clip_hit(void * ctx, int track, double at, int velocity) {
    tClip *  c    = ctx;
    uint32_t tick = (uint32_t)lround(at * MFW_PPQ);

    if ((at >= 0.0) && (tick < c->end) && (c->n + 2 <= CLIP_EVENTS)) {
        c->ev[c->n++] = (tMfwEvent){
            tick, 0x99, c->keys[track], (uint8_t)((velocity > 127) ? 127 : velocity)
        };
        c->ev[c->n++] = (tMfwEvent){
            tick + CLIP_NOTE, 0x89, c->keys[track], 0
        };
    }
}

bool dsq_midi(tDsPlug * p, const uint8_t * keys, const char * path, const char * name) {
    static tMfwEvent ev[CLIP_EVENTS];   // the editor's thread only
    tDsPattern       pat = *dsq_lock(p);
    tDsKnobs         k   = p->knobs;
    double           tempo = p->seq.tempo, length = 0.0;
    tClip            c   = {ev, 0, keys, 0};

    dsq_unlock(p, false);

    for (int i = 0; i < p->seq.tracks; i++) {   // the longest track's pass through the chain, to a whole beat
        tTrackTime t;

        track_time(&pat, &k, tempo, i, &t);
        length = (!((k.silent >> i) & 1u) && (t.m * t.len * t.step > length)) ? t.m * t.len * t.step : length;
    }

    c.end = (uint32_t)(ceil(length - 1e-9) * MFW_PPQ);

    for (int i = 0; i < p->seq.tracks; i++) {
        size_t from = c.n;

        if ((k.silent >> i) & 1u) {
            continue;
        }
        track_hits(&pat, &k, tempo, i, -1e-9, c.end / (double)MFW_PPQ, clip_hit, &c);

        for (size_t a = from + 2; a < c.n; a += 2) {   // a note ends where the track's next begins
            for (size_t b = from; b < c.n; b += 2) {
                if ((ev[b].tick < ev[a].tick) && (ev[b + 1].tick > ev[a].tick)) {
                    ev[b + 1].tick = ev[a].tick;
                }
            }
        }
    }

    for (size_t a = 1; a < c.n; a += 2) {   // the clip's last notes end with it
        ev[a].tick = (ev[a].tick > c.end) ? c.end : ev[a].tick;
    }

    return (c.end > 0) && mfw_write(path, ev, c.n, tempo, c.end, name);
}
