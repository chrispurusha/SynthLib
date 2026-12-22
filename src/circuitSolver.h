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
#ifndef CIRCUIT_SOLVER_H
#define CIRCUIT_SOLVER_H
#include <stdbool.h>
#include <stdio.h>

#define PC_NODES     (48)  // ground is node 0
#define PC_ELEMS     (96)
#define PC_PORTS     (20)
#define PC_INPUTS    (8)
#define PC_N         (PC_NODES + 16)  // unknowns: nodes and branch currents

typedef enum {
    ePcR,        // a b ohms
    ePcC,        // a b farads
    ePcV,        // a(+) b(-) volts, or input `input` when >= 0
    ePcOpamp,    // a(+) b(-) c(out): gain PC_OPAMP_GAIN; value > 0 its swing, past which it holds
    ePcDiode,    // a(anode) b(cathode)
    ePcNpn,      // a(collector) b(base) c(emitter)
    ePcPnp,
    ePcG,        // a b siemens, set each sample with pc_conduct()
    ePcTriode,   // a(plate) b(grid) c(cathode): notes §13
    ePcPentode,  // a(plate) b(grid) c(cathode) d(screen): notes §14
    ePcL,        // a b henries: notes §15
    ePcIdeal,    // an ideal transformer, v(a) - v(b) = value (v(c) - v(d)): notes §15
} ePcKind;

#define PC_CURVE    (4096)

typedef struct {             // notes §17: a function of one voltage, and its slope, at even steps
    double from, to, per;    // volts, and steps to a volt
    double y[PC_CURVE + 1], d[PC_CURVE + 1];
} tPcCurve;

typedef struct {             // the curves of one valve; any may be NULL, and is then worked out each time
    const tPcCurve * cathode, * grid;
} tPcCurves;

typedef struct {
    ePcKind   kind;
    int       a, b, c, d;
    double    value;
    int       input;      // ePcV: which input drives it, -1 a constant
    double    is, n, bf, br;
    double    kg2, kvb;   // a pentode's other two
    tPcCurves curves;     // notes §17
    int       port;       // first port, devices
    int       branch;     // its current's unknown, sources and op-amps
    int       slot;       // a capacitor's state, a source's place among the sources
    int       rail;       // a saturating op-amp (value its swing): 0 linear, +-1 held at a rail
    bool      comparator; // notes §11: always at a rail, the other once its inputs cross
    double    hist;       // a conductance's value when the Jacobian was last built
} tPcElem;

#define PC_STATES     (32)
#define PC_SOURCES    (12)                                // sources and op-amps
#define PC_COLS       (PC_STATES + PC_SOURCES + PC_PORTS) // what the nodes are made of: states, sources, junction currents

typedef struct {                                          // notes §1: the nodal DK method - the capacitors' states, the sources and the junctions
    tPcElem elem[PC_ELEMS];
    int     elems, nodes, ports, unknowns, states, sources;
    double  dt;
    double  input[PC_INPUTS];
    double  z[PC_STATES + PC_SOURCES]; // the states, then the sources' values, as the last step had them
    double  znext[PC_STATES];          // the next states, taken at the next step
    bool    pending;
    bool    restart;                   // notes §6: this sample's history restarts, backward Euler
    double  j[PC_PORTS];               // the junctions' currents
    double  v[PC_PORTS];               // and voltages
    double  vprev[PC_PORTS];           // the sample before's
    // rebuilt when a value moves
    double  lu[PC_N][PC_N];
    int     piv[PC_N];
    double  xm[PC_N][PC_COLS];                                               // every unknown from states, sources and junction currents
    double  dp[PC_PORTS][PC_STATES + PC_SOURCES], k[PC_PORTS][PC_PORTS];     // the junctions' voltages
    double  dc[PC_STATES][PC_STATES + PC_SOURCES], fc[PC_STATES][PC_PORTS];  // the capacitors' voltages
    double  kt[PC_PORTS][PC_PORTS], dpt[PC_STATES + PC_SOURCES][PC_PORTS];   // the same by columns: notes §18
    double  dct[PC_STATES + PC_SOURCES][PC_STATES], fct[PC_PORTS][PC_STATES];
    double  gc[PC_STATES];                                                   // their companions' conductance
    int     cap[PC_STATES], src[PC_SOURCES];                                 // their elements
    bool    coil[PC_STATES];                                                 // notes §15: an inductor's state, not a capacitor's
    int     pp[PC_PORTS], pq[PC_PORTS];
    double  pis[PC_PORTS], pnvt[PC_PORTS], pcrit[PC_PORTS], pwake[PC_PORTS]; // each junction's saturation current, n Vt, limit
    int     pblock[PC_PORTS], pcount[PC_PORTS];                              // its device's first port and port count
    int     pelem[PC_PORTS];                                                 // notes §12: the device's element, at its first port
    double  ja[PC_PORTS][PC_PORTS];                                          // the Newton Jacobian, factored, kept from sample to sample
    double  jt[PC_PORTS][PC_PORTS];                                          // by columns, its pivots inverted
    int     jpiv[PC_PORTS];
    bool    jaGood;
    bool    valves;            // notes §16: a pentode among the devices
    bool    awake[PC_PORTS];   // notes §3: its device is in the solve
    int     act[PC_PORTS], na;
    bool    allAwake;          // the operating point solves every device
    bool    dirty;
    int     iterations;        // the last sample's Newton iterations
    double  tol;               // notes §3: Newton's tolerance, volts; 0 the default
} tPcCircuit;

void pc_init(tPcCircuit * c, int nodes, double rate);
int pc_add(tPcCircuit * c, ePcKind kind, int a, int b, int cc, double value);            // returns its index
int pc_add4(tPcCircuit * c, ePcKind kind, int a, int b, int cc, int d, double value);    // the parts with four ends
void pc_model(tPcCircuit * c, int elem, double is, double n, double bf, double br);
void pc_screen(tPcCircuit * c, int elem, double kg2, double kvb);                        // the rest of a pentode's model
void pc_valve_curve(tPcCurve * t, double g, double x, double k, double from, double to); // notes §17: made once, then shared
void pc_grid_curve(tPcCurve * t);
void pc_power_curve(tPcCurve * t, double x, double to);
void pc_curves(tPcCircuit * c, int elem, const tPcCurve * cathode, const tPcCurve * grid);
void pc_input(tPcCircuit * c, int elem, int input);
void pc_comparator(tPcCircuit * c, int elem);                                     // notes §11: an op-amp as a comparator
void pc_conduct(tPcCircuit * c, int elem, double siemens);                        // an ePcG's value, from sample to sample
void pc_set(tPcCircuit * c, int elem, double value);                              // a part's value; rebuilds before the next step
void pc_dc(tPcCircuit * c);                                                       // the operating point, the capacitors open, as their state
void pc_breakpoint(tPcCircuit * c);                                               // an input steps this sample (notes §6)
void pc_step(tPcCircuit * c);                                                     // one sample
double pc_node(const tPcCircuit * c, int node);
void pc_spice(const tPcCircuit * c, FILE * f, const char * inputWave[PC_INPUTS]); // the netlist as an ngspice deck
#endif
