# circuitSolver - notes

A small circuit solver for voices simulated from a schematic: resistors, capacitors, sources, op-amps, diodes and
bipolar transistors, solved once a sample. First used by AllAlike's drum machines (`808Alike/src/tr808Circuit.c`,
`909Alike/src/tr909Circuit.c`), whose netlists come from the service notes. Built 2026-12-20, moved here
2026-12-21; the `tr808Circuit.md` sections named below are in `AllAlike/808Alike/Docs/code-notes/`.

## 1. The nodal DK method

Modified nodal analysis with each capacitor replaced by its trapezoidal companion: a conductance G = 2C/dt in parallel
with a history current. The linear part (resistors, companions, sources, op-amps) is one matrix, factored with partial
pivoting whenever a value moves (`pc_set()` marks it, the next step rebuilds). It does not change from sample to sample.

Every node voltage is then a fixed sum of three things: the capacitors' histories (the states), the sources' values,
and the currents through the nonlinear junctions. `build()` solves the matrix once for each of those as an injection
and keeps the columns (`xm`). From them it keeps three smaller matrices: the junctions' voltages from the states and
sources (`dp`), the junctions' voltages from their own currents (`k`), and the capacitors' voltages (`dc`, `fc`).

A sample is then:

1. v0 = dp z: the junction voltages with no junction current.
2. Newton on v = v0 - K j(v): only the junctions take part (§3).
3. The next history of each capacitor: 2 G v - z, its voltage v read from `dc` and `fc`.

Nothing of the full matrix is touched per sample. `pc_node()` builds a node's voltage from `xm` only when it is read.
The next states are held back (`pending`) until the next step, so the nodes read after a step are that step's.

## 2. The devices

- **Diode**: Shockley, IS and n from the model (1S2473: IS 2.52n, n 1.752).
- **Bipolar transistor**: Ebers-Moll in transport form, two junctions each (B-E, B-C for an NPN; E-B, C-B for a PNP),
  with BF and BR. Models: 2SC945 IS 1.1e-14 BF 300 BR 6; 2SA733 IS 1.2e-14 BF 280 BR 6. Each was checked at DC against
  ngspice to 0.1 % or better: diode, NPN on and in its linear region, PNP, an emitter follower.
- **Op-amp**: a voltage-controlled source with a gain of 1e5, a branch in the linear part. With a swing (`value` > 0,
  13.5 V for a 4558 on +-15 V) it holds there: once its output would pass the swing, the branch becomes v(out) = the
  rail, and it lets go once A (v+ - v-) comes back inside. `rails()` decides after each solve, and the sample is solved
  again when one has moved, at most four times.
  A tanh output stage was tried first, as two more junctions in the Newton solve. Its gain of 1e5 made Newton diverge
  on every hit (outputs of thousands of volts). Holding at the rail is piecewise linear and keeps the op-amp out of
  Newton altogether.
- **Conductance** (`ePcG`): a resistor whose value the netlist's owner sets every sample (`pc_conduct()`), for a part
  that follows a law rather than a device. It is a port of its own with a linear law j = g v, always in the solve, so a
  change needs no rebuild. The kept Jacobian is refreshed once g has moved 2 % since it was built. First use: the 808
  clap's comparators (`tr808Circuit.md` §17). In a SPICE deck it is the resistor it is at that moment.

## 3. Newton on the junctions

The unknowns are the junction voltages only. The Jacobian I + K Jd is built over 2 x 2 blocks, since each device's
derivative involves only its own junctions. Four things keep a sample cheap:

- **The Jacobian is kept** from sample to sample, and rebuilt only when it stops converging: a residual that does not
  fall to a quarter, or a third iteration.
- **The start is predicted**: Newton starts from the straight line through the last two samples' junction voltages,
  but no further forward than the junction's knee (`pcrit`) or its last value. A junction that had been asleep, and so
  far reverse, would otherwise be predicted volts forward: the snare's D54, woken from -1.7 V to 0.66 V, was predicted
  at 3 V, where exp() overflows and no step recovers (2026-12-20).
