/*
 * SynthLib - a mono step sequencer locked to the host's position: the pattern, its timing, and the plug-in's side.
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
// Notes: Docs/code-notes/monoSeq.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "midiFileWrite.h"
#include "monoSeq.h"

#define SAMPLE_SLOP    (1e-6)   // notes §2: of a sample, so a time on a sample lands on it

// ---- The pattern - notes §1 -------------------------------------------------------------------------------------

void mseq_var_clear(tMseqVar * v) {
    memset(v, 0, sizeof(*v));

    for (int i = 0; i < MSEQ_STEPS; i++) {
        v->step[i].note = MSEQ_NOTE_CLEAR;
    }

    v->last = MSEQ_STEPS;
}

void mseq_pattern_clear(tMseqPattern * p) {
    memset(p, 0, sizeof(*p));

    for (int v = 0; v < MSEQ_VARIATIONS; v++) {
        mseq_var_clear(&p->var[v]);
    }

    p->chain = 1;
}

double mseq_step_beats(int stepLength) {   // notes §3
    static const double kBeats[eMseqStepCount] = {0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125};

    return kBeats[(stepLength < 0) ? 0 : ((stepLength >= eMseqStepCount) ? eMseqStepCount - 1 : stepLength)];
}

void mseq_pattern_write(const tMseqPattern * p, FILE * f) {   // notes §7
    static const char kGate[3] = {'r', 'n', 't'};

    for (int v = 0; v < MSEQ_VARIATIONS; v++) {
        fprintf(f, "seq %c %d %d", 'A' + v, p->var[v].last, (p->chain >> v) & 1);

        for (int i = 0; i < MSEQ_STEPS; i++) {
            const tMseqStep * s = &p->var[v].step[i];

            fprintf(f, " %d%c%s%s", s->note, kGate[(s->gate > eMseqTie) ? 0 : s->gate], s->accent ? "a" : "", s->slide ? "s" : "");
        }

        fprintf(f, "\n");
    }
}

bool mseq_pattern_read_line(tMseqPattern * p, const char * line) {
    char         letter;
    int          last, play, used;
    const char * at;
    tMseqVar *   v;

    if (  (strncmp(line, "seq ", 4) != 0) || (sscanf(line + 4, "%c %d %d%n", &letter, &last, &play, &used) != 3)
       || (letter < 'A') || (letter >= 'A' + MSEQ_VARIATIONS)) {
        return false;
    }
    v        = &p->var[letter - 'A'];

    if (letter == 'A') {   // the first line: the chain is the lines' own
        p->chain = 0;
    }
    v->last  = (uint8_t)((last < 1) ? 1 : ((last > MSEQ_STEPS) ? MSEQ_STEPS : last));
    p->chain = (uint8_t)(play ? (p->chain | (1u << (letter - 'A'))) : (p->chain & ~(1u << (letter - 'A'))));
    at       = line + 4 + used;

    for (int i = 0; i < MSEQ_STEPS; i++) {
        char * end;
        long   note = strtol(at, &end, 10);

        if (end == at) {
            break;
        }
        v->step[i] = (tMseqStep){
            (uint8_t)((note < 0) ? 0 : ((note > 127) ? 127 : note)), eMseqRest, 0, 0
        };

        for ( ; (*end != 0) && (*end != ' ') && (*end != '\n'); end++) {
            switch (*end) {
                case 'n': v->step[i].gate   = eMseqNote;
                    break;
                case 't': v->step[i].gate   = eMseqTie;
                    break;
                case 'a': v->step[i].accent = 1;
                    break;
                case 's': v->step[i].slide  = 1;
                    break;
                default:
                    break;
            }
        }

        at         = end;
    }

    return true;
}

// ---- The parameters - notes §9 ----------------------------------------------------------------------------------

const char *const kMseqOffOn[2]                  = {"Off", "On"};
const char *const kMseqStepNames[eMseqStepCount] = {"1/8", "1/8T", "1/16", "1/16T", "1/32"};
const char *const kMseqModeNames[eMseqModes]     = {"Forward", "Reverse", "Ping-pong", "Random"};
const char *const kMseqKeysNames[2]              = {"Play", "Transpose"};

static int pick(double n, int top) {
    long v = lround(n * top);

    return (v < 0) ? 0 : ((v > top) ? top : (int)v);
}

bool mseq_param_text(int which, double n, char * out, size_t len) {
    switch (which) {
        case eMseqPSync:
        case eMseqPControl:   snprintf(out, len, "%s", kMseqOffOn[pick(n, 1)]);
            return true;

        case eMseqPStep:      snprintf(out, len, "%s", kMseqStepNames[pick(n, eMseqStepCount - 1)]);
            return true;

        case eMseqPSwing:     snprintf(out, len, "%d %%", 50 + pick(n, 25));
            return true;

        case eMseqPMode:      snprintf(out, len, "%s", kMseqModeNames[pick(n, eMseqModes - 1)]);
            return true;

        case eMseqPKeys:      snprintf(out, len, "%s", kMseqKeysNames[pick(n, 1)]);
            return true;

        case eMseqPTranspose: snprintf(out, len, "%+d st", pick(n, 48) - 24);
            return true;

        default:              return false;
    }
}

void mseq_knobs_from(tMseqKnobs * k, double step, double swing, double mode, double transpose) {
    k->stepLength = pick(step, eMseqStepCount - 1);
    k->swing      = 0.5 + pick(swing, 25) / 100.0;
    k->mode       = pick(mode, eMseqModes - 1);
    k->transpose  = pick(transpose, 48) - 24;
}

// ---- Where a step falls - notes §3 ------------------------------------------------------------------------------

static int64_t floor_div(int64_t a, int64_t b) {
    int64_t d = a / b;

    return ((a % b != 0) && ((a < 0) != (b < 0))) ? d - 1 : d;
}

static double step_start(const tMseq * s, int64_t g) {   // ppq of grid step g: pairs, the second swung late
    double  q    = s->beats;
    int64_t pair = floor_div(g, 2);

    return (double)pair * 2.0 * q + ((g - pair * 2) ? 2.0 * q * s->knobs.swing : 0.0);
}

static double step_length(const tMseq * s, int64_t g) {
    return 2.0 * s->beats * ((g & 1) ? 1.0 - s->knobs.swing : s->knobs.swing);
}

static int64_t first_step(const tMseq * s, double ppq, double bps) {   // notes §2: the first to land at or after ppq
    int64_t g = floor_div((int64_t)floor(ppq / s->beats), 2) * 2 - 2;

    while ((step_start(s, g) - ppq) / bps - SAMPLE_SLOP <= -1.0) {
        g++;
    }
    return g;
}

// ---- Where a step is in the pattern - notes §4 ------------------------------------------------------------------

typedef struct {
    int     var, idx;
    int64_t cycle;
} tPos;

static unsigned chain_of(const tMseq * s, const tMseqPattern * p) {
    if ((s->force >= 0) && (s->force < MSEQ_VARIATIONS)) {
        return 1u << s->force;
    }
    return (p->chain != 0) ? p->chain : 1u;
}

static int length_of(const tMseqPattern * p, int v) {
    int n = p->var[v].last;

    return (n < 1) ? 1 : ((n > MSEQ_STEPS) ? MSEQ_STEPS : n);
}

static tPos locate(const tMseq * s, const tMseqPattern * p, int64_t g) {   // as if the chain had run from ppq 0
    unsigned chain = chain_of(s, p);
    int64_t  total = 0, r;
    tPos     at    = {0, 0, 0};

    for (int v = 0; v < MSEQ_VARIATIONS; v++) {
        total += ((chain >> v) & 1u) ? length_of(p, v) : 0;
    }

    at.cycle = floor_div(g, total);
    r        = g - at.cycle * total;

    for (int v = 0; v < MSEQ_VARIATIONS; v++) {
        if (((chain >> v) & 1u) && (r < length_of(p, v))) {
            at.var = v;
            at.idx = (int)r;
            break;
        }
        r -= ((chain >> v) & 1u) ? length_of(p, v) : 0;
    }

    return at;
}

static tPos advance(const tMseq * s, const tMseqPattern * p, tPos at) {   // one step on, the chain as it is now
    unsigned chain = chain_of(s, p);

    if (++at.idx < length_of(p, at.var)) {
        return at;
    }
    at.idx = 0;

    for (int v = at.var + 1; v < MSEQ_VARIATIONS; v++) {
        if ((chain >> v) & 1u) {
            at.var = v;
            return at;
        }
    }

    for (int v = 0; v < MSEQ_VARIATIONS; v++) {
        if ((chain >> v) & 1u) {
            at.var = v;
            break;
        }
    }

    at.cycle++;
    return at;
}

static tPos position(const tMseq * s, const tMseqPattern * p, int64_t g) {
    tPos now = {s->var, s->idx, s->cycle};

    if (s->have && (g == s->g)) {
        return now;
    }
    return (s->have && (g == s->g + 1)) ? advance(s, p, now) : locate(s, p, g);
}

static uint32_t mix32(uint64_t x) {   // notes §4: an integer hash, the same step for the same place
    uint32_t h = (uint32_t)(x ^ (x >> 32)) + 0x9E3779B9u;

    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

static int order(const tMseq * s, const tMseqPattern * p, tPos at, int64_t g) {   // notes §4: the step a place plays
    int n = length_of(p, at.var);

    switch (s->knobs.mode) {
        case eMseqReverse:  return n - 1 - at.idx;

        case eMseqPingPong: return (at.cycle & 1) ? n - 1 - at.idx : at.idx;

        case eMseqRandom:   return (int)(mix32((uint64_t)g) % (uint32_t)n);

        default:            return at.idx;
    }
}

// ---- The scheduler - notes §2 -----------------------------------------------------------------------------------

void mseq_init(tMseq * s) {
    memset(s, 0, sizeof(*s));
    s->knobs     = (tMseqKnobs){
        eMseqStep16, 0.5, eMseqForward, 0
    };
    s->beats     = mseq_step_beats(eMseqStep16);
    s->tempo     = 120.0;
    s->force     = -1;
    s->shownStep = -1;
}

static void emit(tMseq * s, uint32_t at, bool on, uint8_t note, bool accent, bool slide) {
    if (s->evCount < MSEQ_EVENTS) {
        s->ev[s->evCount++] = (tMseqEvent){
            at, on ? 1u : 0u, note, accent ? 1u : 0u, slide ? 1u : 0u
        };
    }
}

static void gate_off(tMseq * s, uint32_t at) {
    if (s->sounding) {
        emit(s, at, false, s->note, false, false);
    }
    s->sounding = false;
    s->slideOn  = false;
}

static void play_step(tMseq * s, const tMseqPattern * p, int64_t g, uint32_t at) {   // notes §5
    tPos              here = position(s, p, g);
    tPos              then = advance(s, p, here);
    const tMseqStep * st   = &p->var[here.var].step[order(s, p, here, g)];
    const tMseqStep * nx   = &p->var[then.var].step[order(s, p, then, g + 1)];
    bool              hold = (nx->gate == eMseqTie) || (st->slide && (nx->gate == eMseqNote));
    double            off  = hold ? INFINITY : step_start(s, g) + step_length(s, g) / 2.0;
    int               note = st->note + s->knobs.transpose;

    s->have      = true;
    s->g         = g;
    s->var       = here.var;
    s->idx       = here.idx;
    s->cycle     = here.cycle;
    s->shownVar  = here.var;
    s->shownStep = order(s, p, here, g);
    note         = (note < 0) ? 0 : ((note > 127) ? 127 : note);

    if ((st->gate == eMseqRest) || ((st->gate == eMseqTie) && !s->sounding)) {
        gate_off(s, at);
        return;
    }

    if (st->gate == eMseqNote) {
        bool slide = s->sounding && s->slideOn;

        if (s->sounding && !slide) {   // a note held for a tie that is no longer there: start again
            gate_off(s, at);
        }
        emit(s, at, true, (uint8_t)note, st->accent != 0, slide);
        s->note     = (uint8_t)note;
        s->sounding = true;
    }
    s->offAt     = off;
    s->slideOn   = st->slide && (nx->gate == eMseqNote);
}

static void relocate(tMseq * s, double ppq, uint32_t at, bool silence) {
    if (silence) {
        gate_off(s, at);
    }
    s->have = false;
    s->next = first_step(s, ppq, s->bps);
}

static void run_span(tMseq * s, const tMseqPattern * p, uint32_t a, uint32_t b, double pa) {   // samples [a, b)
    double last = (double)(b - 1 - a);

    while (s->evCount < MSEQ_EVENTS - 2) {
        double   tStep = s->running ? step_start(s, s->next) : INFINITY;
        double   tOff  = s->sounding ? s->offAt : INFINITY;
        bool     isOff = tOff <= tStep;
        double   t     = isOff ? tOff : tStep;
        double   n;

        if (!isfinite(t)) {
            break;
        }
        n = ceil((t - pa) / s->bps - SAMPLE_SLOP);

        if (n > last) {
            break;
        }
        uint32_t at    = a + (uint32_t)((n < 0.0) ? 0.0 : n);

        if (isOff) {
            gate_off(s, at);
        } else {
            play_step(s, p, s->next, at);
            s->next++;
        }
    }
}

void mseq_begin(tMseq * s, const tMseqPattern * p, const tMseqKnobs * k, const tSynthLibTransport * tr, double rate, uint32_t frames, bool sync) {
    bool   host  = (tr != NULL) && tr->valid && tr->playing && tr->musicTimeValid;
    double beats = mseq_step_beats(k->stepLength);
    int    moved = (beats != s->beats) ? 1 : 0;

    (void)p;

    if ((tr != NULL) && tr->valid && tr->tempoValid && (tr->tempo > 0.0)) {
        s->tempo = tr->tempo;   // the host's always; the last it gave once it stops
    }
    s->knobs       = *k;
    s->knobs.swing = (k->swing < 0.5) ? 0.5 : ((k->swing > 0.75) ? 0.75 : k->swing);
    s->beats       = beats;
    s->bps         = s->tempo / 60.0 / ((rate > 0.0) ? rate : 48000.0);
    s->evCount     = 0;
    s->segCount    = 1;
    s->cursor      = 0;

    if (host) {
        double p0   = tr->projectTimeMusic;
        int    jump = moved;

        if (!s->hostWas) {   // the host starts
            s->running = s->running || sync;
            jump       = 2;
        } else if (fabs(p0 - s->expect) > 1.5 * s->bps) {
            jump = 2;
        }
        s->freeRun = false;
        s->seg[0]  = (tMseqSeg){
            0, p0, jump
        };

        if (  tr->cycleActive && tr->cycleValid && (tr->cycleEndMusic > tr->cycleStartMusic) && (p0 < tr->cycleEndMusic)
           && (p0 + frames * s->bps > tr->cycleEndMusic)) { // notes §2: a loop that wraps inside the block
            double n = ceil((tr->cycleEndMusic - p0) / s->bps - SAMPLE_SLOP);

            if ((n > 0.0) && (n < frames)) {
                s->seg[1]   = (tMseqSeg){
                    (uint32_t)n, tr->cycleStartMusic + (p0 + n * s->bps - tr->cycleEndMusic), 2
                };
                s->segCount = 2;
            }
        }
        s->expect  = s->seg[s->segCount - 1].ppq + (frames - s->seg[s->segCount - 1].from) * s->bps;
        s->hostWas = true;
        return;
    }

    if (s->hostWas) {   // the host stops
        if (sync) {
            s->running = false;
        } else if (s->running) {
            s->freeRun = true;
            s->freePpq = s->expect;
        }
    }
    s->hostWas = false;
    s->seg[0]  = (tMseqSeg){
        0, s->freePpq, moved
    };

    if (!s->freeRun) {
        s->running = false;
        gate_off(s, 0);   // notes §2: a note held for a tie or a slide has no end of its own
    }
}

static double ppq_at(tMseq * s, uint32_t sample) {
    int i = s->segCount - 1;

    while ((i > 0) && (s->seg[i].from > sample)) {
        i--;
    }
    return s->seg[i].ppq + (sample - s->seg[i].from) * s->bps;
}

void mseq_run_to(tMseq * s, const tMseqPattern * p, uint32_t sample) {
    while (s->cursor < sample) {
        int      i = s->segCount - 1;
        uint32_t end;

        while ((i > 0) && (s->seg[i].from > s->cursor)) {
            i--;
        }
        end       = ((i + 1 < s->segCount) && (s->seg[i + 1].from < sample)) ? s->seg[i + 1].from : sample;

        if ((s->seg[i].jump != 0) && (s->cursor == s->seg[i].from)) {
            relocate(s, s->seg[i].ppq, s->cursor, s->seg[i].jump == 2);
            s->seg[i].jump = 0;
        }
        run_span(s, p, s->cursor, end, ppq_at(s, s->cursor));
        s->cursor = end;
    }
}

void mseq_end(tMseq * s, uint32_t frames) {
    if (s->freeRun) {
        s->freePpq = ppq_at(s, frames);
    }
}

void mseq_start(tMseq * s, const tMseqPattern * p, uint32_t sample) {   // notes §5
    mseq_run_to(s, p, sample);

    if (s->hostWas) {   // in time with the host: from the next step
        s->running = true;
        relocate(s, ppq_at(s, sample), sample, false);
        return;
    }
    gate_off(s, sample);
    s->running  = true;
    s->freeRun  = true;
    s->segCount = 1;
    s->seg[0]   = (tMseqSeg){
        sample, 0.0, 0
    };
    s->have     = false;
    s->next     = 0;
}

void mseq_stop(tMseq * s, uint32_t sample) {
    s->running   = false;
    s->freeRun   = false;
    s->shownStep = -1;
    gate_off(s, sample);
}

void mseq_force(tMseq * s, int variation) {
    s->force = ((variation >= 0) && (variation < MSEQ_VARIATIONS)) ? variation : -1;
}

// ---- The plug-in's side - notes §6 ------------------------------------------------------------------------------

void mseqp_init(tMseqPlug * p) {
    pthread_mutex_init(&p->lock, NULL);
    mseq_pattern_clear(&p->shown);
    p->live    = p->shown;
    p->tempo   = 120.0;
    p->lastKey = -1;
    mseq_init(&p->seq);
    atomic_store(&p->shownStep, -1);
}

void mseqp_free(tMseqPlug * p) {
    pthread_mutex_destroy(&p->lock);
}

tMseqPattern * mseqp_lock(tMseqPlug * p) {
    pthread_mutex_lock(&p->lock);
    return &p->shown;
}

void mseqp_unlock(tMseqPlug * p, bool changed) {
    if (changed) {
        p->shown.chain = (p->shown.chain == 0) ? 1 : p->shown.chain;
        atomic_store(&p->dirty, true);
    }
    pthread_mutex_unlock(&p->lock);
}

void mseqp_now(tMseqPlug * p, bool * running, int * step, int * variation) {   // a frame may be a step behind
    *running   = atomic_load(&p->running);
    *step      = atomic_load(&p->shownStep);
    *variation = atomic_load(&p->shownVar);
}

void mseqp_play(tMseqPlug * p, bool start) {
    atomic_store(&p->play, start ? 1 : 2);
}

void mseqp_chain_edited(tMseqPlug * p) {
    atomic_store(&p->forceReq, 1);
}

void mseqp_begin(tMseqPlug * p, const tMseqKnobs * k, const tSynthLibTransport * tr, double rate, uint32_t frames, bool sync, int keysMode) {
    int        cmd = atomic_exchange(&p->play, 0);
    tMseqKnobs now = *k;

    if (atomic_load(&p->dirty) && (pthread_mutex_trylock(&p->lock) == 0)) {   // never waits for the editor
        p->live = p->shown;
        atomic_store(&p->dirty, false);
        pthread_mutex_unlock(&p->lock);
    }

    if (atomic_exchange(&p->forceReq, 0) != 0) {
        mseq_force(&p->seq, -1);
    }

    if (keysMode != eMseqKeysTranspose) {   // back to playing: the pattern as written
        p->keyTranspose = 0;
    }
    now.transpose += p->keyTranspose;
    mseq_begin(&p->seq, &p->live, &now, tr, rate, frames, sync);
    p->tempo       = p->seq.tempo;

    if (cmd == 1) {
        mseq_start(&p->seq, &p->live, 0);
    } else if (cmd == 2) {
        mseq_stop(&p->seq, 0);
    }
}

bool mseqp_key(tMseqPlug * p, uint8_t note, bool on, uint32_t sample, int keysMode, bool controlKeys, int root) {   // notes §6
    note &= 127;

    if (!on) {   // a key goes back to whoever had it, though Keys has changed since
        bool taken = p->taken[note];

        p->taken[note] = false;
        return taken;
    }
    p->taken[note] = (controlKeys && (note < 12)) || (keysMode == eMseqKeysTranspose);

    if (controlKeys && (note < 12)) {
        mseq_run_to(&p->seq, &p->live, sample);

        if (note < MSEQ_VARIATIONS) {
            mseq_force(&p->seq, note);
        } else if (note == 9) {
            mseq_start(&p->seq, &p->live, sample);
        } else if (note == 11) {
            mseq_stop(&p->seq, sample);
        }
        return true;
    }

    if (keysMode != eMseqKeysTranspose) {
        p->lastKey = -1;
        return false;
    }
    mseq_run_to(&p->seq, &p->live, sample);   // latched: the last key pressed holds until the next
    p->seq.knobs.transpose += (note - root) - p->keyTranspose;
    p->keyTranspose         = note - root;
    p->lastKey              = note;
    return true;
}

void mseqp_end(tMseqPlug * p, uint32_t frames) {
    mseq_run_to(&p->seq, &p->live, frames);
    mseq_end(&p->seq, frames);
    atomic_store(&p->running, p->seq.running);
    atomic_store(&p->shownStep, p->seq.running ? p->seq.shownStep : -1);
    atomic_store(&p->shownVar, (p->seq.force >= 0) ? p->seq.force : p->seq.shownVar);
}

void mseqp_reset(tMseqPlug * p) {
    mseq_stop(&p->seq, 0);
    p->seq.evCount  = 0;
    p->seq.hostWas  = false;
    p->keyTranspose = 0;
    memset(p->taken, 0, sizeof(p->taken));
}

size_t mseqp_get_state(tMseqPlug * p, const char magic[4], void * out, size_t len) {
    size_t need = 4 + sizeof(tMseqPattern);

    if ((out != NULL) && (len >= need)) {
        memcpy(out, magic, 4);
        memcpy((uint8_t *)out + 4, mseqp_lock(p), sizeof(tMseqPattern));
        mseqp_unlock(p, false);
    }
    return need;
}

void mseqp_set_state(tMseqPlug * p, const char magic[4], const void * data, size_t len) {
    tMseqPattern * s = mseqp_lock(p);

    if ((data != NULL) && (len == 4 + sizeof(tMseqPattern)) && (memcmp(data, magic, 4) == 0)) {
        memcpy(s, (const uint8_t *)data + 4, sizeof(tMseqPattern));
    } else {
        mseq_pattern_clear(s);
    }

    for (int v = 0; v < MSEQ_VARIATIONS; v++) {
        s->var[v].last = (uint8_t)length_of(s, v);
    }

    mseqp_unlock(p, true);
}

// ---- The clip - notes §8 ----------------------------------------------------------------------------------------

#define CLIP_EVENTS    (2048)

bool mseqp_write_clip(tMseqPlug * p, const tMseqKnobs * k, const char * path, const char * name, bool cc102) {
    static tMfwEvent ev[CLIP_EVENTS];   // the editor's thread only
    static tMseq     q;
    tMseqPattern     pat   = *mseqp_lock(p);
    double           tempo = (p->tempo > 0.0) ? p->tempo : 120.0;
    uint32_t         steps = 0, end, tick;
    size_t           n     = 0;
    bool             held  = false;
    uint8_t          note  = 0;

    mseqp_unlock(p, false);
    pat.chain = (pat.chain == 0) ? 1 : pat.chain;

    for (int v = 0; v < MSEQ_VARIATIONS; v++) {
        steps += ((pat.chain >> v) & 1u) ? (uint32_t)length_of(&pat, v) : 0u;
    }

    steps    *= (k->mode == eMseqPingPong) ? 2u : 1u;    // there and back
    end       = (uint32_t)lround(steps * mseq_step_beats(k->stepLength) * MFW_PPQ);
    end       = (end + MFW_PPQ - 1) / MFW_PPQ * MFW_PPQ; // to a whole beat
    mseq_init(&q);

    for (tick = 0; tick < end; tick += MFW_PPQ) {   // a beat a block, one sample a tick
        tMseqKnobs kk = *k;

        q.tempo = tempo;
        mseq_begin(&q, &pat, &kk, NULL, tempo / 60.0 * MFW_PPQ, MFW_PPQ, false);

        if (tick == 0) {
            mseq_start(&q, &pat, 0);
        }
        mseq_run_to(&q, &pat, MFW_PPQ);
        mseq_end(&q, MFW_PPQ);

        for (int e = 0; (e < q.evCount) && (n + 4 <= CLIP_EVENTS); e++) {
            const tMseqEvent * x  = &q.ev[e];
            uint32_t           at = tick + x->offset;

            if (!x->on) {
                if (held) {
                    ev[n++] = (tMfwEvent){
                        at, 0x80, note, 0
                    };
                }
                held = false;
            } else if (x->slide && held && (x->note == note)) {
                continue;   // a slide to the same note: one note on
            } else {
                if (held) {   // a slide: the next note starts a tick before this one ends
                    ev[n++] = (tMfwEvent){
                        x->slide ? at + 1 : at, 0x80, note, 0
                    };
                }

                if (held && x->slide && cc102) {   // notes §8: on at the note slid into, off once the slid one ends
                    ev[n++] = (tMfwEvent){
                        at, 0xB0, 102, 127
                    };
                    ev[n++] = (tMfwEvent){
                        at + 1, 0xB0, 102, 0
                    };
                }
                ev[n++] = (tMfwEvent){
                    at, 0x90, x->note, x->accent ? MSEQ_VEL_ACCENT : MSEQ_VEL_NORMAL
                };
                held    = true;
                note    = x->note;
            }
        }
    }

    if (held && (n < CLIP_EVENTS)) {
        ev[n++] = (tMfwEvent){
            end, 0x80, note, 0
        };
    }

    for (size_t i = 0; i < n; i++) {
        ev[i].tick = (ev[i].tick > end) ? end : ev[i].tick;
    }

    return mfw_write(path, ev, n, tempo, end, name);
}
