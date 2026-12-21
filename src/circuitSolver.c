/*
 * SynthLib - a small circuit solver: a schematic's netlist run sample by sample.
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
// Notes: Docs/code-notes/circuitSolver.c.md - "// notes §k" refers there.
#include <math.h>
#include <string.h>

#include "circuitSolver.h"

#define VT               (0.025852)
#define PC_OPAMP_GAIN    (1e5)
#define PC_GMIN          (1e-12)
#define PC_TOL           (1e-5)
#define PC_MAX_ITER      (100)
#define PC_WAKE_V        (0.35)     // notes §3: a junction this far forward wakes its device
#define PC_WAKE_A        (1e-6)     // or less, where its junction would carry this
#define PC_SLEEP_GAP     (0.05)     // and every junction this far under that, carrying under PC_SLEEP_A, sends it to sleep
#define PC_SLEEP_A       (1e-9)

void pc_init(tPcCircuit * c, int nodes, double rate) {
    memset(c, 0, sizeof(*c));
    c->nodes = nodes;
    c->dt    = 1.0 / rate;
    c->dirty = true;
}

int pc_add(tPcCircuit * c, ePcKind kind, int a, int b, int cc, double value) {
    tPcElem * e = &c->elem[c->elems];

    e->kind  = kind;
    e->a     = a;
    e->b     = b;
    e->c     = cc;
    e->value = value;
    e->input = -1;
    e->is    = (kind == ePcDiode) ? 2.52e-9 : 1e-14;   // 1N4148-like, a small transistor; pc_model() moves them
    e->n     = (kind == ePcDiode) ? 1.752 : 1.0;
    e->bf    = 200.0;
    e->br    = 2.0;
    c->dirty = true;
    return c->elems++;
}

void pc_model(tPcCircuit * c, int elem, double is, double n, double bf, double br) {
    c->elem[elem].is = is;
    c->elem[elem].n  = n;
    c->elem[elem].bf = bf;
    c->elem[elem].br = br;
}

void pc_input(tPcCircuit * c, int elem, int input) {
    c->elem[elem].input = input;
}

void pc_comparator(tPcCircuit * c, int elem) {   // notes §11
    c->elem[elem].comparator = true;
}

void pc_conduct(tPcCircuit * c, int elem, double siemens) {   // notes §2: no rebuild; a new Jacobian once it has moved
    tPcElem * e = &c->elem[elem];

    if (fabs(siemens - e->hist) > 0.02 * fmax(fabs(e->hist), 1e-9)) {
        c->jaGood = false;
        e->hist   = siemens;
    }
    e->value = siemens;
}

void pc_set(tPcCircuit * c, int elem, double value) {
    if (c->elem[elem].value != value) {
        c->elem[elem].value = value;
        c->dirty            = true;
    }
}

double pc_node(const tPcCircuit * c, int node) {   // notes §1: from the states, the sources and the junctions
    if (node <= 0) {
        return 0.0;
    }
    const double * row = c->xm[node - 1];
    double         sum = 0.0;

    for (int i = 0; i < c->states; i++) {
        sum += row[i] * c->z[i];
    }

    for (int i = 0; i < c->sources; i++) {
        sum += row[PC_STATES + i] * c->z[c->states + i];
    }

    for (int p = 0; p < c->ports; p++) {
        sum -= row[PC_STATES + PC_SOURCES + p] * c->j[p];
    }

    return sum;
}

// ---- The linear part - notes §1 ---------------------------------------------------------------------------------

static void stamp(double g[PC_N][PC_N], int a, int b, double y) {   // a conductance between two nodes
    if (a > 0) {
        g[a - 1][a - 1] += y;
    }

    if (b > 0) {
        g[b - 1][b - 1] += y;
    }

    if ((a > 0) && (b > 0)) {
        g[a - 1][b - 1] -= y;
        g[b - 1][a - 1] -= y;
    }
}

static bool factor(tPcCircuit * c) {   // LU with partial pivoting, in place
    int n = c->unknowns;

    for (int k = 0; k < n; k++) {
        int    p = k;
        double m = fabs(c->lu[k][k]);

        for (int i = k + 1; i < n; i++) {
            if (fabs(c->lu[i][k]) > m) {
                m = fabs(c->lu[i][k]);
                p = i;
            }
        }

        if (m == 0.0) {
            return false;
        }
        c->piv[k] = p;

        if (p != k) {
            for (int j = 0; j < n; j++) {
                double t = c->lu[k][j];

                c->lu[k][j] = c->lu[p][j];
                c->lu[p][j] = t;
            }
        }

        for (int i = k + 1; i < n; i++) {
            double f = (c->lu[i][k] /= c->lu[k][k]);

            if (f != 0.0) {
                for (int j = k + 1; j < n; j++) {
                    c->lu[i][j] -= f * c->lu[k][j];
                }
            }
        }
    }

    return true;
}

static void solve(const tPcCircuit * c, double * b) {   // b becomes G^-1 b
    int n = c->unknowns;

    for (int k = 0; k < n; k++) {
        if (c->piv[k] != k) {
            double t = b[k];

            b[k]         = b[c->piv[k]];
            b[c->piv[k]] = t;
        }
    }

    for (int i = 1; i < n; i++) {
        double s = b[i];

        for (int j = 0; j < i; j++) {
            s -= c->lu[i][j] * b[j];
        }

        b[i] = s;
    }

    for (int i = n - 1; i >= 0; i--) {
        double s = b[i];

        for (int j = i + 1; j < n; j++) {
            s -= c->lu[i][j] * b[j];
        }

        b[i] = s / c->lu[i][i];
    }
}

static void build(tPcCircuit * c, bool dc) {   // notes §1: G with the capacitors' companions, factored, and K
    int nodes = c->nodes - 1, branch = nodes, ports = 0;

    memset(c->lu, 0, sizeof(c->lu));

    for (int i = 0; i < nodes; i++) {
        c->lu[i][i] += PC_GMIN;
    }

    for (int k = 0; k < c->elems; k++) {
        tPcElem * e = &c->elem[k];

        switch (e->kind) {
            case ePcR:
                stamp(c->lu, e->a, e->b, 1.0 / e->value);
                break;

            case ePcC:
                stamp(c->lu, e->a, e->b, dc ? 1e-12 : 2.0 * e->value / c->dt);
                break;

            case ePcV: // the branch current leaves a through the source
                e->branch        = branch++;
                break;

            case ePcOpamp: // notes §2: a branch; linear, or its output held at a rail
                e->branch        = branch++;
                break;

            case ePcDiode:
                e->port          = ports;
                c->pelem[ports]  = k;
                c->pblock[ports] = ports;
                c->pcount[ports] = 1;
                c->pis[ports]    = e->is;
                c->pnvt[ports]   = e->n * VT;
                c->pp[ports]     = e->a;
                c->pq[ports++]   = e->b;
                break;

            case ePcNpn: // notes §2: ports base-emitter and base-collector
                e->port          = ports;
                c->pelem[ports]  = k;
                c->pblock[ports] = c->pblock[ports + 1] = ports;
                c->pcount[ports] = c->pcount[ports + 1] = 2;
                c->pis[ports]    = c->pis[ports + 1] = e->is;
                c->pnvt[ports]   = c->pnvt[ports + 1] = e->n * VT;
                c->pp[ports]     = e->b;
                c->pq[ports++]   = e->c;
                c->pp[ports]     = e->b;
                c->pq[ports++]   = e->a;
                break;

            case ePcG: // notes §2: a conductance moved from sample to sample, a port of its own
                e->port          = ports;
                c->pelem[ports]  = k;
                c->pblock[ports] = ports;
                c->pcount[ports] = 1;
                c->pis[ports]    = 0.0;
                c->pnvt[ports]   = 0.0;
                c->pp[ports]     = e->a;
                c->pq[ports++]   = e->b;
                break;

            case ePcPnp: // emitter-base and collector-base
                e->port          = ports;
                c->pelem[ports]  = k;
                c->pblock[ports] = c->pblock[ports + 1] = ports;
                c->pcount[ports] = c->pcount[ports + 1] = 2;
                c->pis[ports]    = c->pis[ports + 1] = e->is;
                c->pnvt[ports]   = c->pnvt[ports + 1] = e->n * VT;
                c->pp[ports]     = e->c;
                c->pq[ports++]   = e->b;
                c->pp[ports]     = e->a;
                c->pq[ports++]   = e->b;
                break;
        }
    }

    for (int k = 0; k < c->elems; k++) {
        tPcElem * e = &c->elem[k];
        int       r = e->branch;

        if (e->kind == ePcV) {   // v(a) - v(b) = value
            if (e->a > 0) {
                c->lu[e->a - 1][r] += 1.0;
                c->lu[r][e->a - 1] += 1.0;
            }

            if (e->b > 0) {
                c->lu[e->b - 1][r] -= 1.0;
                c->lu[r][e->b - 1] -= 1.0;
            }
        } else if (e->kind == ePcOpamp) {   // v(out) - A (v(+) - v(-)) = 0, or v(out) = a rail; the current into out
            if (e->c > 0) {
                c->lu[e->c - 1][r] += 1.0;
                c->lu[r][e->c - 1] += 1.0;
            }

            if (e->rail != 0) {
                continue;
            }

            if (e->a > 0) {
                c->lu[r][e->a - 1] -= PC_OPAMP_GAIN;
            }

            if (e->b > 0) {
                c->lu[r][e->b - 1] += PC_OPAMP_GAIN;
            }
        }
    }

    c->unknowns = branch;
    c->ports    = ports;
    c->states   = 0;
    c->sources  = 0;
    factor(c);

    for (int p = 0; p < ports; p++) {
        c->pcrit[p] = (c->pnvt[p] > 0.0) ? c->pnvt[p] * log(c->pnvt[p] / (M_SQRT2 * c->pis[p])) : INFINITY;
        c->pwake[p] = (c->pnvt[p] > 0.0) ? fmin(c->pnvt[p] * log(1.0 + PC_WAKE_A / c->pis[p]), PC_WAKE_V) : 0.0;   // notes §3
    }

    for (int k = 0; k < c->elems; k++) {   // notes §1: each column of xm, an injection solved
        tPcElem * e         = &c->elem[k];
        double    col[PC_N] = {0};
        int       at;

        if ((e->kind == ePcC) && !dc) {   // its history, a current into a
            at         = c->states++;
            e->slot    = at;
            c->cap[at] = k;
            c->gc[at]  = 2.0 * e->value / c->dt;

            if (e->a > 0) {
                col[e->a - 1] = 1.0;
            }

            if (e->b > 0) {
                col[e->b - 1] = -1.0;
            }
        } else if ((e->kind == ePcV) || (e->kind == ePcOpamp)) {
            at              = PC_STATES + c->sources++;
            e->slot         = at - PC_STATES;
            c->src[e->slot] = k;
            col[e->branch]  = 1.0;
        } else {
            continue;
        }
        solve(c, col);

        for (int i = 0; i < c->unknowns; i++) {
            c->xm[i][at] = col[i];
        }
    }

    for (int p = 0; p < ports; p++) {   // a junction's current leaves pp for pq
        double col[PC_N] = {0};

        if (c->pp[p] > 0) {
            col[c->pp[p] - 1] = 1.0;
        }

        if (c->pq[p] > 0) {
            col[c->pq[p] - 1] = -1.0;
        }
        solve(c, col);

        for (int i = 0; i < c->unknowns; i++) {
            c->xm[i][PC_STATES + PC_SOURCES + p] = col[i];
        }
    }

    for (int s = c->states; s < PC_STATES; s++) {   // the unused columns read nothing
        for (int i = 0; i < c->unknowns; i++) {
            c->xm[i][s] = 0.0;
        }
    }

#define DIFF(a, b, col)    ((((a) > 0) ? c->xm[(a) - 1][col] : 0.0) - (((b) > 0) ? c->xm[(b) - 1][col] : 0.0))
    int zs = c->states, zn = c->sources;

    for (int p = 0; p < ports; p++) {
        for (int i = 0; i < zs; i++) {
            c->dp[p][i] = DIFF(c->pp[p], c->pq[p], i);
        }

        for (int i = 0; i < zn; i++) {
            c->dp[p][zs + i] = DIFF(c->pp[p], c->pq[p], PC_STATES + i);
        }

        for (int q = 0; q < ports; q++) {
            c->k[p][q] = DIFF(c->pp[p], c->pq[p], PC_STATES + PC_SOURCES + q);
        }
    }

    for (int s = 0; s < zs; s++) {
        const tPcElem * e = &c->elem[c->cap[s]];

        for (int i = 0; i < zs; i++) {
            c->dc[s][i] = DIFF(e->a, e->b, i);
        }

        for (int i = 0; i < zn; i++) {
            c->dc[s][zs + i] = DIFF(e->a, e->b, PC_STATES + i);
        }

        for (int q = 0; q < ports; q++) {
            c->fc[s][q] = DIFF(e->a, e->b, PC_STATES + PC_SOURCES + q);
        }
    }

#undef DIFF
    c->dirty  = dc;   // the DC build is temporary
    c->jaGood = false;
}

// ---- The devices - notes §2 -------------------------------------------------------------------------------------

static double junction(double is, double nvt, double v, double * g) {
    double e = exp(fmin(v / nvt, 80.0));

    *g = is * e / nvt + PC_GMIN;
    return is * (e - 1.0) + PC_GMIN * v;
}

static void currents(const tPcCircuit * c, const double * v, double * j, double jac[PC_PORTS][PC_PORTS]) {   // notes §12
    for (int p = 0; p < c->ports; p += c->pcount[p]) {
        const tPcElem * e = &c->elem[c->pelem[p]];

        if (!c->awake[p]) {
            continue;
        }

        if (e->kind == ePcG) {
            j[p]      = e->value * v[p];
            jac[p][p] = e->value;
        } else if (e->kind == ePcDiode) {
            j[p] = junction(e->is, e->n * VT, v[p], &jac[p][p]);
        } else if ((e->kind == ePcNpn) || (e->kind == ePcPnp)) {   // Ebers-Moll, transport form
            double gf, gr;
            double fwd = junction(e->is, e->n * VT, v[p], &gf), rev = junction(e->is, e->n * VT, v[p + 1], &gr);
            double af = e->bf / (1.0 + e->bf), ar = e->br / (1.0 + e->br);

            j[p]              = fwd / af - rev;   // out of the emitter
            j[p + 1]          = rev / ar - fwd;   // out of the collector
            jac[p][p]         = gf / af;
            jac[p][p + 1]     = -gr;
            jac[p + 1][p]     = -gf;
            jac[p + 1][p + 1] = gr / ar;
        }
    }
}

static bool small_factor(int n, double a[PC_PORTS][PC_PORTS], int * piv) {   // LU with partial pivoting, in place
    for (int k = 0; k < n; k++) {
        int    p = k;
        double m = fabs(a[k][k]);

        for (int i = k + 1; i < n; i++) {
            if (fabs(a[i][k]) > m) {
                m = fabs(a[i][k]);
                p = i;
            }
        }

        if (m == 0.0) {
            return false;
        }
        piv[k] = p;

        if (p != k) {
            for (int j = 0; j < n; j++) {
                double t = a[k][j];

                a[k][j] = a[p][j];
                a[p][j] = t;
            }
        }

        for (int i = k + 1; i < n; i++) {
            double f = (a[i][k] /= a[k][k]);

            if (f != 0.0) {
                for (int j = k + 1; j < n; j++) {
                    a[i][j] -= f * a[k][j];
                }
            }
        }
    }

    return true;
}

static void small_solve(int n, double a[PC_PORTS][PC_PORTS], const int * piv, double * b) {
    for (int k = 0; k < n; k++) {
        if (piv[k] != k) {
            double t = b[k];

            b[k]      = b[piv[k]];
            b[piv[k]] = t;
        }
    }

    for (int i = 1; i < n; i++) {
        for (int j = 0; j < i; j++) {
            b[i] -= a[i][j] * b[j];
        }
    }

    for (int i = n - 1; i >= 0; i--) {
        for (int j = i + 1; j < n; j++) {
            b[i] -= a[i][j] * b[j];
        }

        b[i] /= a[i][i];
    }
}

// ---- One step - notes §3 ----------------------------------------------------------------------------------------

static void sources(tPcCircuit * c) {   // the sources' values after the states in z
    for (int i = 0; i < c->sources; i++) {
        const tPcElem * e = &c->elem[c->src[i]];

        c->z[c->states + i] = (e->kind == ePcOpamp) ? e->rail * e->value : ((e->input >= 0) ? c->input[e->input] : e->value);
    }
}

static void jacobian(tPcCircuit * c, double jac[PC_PORTS][PC_PORTS]) {   // notes §3: I + K Jd over the awake ports
    int na = c->na;

    for (int b = 0; b < na; b++) {
        int q = c->act[b], first = c->pblock[q], last = first + c->pcount[q];

        for (int a = 0; a < na; a++) {
            int    p   = c->act[a];
            double sum = (a == b) ? 1.0 : 0.0;

            for (int m = first; m < last; m++) {
                sum += c->k[p][m] * jac[m][q];
            }

            c->ja[a][b] = sum;
        }
    }

    c->jaGood = small_factor(na, c->ja, c->jpiv);
}

static bool awake_set(tPcCircuit * c, const double * v) {   // notes §3: a device in cutoff leaves the solve; true if it moved
    int  na    = 0;
    bool moved = false;

    for (int p = 0; p < c->ports; p += c->pcount[p]) {
        bool was = c->awake[p], on = c->allAwake || (c->pnvt[p] == 0.0);   // a conductance is always in

        for (int q = p; (q < p + c->pcount[p]) && !on; q++) {
            on = was ? (v[q] > c->pwake[q] - PC_SLEEP_GAP) || (fabs(c->j[q]) > PC_SLEEP_A) : (v[q] > c->pwake[q]);
        }

        if (on != was) {
            moved = true;
        }

        for (int q = p; q < p + c->pcount[p]; q++) {
            c->awake[q] = on;

            if (on) {
                c->act[na++] = q;

                if (!was) {   // Newton starts a waking junction no further forward than its knee
                    c->v[q] = fmin(c->v[q], c->pcrit[q]);
                }
            } else {
                c->j[q] = 0.0;
            }
        }
    }

    c->na = na;

    if (moved) {
        c->jaGood = false;
    }
    return moved;
}

static int newton(tPcCircuit * c, int maxIter) {   // notes §3: v = v0 - K j(v) over the awake ports, the last Jacobian kept
    int    n = c->ports, it = 0, nz = c->states + c->sources, total = 0;
    double v0[PC_PORTS], * j = c->j, jac[PC_PORTS][PC_PORTS], r[PC_PORTS], step[PC_PORTS];

    for (int p = 0; p < n; p++) {
        double sum = 0.0;

        for (int i = 0; i < nz; i++) {
            sum += c->dp[p][i] * c->z[i];
        }

        v0[p] = sum;
    }

    awake_set(c, c->v);

    for (int round = 0; round < 8; round++) {
        double last = 1e300;
        int    na   = c->na;
        bool   done = (na == 0);

        for (it = 0; (it < maxIter) && !done; it++) {
            currents(c, c->v, j, jac);
            double worst = 0.0, size = 0.0;

            for (int a = 0; a < na; a++) {
                int    p  = c->act[a];
                double kj = 0.0;

                for (int b = 0; b < na; b++) {
                    kj += c->k[p][c->act[b]] * j[c->act[b]];
                }

                r[a]  = -(c->v[p] - v0[p] + kj);
                size += r[a] * r[a];
            }

            if (!c->jaGood || (it > 1) || (size > 0.25 * last)) {   // a fresh Jacobian when the kept one stops converging
                jacobian(c, jac);

                if (!c->jaGood) {
                    break;
                }
            }
            last = size;
            small_solve(na, c->ja, c->jpiv, r);

            for (int a = 0; a < na; a++) {   // notes §3: SPICE's junction limit
                int    p = c->act[a];
                double was = c->v[p], now = was + r[a], nvt = c->pnvt[p], crit = c->pcrit[p];

                if ((now > crit) && (fabs(now - was) > 2.0 * nvt)) {
                    if (was > 0.0) {
                        double arg = 1.0 + (now - was) / nvt;

                        now = (arg > 0.0) ? was + nvt * log(arg) : crit;
                    } else {
                        now = nvt * log(now / nvt);
                    }
                }
                c->v[p] = now;
                step[p] = now - was;
                worst   = fmax(worst, fabs(now - was));
            }

            if (worst < ((c->tol > 0.0) ? c->tol : PC_TOL)) {   // notes §3: the currents follow the last small step to first order
                for (int a = 0; a < na; a++) {
                    int    p   = c->act[a];
                    double sum = 0.0;

                    for (int m = c->pblock[p]; m < c->pblock[p] + c->pcount[p]; m++) {
                        sum += jac[p][m] * step[m];
                    }

                    j[p] += sum;
                }

                done = true;
            }
        }

        if (!done) {
            currents(c, c->v, j, jac);
        }
        total += it;

        for (int p = 0; p < n; p++) {   // the sleeping ports follow the rest linearly
            if (!c->awake[p]) {
                double sum = v0[p];

                for (int a = 0; a < na; a++) {
                    sum -= c->k[p][c->act[a]] * j[c->act[a]];
                }

                c->v[p] = sum;
            }
        }

        if (!awake_set(c, c->v)) {
            break;
        }
    }

    return total;
}

void pc_dc(tPcCircuit * c) {   // notes §4: the capacitors open, then charged to what they hold
    build(c, true);
    sources(c);
    memset(c->v, 0, sizeof(c->v));

    c->allAwake = true;
    newton(c, 400);
    c->allAwake = false;
    double v[PC_ELEMS] = {0};

    for (int k = 0; k < c->elems; k++) {
        if (c->elem[k].kind == ePcC) {
            v[k] = pc_node(c, c->elem[k].a) - pc_node(c, c->elem[k].b);
        }
    }

    build(c, false);

    for (int s = 0; s < c->states; s++) {   // at rest no current flows: the history is G v
        c->z[s] = c->gc[s] * v[c->cap[s]];
    }

    c->pending  = false;
    sources(c);
}

static bool rails(tPcCircuit * c) {   // notes §2: an op-amp past its swing holds there, and lets go once it would come back
    bool moved = false;

    for (int k = 0; k < c->elems; k++) {
        tPcElem * e    = &c->elem[k];

        if ((e->kind != ePcOpamp) || (e->value <= 0.0)) {
            continue;
        }
        double    out = pc_node(c, e->c), want = PC_OPAMP_GAIN * (pc_node(c, e->a) - pc_node(c, e->b));
        int       rail = e->rail;

        if (e->comparator) {   // notes §11: past the crossing the other rail, never the linear region between
            rail = ((rail == 0) || (want * rail < 0.0)) ? ((want > 0.0) ? 1 : -1) : rail;
        } else if ((rail == 0) && (fabs(out) > e->value)) {
            rail = (out > 0.0) ? 1 : -1;
        } else if ((rail != 0) && (want * rail < e->value)) {
            rail = 0;
        }

        if (rail != e->rail) {
            e->rail = rail;
            moved   = true;
        }
    }

    if (moved) {
        c->dirty = true;
    }
    return moved;
}

void pc_step(tPcCircuit * c) {   // notes §1
    double keep[PC_PORTS];
    int    zs, nz;

    if (c->pending) {   // last sample's states, kept until its nodes had been read
        memcpy(c->z, c->znext, sizeof(double) * c->states);
        c->pending = false;
    }

    for (int p = 0; p < c->ports; p++) {   // notes §3: Newton starts from the straight line through the last two
        double was = c->v[p], guess = was + (was - c->vprev[p]);

        c->v[p]     = (guess > was) ? fmin(guess, fmax(was, c->pcrit[p])) : guess;   // no further forward than the knee
        c->vprev[p] = was;
    }

    memcpy(keep, c->v, sizeof(keep));

    for (int pass = 0; pass < 4; pass++) {
        if (c->dirty) {
            build(c, false);
        }
        sources(c);
        c->iterations = newton(c, PC_MAX_ITER);

        if (!rails(c)) {
            break;
        }
        memcpy(c->v, keep, sizeof(keep));
    }

    double next[PC_STATES];

    zs         = c->states;
    nz         = c->states + c->sources;

    for (int s = 0; s < zs; s++) {   // trapezoidal: the next history is 2 G v - the last
        double v = 0.0;

        for (int i = 0; i < nz; i++) {
            v += c->dc[s][i] * c->z[i];
        }

        for (int p = 0; p < c->ports; p++) {
            v -= c->fc[s][p] * c->j[p];
        }

        next[s] = c->restart ? c->gc[s] * v : 2.0 * c->gc[s] * v - c->z[s];
    }

    memcpy(c->znext, next, sizeof(double) * zs);
    c->pending = true;
    c->restart = false;
}

void pc_breakpoint(tPcCircuit * c) {   // notes §6: the capacitors carry no current past an input's step
    c->restart = true;
}

// ---- ngspice - notes §5 -----------------------------------------------------------------------------------------

void pc_spice(const tPcCircuit * c, FILE * f, const char * inputWave[PC_INPUTS]) {
    fprintf(f, "* circuitSolver netlist\n");

    for (int k = 0; k < c->elems; k++) {
        const tPcElem * e = &c->elem[k];

        switch (e->kind) {
            case ePcR:
                fprintf(f, "R%d %d %d %.9g\n", k, e->a, e->b, e->value);
                break;

            case ePcC:
                fprintf(f, "C%d %d %d %.9g\n", k, e->a, e->b, e->value);
                break;

            case ePcG: // its value now, fixed
                fprintf(f, "R%d %d %d %.9g\n", k, e->a, e->b, 1.0 / fmax(e->value, 1e-12));
                break;

            case ePcV:

                if (e->input >= 0) {
                    fprintf(f, "V%d %d %d %s\n", k, e->a, e->b, inputWave[e->input]);
                } else {
                    fprintf(f, "V%d %d %d DC %.9g\n", k, e->a, e->b, e->value);
                }
                break;

            case ePcOpamp: // notes §5: a 1 MHz pole, which ngspice needs and the solver does not

                if (e->value > 0.0) {
                    fprintf(f, "E%da op%d 0 %d %d %g\nR%da op%d op%db 1k\nC%da op%db 0 %g\nB%d %d 0 V=max(min(v(op%db),%g),%g)\n",
                            k, k, e->a, e->b, PC_OPAMP_GAIN, k, k, k, k, k, PC_OPAMP_GAIN / (2.0 * M_PI * 1e6 * 1e3), k, e->c, k,
                            e->value, -e->value);
                    break;
                }
                fprintf(f, "E%da op%d 0 %d %d %g\nR%da op%d op%db 1k\nC%da op%db 0 %g\nE%d %d 0 op%db 0 1\n", k, k, e->a, e->b,
                        PC_OPAMP_GAIN, k, k, k, k, k, PC_OPAMP_GAIN / (2.0 * M_PI * 1e6 * 1e3), k, e->c, k);
                break;

            case ePcDiode:
                fprintf(f, "D%d %d %d d%d\n.model d%d D(IS=%g N=%g)\n", k, e->a, e->b, k, k, e->is, e->n);
                break;

            case ePcNpn:
            case ePcPnp:
                fprintf(f, "Q%d %d %d %d q%d\n.model q%d %s(IS=%g NF=%g NR=%g BF=%g BR=%g)\n", k, e->a, e->b, e->c, k, k,
                        (e->kind == ePcNpn) ? "NPN" : "PNP", e->is, e->n, e->n, e->bf, e->br);
                break;
        }
    }
}