- **A device in cutoff leaves the solve.** It wakes when a junction is forward by the voltage at which it would carry
  1 uA, or 0.35 V if that is less, and sleeps when every junction is 0.05 V under that and carries under 1 nA. A
  silicon junction wakes at 0.35 V as before; a germanium one (1S188FM, 0.20 V for 1 uA) at its own knee. With one
  fixed 0.35 V the toms' germanium diodes never woke, the bridged T saw no limit and rang between the rails at full
  swing for ever (2026-12-20). A sleeping device's current is zero, and its voltages follow the
  others linearly. When the set changes, the sample is solved again, at most eight times.
- **The currents after convergence** follow the last small step to first order, instead of a last evaluation.

SPICE's junction limit (`pnjlim`) keeps a step from overshooting a junction's knee. The tolerance is 10 uV.

## 4. The operating point

`pc_dc()` solves with the capacitors open and every device awake, from all junctions at zero, with up to 400
iterations. It then charges each capacitor to the voltage it holds, with no current: its history is G v.

## 5. Checked against ngspice

`pc_spice()` writes the netlist as an ngspice deck, with the same device models. An op-amp gets a 1 MHz pole, which
ngspice needs (an ideal source stops it with "timestep too small" at the trigger's edge) and the solver does not.
A swing becomes a clamp after the pole.

The 808's bass drum, at 96 kHz, a 16.3 V trigger and 40 ms, against ngspice's transient (2 us steps):

| Node | ngspice | Ours | rms difference |
|---|---|---|---|
| Jack | -6.82 .. 6.10 V | -6.80 .. 6.04 V | 0.23 V |
| Bridged-T output (IC12a) | -13.5 .. 13.5 V | -13.5 .. 13.5 V | 1.27 V |
| Pulse after Q42 | 0.06 .. 12.37 V | 0.06 .. 12.37 V | 0.06 V |

Point by point, every node agrees within a few percent from 1 ms to 35 ms. The larger rms figures come from the trigger
edges, a sample apart, where a node swings 16 V within one sample.

Cost, one bass drum at 96 kHz on the development Mac, as each step went in:

| Step | % of a core |
|---|---|
| Full MNA, the whole Jacobian rebuilt each iteration | 30 |
| Jacobian in blocks and kept | 16 |
| DK form (§1) | 10 |
| Precomputed limits, predicted start | 8.3 |
| Devices in cutoff out of the solve | 5.5 |
| Tolerance 10 uV | 5.2 |

## 6. A restart at an input's step

`pc_breakpoint()`: on the sample an input source steps, every capacitor's history is taken as G v, with no current
(backward Euler for that one sample), as a SPICE simulator restarts at a breakpoint. The trapezoidal rule otherwise
carries the step's current over and rings: the 808's rim shot sent Q74's gate to -20.4 V where ngspice has -15.0.
The 808's circuits call it whenever the trig or the data line changes. It moved the bass drum against ngspice from
0.233 to 0.230 V rms, the snare's from 0.057 / 0.018 / 0.019 to 0.050 / 0.010 / 0.017, and the toms' from 0.08-0.12 to
0.035-0.063.

## 10. Eight inputs and a tolerance per circuit (2026-12-21)

`PC_INPUTS` is 8 (it was 4): the 808's cymbal envelope takes the trig, the data line and three nodes of the parts it
drives. `tol`, 0 by default, sets a circuit's Newton tolerance in volts in place of `PC_TOL` (10 uV); the 808's swing
VCAs use 100 uV (`tr808Circuit.md` §21).

## 11. A comparator (2026-12-21)

`pc_comparator()` marks an op-amp (with a swing) as a comparator: always at one rail, and at the other once its inputs
cross, decided in `rails()` after each solve. A plain saturating op-amp leaves its rail into its linear region, and
with positive feedback (a Schmitt trigger) that region's solution lands on the same rail again: the 909's bass drum's
VCO never flipped. Nothing else changes: the 808's op-amps are not comparators.

## 12. The devices' currents, by port (2026-12-21)

`currents()` walks the devices by their first port (`pelem[]`, set as `build()` numbers the ports) rather than every
element, and no longer clears the Jacobian first: only the entries inside an awake device's own block are ever read
(`jacobian()` and Newton's last correction), and `currents()` writes every one of those. With the 909's toms, snare,
rim shot and clap playing together this took a busy pattern from 82 % to 73 % of a core; every 808 and 909 circuit
voice renders bit-identical.

## 13. Triodes (2026-12-22)

`ePcTriode` is a plate, a grid and a cathode, with two ports: grid to cathode and plate to cathode. Both currents have the
form g * (ln(1 + exp(k * v)) / k)^x, which is smooth through cut-off, so Newton needs no special case there. For the whole
cathode current v is Vgk + Vpk / mu; for the grid's it is Vgk alone; the plate gets the difference.

`pc_add()` gives a 12AX7; `pc_model()` takes g, x, mu and k for another (`is`, `n`, `bf`, `br`). The grid's own three numbers
are a 12AX7's always. One stage (100 k, 1.5 k and 25 uF, 270 V) against ngspice: the plate rests at 181.348 V in both, and
the difference is -93 dB or better from 50 mV to 10 V in. No capacitances inside the valve: add them outside.

## 14. Pentodes (2026-12-22)

`ePcPentode` (added with `pc_add4()`: plate, grid, cathode, screen) has three ports, grid, screen and plate, each to the
cathode. With u = kp (1/mu + Vgk/Vsk), the drive is E = Vsk ln(1 + exp(u)) / kp; the plate takes 2 E^x / kg1 atan(Vpk / kvb)
and the screen E^1.5 / kg2. `pc_add4()` gives a 6L6GC; `pc_model()` takes kg1, x, mu and kp (`is`, `n`, `bf`, `br`) and
`pc_screen()` kg2 and kvb. Two valves in parallel are one with kg1 and kg2 halved. The grid's current is §13's.

Below zero volts the plate's curve goes on straight at its slope at zero. The arctangent flattens there as it does far above,
and Newton then bounced from one flat side to the other.

## 15. Inductors and transformers (2026-12-22)

`ePcL` is the capacitor's dual: conductance dt / (2 L), and a state that is minus its current, so its next state is z - 2 G v
where a capacitor's is 2 G v - z. At rest it is 1000 siemens, and the current through that becomes the state. A change of
its value while it runs is not supported.

`ePcIdeal` (`pc_add4()`) is an ideal transformer: v(a) - v(b) = value (v(c) - v(d)), and the current into a leaves c value times
over. A centre-tapped winding is two of them on one secondary. Leakage and magnetising inductance, winding resistance and
capacitance are parts around it. Give the leakage a loss (a resistor across it): without one, an amplifier driven into
clipping pumped it up to tens of kilovolts. The core does not saturate.

## 16. Newton for output valves (2026-12-22)

A circuit with a pentode in it uses `newton_damped()`; every other circuit keeps the loop of §3 and renders bit-identical.

- Whether a step helped is judged by the size of the next correction, by the Jacobian in hand, not by the residual in volts:
  through an amplifier's gain a good step can raise the residual a millionfold. A grid's volts count fifty times a plate's.
- A step that made things worse is taken back: again with a new Jacobian if the old one was kept, or else half as far.
- The Jacobian is kept while each correction is under a tenth of the one before (`PC_KEEP`, squared).
- When twelve iterations do not settle it, the solver walks from the last sample's solution to this one: that solution is exact
  for a known right-hand side, and the way from there to the new one is divided until each stretch converges.
- That way can end nowhere: an amplifier with feedback snaps from one state to another within a sample, and no smooth path leads
  across. Once a stride falls under `PC_STRIDE`, `from_nothing()` forgets the last sample: it starts at the voltages with no current in
  any device, which are known, and brings the currents in from none to all. Without it an amplifier driven hard held one solution for
  800 samples, a hundred iterations each: a gap of 4 ms to hear, and 2.6 times real time.

## 17. Valve curves as tables (2026-12-22)

`pc_curves()` hands a valve its curves as tables: 4096 steps, a cubic through the values and slopes at both ends, its slope that
cubic's own. Outside a table, or with none, the formula runs. The caller makes them once (`pc_valve_curve()`, `pc_grid_curve()`,
`pc_power_curve()`) and shares them. Against the formulas, a whole amplifier: -164 dB played clean, -117 dB driven hard, for a
third less time.

## 18. By columns (2026-12-22)

The inner sums of a circuit with output valves run down the columns of transposed copies (`kt`, `dpt`, `dct`, `fct`, `jt`), four rows
at a time, so they compile to vector code: 8 % less time. The rows past the last one, up to a multiple of four, are worked out too and
never read. Every other circuit keeps the plain sums in `pc_step()`: by columns they round differently, -96 dB at worst in one of the 808's
voices, and those voices are to stay as they are, to the last bit.
