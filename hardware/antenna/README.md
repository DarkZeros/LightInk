# PCB helix antennas, 433 + 868 MHz

Two-layer helices for the Wio-SX1262 (HF module, no IPEX) on the 0.6 mm board:

- **V5 strip helix, two inductors** (for V5): 27.2 × 3.45 mm plus 2 mm to the ground, fits
  the 6 mm strip between the board's top edge and U9. Works at 433.92 and 868 MHz at once:
  a 56 nH inductor in the helix, an 11 nH shunt inductor at the feed. No switching, one BOM.
  About 7 dB below the dual-band helix.
- **Dual-band helix, no parts**: 32.4 × 8.4 mm plus 5 mm to the ground, both bands,
  matched by a copper loop. The best, but 14 mm tall: it does not fit V5.

Both are measured against a reference: a uniform 16-turn helix with the best part set
for each band (further down).

![V5 strip helix footprint](LightInk_SmallHelix_27x6.png)

| File | |
|---|---|
| `LightInk_SmallHelix_27x6_easyeda.json` | EasyEDA Std: *File › Open › EasyEDA Source*. A PCB with the footprint and the copper-pour cutouts (top and bottom). Select all, copy, paste into the V5 PCB. |
| `LightInk_SmallHelix_27x6_symbol_easyeda.json` | Its EasyEDA Std schematic symbol, one pin per pad: 1 `ANT` (feed), 2 `GND`, 3 `L3_TIP`, 4 `L3_ANT`, 5 `L4_ANT`. Open it, then *Save* to the library; footprint `LIGHTINK_SMALLHELIX_27X6`. |
| `LightInk_SmallHelix_27x6.kicad_mod` | The same for KiCad, with a keep-out zone. |
| `LightInk_DualHelix_32x8*` | The same for the dual-band helix. |
| `multiport.py` | A helix with a part's gap (or the loop's end) as extra ports in openEMS: any part there, from one run per port. |
| `momports.py` | MoM with a port in every turn's top trace: where an inductor in the helix splits the two modes as needed, for many helices at once (the V5 strip helix came from it). |
| `dualmode.py` `dualmode.json` | MoM screening of dual-band helices, copper loop and copper networks on openEMS runs. |
| `loopfit.py` | The copper loop on an openEMS run: impedance from a capped run, the loop's tap and inductance, totals. |
| `dualband.py` `dualband.json` | The best fixed part networks for both bands on the reference helix, also from VNA sweeps. |
| `tune.py` | Matching parts (real LCSC parts) from VNA measurements, one band. |
| `fdtd.py` | openEMS model of the helices on the watch board. |
| `compare.py` `options.json` | The reference helix with its best real parts per band: the yardstick of `dualband.py` and `dualmode.py`. |
| `parts.py` `parts_z.json` | The LCSC parts and their impedance from Murata's S-parameters. |
| `mom.py` `helix.py` `match.py` `validate.py` | The thin-wire MoM used to design them, and the matching maths. |
| `gen_footprint.py` | Writes the footprints and the previews from the simulated geometry. |
| `fdtd_*.json` | openEMS results: the V5 strip helix (`z3.45g2t_…_L24`, with its parts), the dual-band helix without and with its loop (`z8.4g5t_…`), the reference helix (`fdtd_433_*`, `fdtd_868_*`). |

## V5 strip helix, two inductors

### How it works

V5 has about 6 mm between the board's top edge and U9 (the radio module), 27 mm wide
where the 4 mm board corners allow. The helix in it:

| | |
|---|---|
| Turns | 33 from the feed: 23 at 0.8 mm pitch, 1 at 1.6 mm (turn 24, the inductor's room), 9 at 0.8 mm |
| Via rows | 3.45 mm apart (centres), 0.2 mm drill / 0.48 mm pad |
| Traces | half the pitch: 0.4 mm (0.8 mm on turn 24) |
| Ground pour | 2 mm below the inner via row: 5.7 mm from the outer via pads to the pour (6.0 mm keep-out) |
| Length | 27.2 mm, the feed at its right end |

No copper-only helix in this strip works in both bands: its second mode sits 2.3–2.8
times above the first or past 1.4 GHz (MoM, 11 helices, 1–2 mm to the ground), the bands 2.0
apart, and the pitch zones that close the gap in the big helix push the first mode out
of 433 MHz here. An inductor does it: in the top trace of turn 24 it sits where the
868 MHz mode's current is strong and the 433 MHz mode's is weak, so it pulls the upper
mode down faster. With 56 nH the modes are at 450 and 890 MHz on the wrist (openEMS),
both bands just below them (capacitive), and one shunt inductor at the feed matches
both, as the loop does for the big helix.

A copper loop instead of the shunt part (one part in all) does not work here: a 17 mm
loop 1 mm above the ground edge is also 1 mm under the inner via row, couples to the
helix and halves the 868 MHz radiation efficiency (0.50 → 0.28 %). The best loop with a
51 nH inductor gives −25.8 / −27.8 dB, detuned ±2 % −28.7 / −32.3 dB: the shunt part gains 3.7 dB
at 868 MHz, 5.5 dB detuned.

### Parts and footprint

| | Part | LCSC |
|---|---|---|
| In the helix (pads 4–3) | LQW18AN56NG00D, 56 nH 2 %, 0603 | C98079 (378 in stock 2026-12-03) |
| Shunt at the feed (pads 5–2) | LQW18AN11NG80D, 11 nH 2 %, 0603 | C2048900 |

- The footprint has three nets on five pads: `ANT` on pad 1 (the feed), pad 4 (the helix
  inductor's ANT side) and pad 5 (the shunt's ANT side), all joined by the helix copper;
  pad 2 `GND` (the shunt's ground pad, in the pour); pad 3 `ANT_TIP` (the helix past the
  inductor). In the schematic: pins 1, 4 and 5 on `ANT`, the 56 nH from pin 4 to pin 3,
  the 11 nH from pin 5 to pin 2 (`GND`), both placed on their lands.
- The 5 % part LQW18AN56NJ00D (C98080, 7.5k in stock) moves the 868 MHz mode by up to
  ±1.7 %; use the 2 % one.
- The shunt inductor shorts ANT to GND at DC, as the loop does.

### Placement on V5

- The outer via row along the board's top edge; on the V5 outline the outer vias run
  from 4.0 to 30.4 mm right of the ground pour's left edge (clear of the 4 mm corner
  arcs), the feed (pad 1) 30.8 mm from it, at the pour's edge.
- The keep-out (no copper on either layer, no pour): 29.5 × 6.0 mm, from the outer via
  row to the ground edge, the shunt's land included.
- Pad 1 is about 7 mm right of U9's ANT pin (pad 9) and 1.7 mm above it: a short
  50 Ω line between them (coplanar in the pour, ground vias along it), or move U9 right.
  The line's length does not change the match much (the antenna side is matched).
- Nothing metal close; the case, display and battery detune it (below).

### Expected performance

openEMS on the wrist, the measured impedance of the two parts, the shunt part with a
0.3 nH via to the pour. Totals as for the dual-band helix (fraction of the module's
50 Ω power that is radiated).

| | 433.92 MHz | 868 MHz |
|---|---|---|
| On the wrist | **−25.5 dB** | **−24.1 dB** |
| Worst band edge (433.05–434.79 / 863–870 MHz) | −25.6 dB | −24.5 dB |
| Detuned ±2 % | −27.7 dB | −26.8 dB |
| Off the wrist (on a table) | −20.9 dB | −17.3 dB |
| Radiation efficiency on the wrist / off it | 0.33 / 1.8 % | 0.50 / 2.9 % |
| Input on the wrist, without the shunt | 6.5 − j23.9 Ω | 12.1 − j33.2 Ω |
| Against the dual-band helix (−18.6 / −16.9 dB) | −6.9 dB | −7.2 dB |

Off the wrist the modes move up only 2 % / 1 % (460 / 898 MHz): the same shunt matches
both. The loss against the big helix is the height: 3.45 mm instead of 8.4 mm and 2 mm
instead of 5 mm to the ground keep the charge close to the ground edge. The two parts cost
0.8 / 0.6 dB against lossless ones (Q about 60 in the helix, 90 at the shunt).

Other parts (detuned ±2 % in brackets):

| In the helix | Shunt | 433.92 MHz | 868 MHz |
|---|---|---|---|
| 51 nH C162648 | 11 nH C2048900 | −26.2 (−29.0) dB | −27.1 (−30.2) dB |
| **56 nH C98079** | **11 nH C2048900** | **−25.5 (−27.7) dB** | **−24.1 (−26.8) dB** |
| 56 nH C98079 | 10 nH C668467 | −25.4 (−28.1) dB | −23.9 (−26.8) dB |
| 56 nH C98079 | 12 nH C341691 | −25.7 (−27.5) dB | −24.2 (−26.7) dB |
| 56 nH C98079 | none | −29.4 (−30.5) dB | −26.1 (−28.2) dB |
| 62 nH C162649 | 11 nH C2048900 | −26.9 (−29.9) dB | −25.9 (−28.5) dB |

### More room

With U9 1 mm lower, a 3 mm gap to the ground (same helix, the inductor one turn
closer to the feed: 97 nH in the MoM, which puts this one's 56 nH at 80, so about 68 nH)
doubles the radiation efficiency at 868 MHz (about +2.7 dB) and adds 0.3 dB at 433 MHz
(MoM, free space; not checked in openEMS). The gap is what counts: 1 mm more helix with
the same 2 mm gap lowers both modes 9 % and gains nothing (η 2.4 / 4.9 % against
2.5 / 7.2 % in the MoM).

### Tuning

Two knobs, measured at pad 1 (NanoVNA as for the dual-band helix, the watch closed,
on the wrist):
- The inductor in the helix sets the 868 MHz mode, the 433 MHz one less: one step down
  (56 → 51 nH) raises them 2.2 % and 1.2 %.
- The shunt sets the match: 10–12 nH stay within 0.3 dB.
- Modes low (case, display): cutting the last half turn at the open end raises both.

## Dual-band helix, no parts

### How it works

A helix this small resonates in its quarter-wave mode and again in its three-quarter
wave mode. On a uniform helix the second is about 2.5 times the first; the bands are
2.0 apart. The pitch moves them: close turns where a mode's current is strong add
inductance to that mode. From the feed:

| Zone | Turns | Pitch | Trace |
|---|---|---|---|
| Feed | 4 | 0.8 mm | 0.4 mm |
| Middle | 7 | 2.0 mm | 1.0 mm |
| Tip | 19 | 0.8 mm | 0.4 mm |

The 868 MHz current falls to zero at the end of the middle zone and reverses in the
tip, so the tip partly cancels the rest. A short tip keeps that small: MoM gives this
helix 5.0 Ω of radiation resistance at the upper mode against 1.9 Ω for a uniform
helix pulled to the same ratio with a fin to the ground (1.0 Ω at the lower mode).

On the wrist (openEMS) it resonates at 444 and 878 MHz: 7.4 − j19.8 Ω at 433.92 MHz
and 10.9 − j16.9 Ω at 868 MHz, radiation efficiency 1.6 % and 2.7 %. Both bands sit
just below a resonance, a little capacitive, so one shunt inductor matches both.

### The copper loop

That inductor is a 0.3 mm top-layer trace from the feed, 1 mm above the ground
edge, 24 mm along it (under the helix) and into the ground.

The loop does more than add an inductor. With it, the input on the wrist (openEMS)
fits

    Y_in = n² · Y_helix(f / k) + 1 / (jωL)

to 0.1/50 S over ±5 % (`loopfit.py`): L is close to the loop's inductance alone, n²
about 0.6 because the loop also taps the feed (the helix is seen through a
transformer, its resistance raised 1.6×), and k about 0.99 (the modes pulled 1 % down).
n² falls as the loop moves up from the ground edge: 0.6 at 1 mm, 0.45 at 2 mm, 0.3 at
4 mm (on another helix).

| Loop | L alone (free), 433 / 868 MHz | In place: n², L | Wrist 433 / 868 | Detuned ±2 % |
|---|---|---|---|---|
| 16 mm, 1 mm above the ground edge | 9.1 / 10.0 nH | 0.60 / 0.57, 8.9 / 9.5 nH | −19.9 / −16.3 dB | −25.4 / −21.1 dB |
| **24 mm, 1 mm above** | 13.8 / 16.8 nH | 0.62 / 0.55, 13.4 / 15.6 nH | **−18.6 / −16.9 dB** | −21.9 / −20.8 dB |
| 30 mm, 1 mm above | 17.6 / 24.1 nH | 0.62 / 0.55, 17.1 / 22.0 nH | −19.1 / −17.0 dB | −22.1 / −20.3 dB |
| 22 mm, 2 mm above | 16.3 / 19.3 nH | 0.51 / 0.43, 16.0 / 18.8 nH | −18.5 / −20.1 dB | −21.7 / −24.1 dB |

- 16 and 24 mm: full runs; 30 mm and 2 mm: 38 and 23 ns runs, the efficiency scaled as
  for 24 mm (Simulation, below).
- 24 mm is the best length: the fitted model gives 22–27 mm within 0.3 dB. A longer
  loop acts as a shorted stub, its L rising faster at 868 MHz.
- A part does no better: one 0402 inductor at pad 1 instead of the loop (11 nH, Q 50,
  no tap) gives −18.6 / −17.0 dB, detuned −20.9 / −19.6 dB.
- The MoM, whose ground is a wire grid, gives the loop 30 % more inductance and no
  tap: the loop numbers here are openEMS.
- It shorts the feed to ground for DC (and ESD). The module's ANT pin must not carry
  DC: check the module schematic (an RF switch output is normally AC coupled).

### Geometry

- Via rows 8.4 mm apart (centres), 32.4 mm long; vias 0.2 mm drill / 0.48 mm pad.
- Traces half the pitch: 0.4 mm with 0.4 mm space where dense, 1.0 mm in the middle.
- The ground pour 5 mm below the inner via row (13.4 mm from the outer row).
- Pad 1 (origin): the feed at the ground edge, where the 50 Ω line from the module ends.
  From it a 1 mm trace goes up to the first turn. Nothing goes between the module and pad 1.
- The loop: 0.3 mm, its centre 1 mm above the ground edge, from pad 1 to x = −24 mm.
- The copper is on net `ANT`: name the net from the module to pad 1 `ANT`, or rename it.
- Pad 2: the loop's end, half in the ground pour (GND). In KiCad the footprint is a net
  tie of pads 1 and 2. In EasyEDA the DRC reports the loop as a short to GND: that is intended.

### Placement

- At the top edge of the board, the outer via row on the edge.
- No copper on any layer between the outer via row and the ground pour, over the full
  length. The cutouts in the EasyEDA file do this.
- Nothing metal over or under it if possible: battery, display FPC, buzzer, screws.
- Module ANT to pad 1: a short 50 Ω line. On 0.6 mm FR4: coplanar with ground, 0.8 mm
  wide with 0.2 mm gaps (bottom layer solid ground, a row of vias each side), or a
  1.16 mm microstrip.
- The simulation assumes a 34 × 36 mm ground with the helix along its top edge. A
  different ground changes the tuning, not the method.

### Expected performance

openEMS on the wrist, the loop as above. Total = the fraction of the module's 50 Ω
power that is radiated, as in the tables below. "Detuned": the antenna moved 2 % up
or down in frequency (case, display, wrist), the worse of the two.

| | 433.92 MHz | 868 MHz |
|---|---|---|
| On the wrist | **−18.6 dB** | **−16.9 dB** |
| Worst band edge (433.05–434.79 / 863–870 MHz) | −18.7 dB | −17.2 dB |
| Detuned ±2 % | −21.9 dB | −20.8 dB |
| Off the wrist (free space; radiation efficiency from the MoM, about 14 / 31 %) | −19.6 dB (S11 −0.3 dB) | −11.0 dB (S11 −1.3 dB) |
| Input on the wrist | 67 − j16 Ω, S11 −13.9 dB | 21 − j1 Ω, S11 −8.0 dB |
| Radiation efficiency on the wrist | 1.46 % | 2.41 % |

Off the wrist the modes move up (best match at 464 and 893 MHz): 433 MHz is no better
than the reference helix with its 433 set (−20.0 dB off the wrist), 868 MHz 2 dB below
its 868 set. The wrist pulls the modes into the bands, so tune on the wrist.

### Compared with part networks

On the wrist, the same totals. Fixed networks on the reference helix: the best of every
topology up to that many parts (`dualband.py`), real LCSC parts at their worst
tolerance corner.

| Antenna and network | Parts | Wrist 433 / 868 | Detuned ±2 % |
|---|---|---|---|
| **Dual-band helix, copper loop** | **0** | **−18.6 / −16.9 dB** | −21.9 / −20.8 dB |
| Dual-band helix, an 11 nH 0402 at pad 1 instead of the loop (Q 50) | 1 | −18.6 / −17.0 dB | −20.9 / −19.6 dB |
| Reference helix, one fixed network | 1 | −30.5 / −24.0 dB | −31.1 / −24.2 dB |
| | 2 | −23.2 / −17.9 dB | −23.3 / −18.8 dB |
| | 3 | −21.8 / −16.7 dB | −22.1 / −17.0 dB |
| | 4 | −20.6 / −15.8 dB | −22.0 / −16.9 dB |
| | 6 | −20.5 / −15.2 dB | −22.2 / −16.3 dB |
| Reference helix, a part set per band (BOM change) | 2 | −18.6 / −13.1 dB | |

With no parts the dual-band helix matches the single-band set at 433 MHz and beats
every fixed network there by 2–12 dB. At 868 MHz it is level with the 3-part network,
1–1.7 dB below those with 4–6 parts (about 4 dB detuned: they are broader) and 3.8 dB
below the 868 set.

Other dual-band helices, openEMS on the wrist, each with the best ideal inductor at
pad 1 for its detuned case (a circuit: on this helix it gives −18.6 / −17.2 dB, the
real 24 mm loop −18.6 / −16.9 dB). Names:
`z<rows>g<gap to ground>[t]_<turns>x<pitch>[w<inner row>]_...` from the feed, `t` =
traces half the pitch, `_f<turn>b<bar>g<gap>` a fin to the ground, `_s<dx>x<dy>` the loop.

| Helix | Resonances on the wrist | Rad. eff. 433 / 868 | Ideal L | Wrist 433 / 868 | Detuned ±2 % |
|---|---|---|---|---|---|
| `z8.4g5t_4x0.8_7x2.0_19x0.8` (this one) | 444 / 878 MHz | 1.6 / 2.7 % | 12 nH | −18.6 / −17.2 dB | −20.9 / −19.3 dB |
| `z8.4g5t_3x0.8_7x2.0_20x0.8` | 446 / 919 MHz | 1.6 / 3.1 % | 17 nH | −19.4 / −20.6 dB | −21.2 / −22.5 dB |
| `z8.4g5t_3x0.8_8x2.0_17x0.8w9.5` (tip 3.9 mm from the ground) | 455 / 878 MHz | 1.7 / 3.0 % | 22 nH | −21.0 / −17.7 dB | −22.7 / −18.7 dB |
| `z7.4g6_6x2.0_25x0.8_f3b10g1` (fin at turn 3) | 438 / 921 MHz | 1.4 / 2.3 % | 10 nH | −20.9 / −20.0 dB | −23.9 / −21.4 dB |

Extra copper elements (a series meander, more loops, pads to the ground) gain under
0.3 dB, or trade one band for the other (`dualmode.py copper`).

### The 2nd harmonic

2 × 433.92 = 867.84 MHz is inside the 868 MHz band, so any antenna that serves both
bands without switching radiates the 433 MHz harmonic about as well as the carrier
(+1.6 dB here, against −28 dB with the reference helix's 433 MHz part set, whose
low-pass stops it). The
module's filter is built for 868–930 MHz and passes it. What leaves the watch is then
the PA's own 2nd harmonic: measure it (an SDR at 867.84 MHz while sending at
433.92 MHz) against the spurious limit of EN 300 220, and lower the 433 MHz power if
needed. Receiving is not affected.

### Tuning without parts

The case, display and battery put dielectric near the helix and lower both
resonances. Measure with a NanoVNA at pad 1 (thin coax, centre to pad 1, shield to the
pour next to it, the loop in place), the watch closed and on the wrist:

| | Modes 2 % low | As simulated | Modes 2 % high |
|---|---|---|---|
| 433.92 MHz | 11 + j5 Ω | 67 − j16 Ω, S11 −14 dB | 36 + j88 Ω |
| 868 MHz | 9 + j34 Ω | 21 − j1 Ω, S11 −8 dB | 129 − j93 Ω |

- Modes low (the likely case): cut the last trace at the open end (left, half a turn).
  Each one raises the lower mode about 1.5 % and the upper one 0.8 %.
- The loop's length matters less: 16–30 mm stay within 1.5 dB at the band centres.
  If a part ever helps, cut the loop at pad 2 and fit an 0402 inductor across the cut
  (it adds to the loop's L).

## Reference: 16-turn helix with a part set per band

The yardstick for the two designs (`compare.py`, `options.json`; `dualband.py` and
`dualmode.py` score against it): a uniform helix, 16 turns, 31.4 × 5.4 mm between via
centres, 1.0 mm traces, the ground 8 mm below the inner via row, with the best real
parts (a pi network at the feed) for each band. It is the best single-band antenna
found, but the BOM decides the band and it needs 14 mm of board: no footprint is kept.

| | 433.92 MHz | 868 MHz |
|---|---|---|
| Alone, free / wrist (openEMS) | 2.1 − j264 / 4.2 − j214 Ω | 5.0 − j2.6 / 10.6 + j32.4 Ω |
| Radiation efficiency, free / wrist | 27.3 / 2.9 % | 69.7 / 5.2 % |
| With its part set, on the wrist / off it | **−18.6** / −20.0 dB | **−13.1** / −8.9 dB |

- **The wrist dominates.** Every antenna loses about the same to the arm. The thin-wire
  MoM got the free-space case right but missed this absorption, so its on-wrist totals
  were 7–11 dB too optimistic: the numbers here are openEMS.
- At 433 MHz the antenna is a small capacitor and the series inductor's loss is close
  to its radiation resistance; FR4 loss is the other big one.
- The 433 MHz part set is a low-pass (shunt C, series L): it radiates the 2nd harmonic
  28 dB below the carrier on the wrist.

Other antennas, on the same board in openEMS with their best real parts, all came out
below it (their runs: `git show df1744f:hardware/antenna/`):
- The LCSC library helix ("ANTENNA 433MHZ HELICAL PCB 0.8MM", 12 turns, 25 × 6 mm):
  0.6 dB less at 868 MHz, 2.5 dB less at 433 MHz.
- The V4 meander ("ANTENNA 868MHZ", 10 × 3.2 mm): 15 dB less at 868 MHz; its feed row
  0.76 mm from the ground pour mirrors its currents.
- An external spring (20 turns of 0.6 mm wire, 4.25 × 18.5 mm) straight on the module:
  about 20 dB less. It resonates between the bands (540–680 MHz), so it takes in
  0.2–2 % of the power.

## Measuring with a NanoVNA

1. Solder a short thin coax at the feed: centre to pad 1 (or to the antenna-side pad of
   the matching parts, not placed), shield to the ground pour next to it. A ferrite
   clamp on the coax close to the watch keeps it from becoming part of the antenna.
2. Calibrate open/short/load at the end of the coax (solder them on a spare coax cut to
   the same length), or calibrate at the SMA and set the electrical delay until an open
   at the coax end reads open.
3. Measure with the watch closed (display, battery, case): once on the wrist, once on
   the table. Export the S11 (`.s1p`).
4. `python3 dualband.py tune wrist.s1p table.s1p`: part networks for both bands on the
   measured antenna (`MAX_PARTS` limits their size). `python3 tune.py 868 wrist.s1p
   table.s1p`: a pi network (P1, S, P2) for one band; `--keep-s <LCSC#>` keeps an
   inductor already fitted. Both use the parts' measured impedance and tolerances.
5. The final check is received power: transmit from the watch at a fixed distance, read
   the RSSI on another radio, and try the parts one value up and down.

## Simulation

### openEMS (`fdtd.py`)

FDTD, openEMS v0.37.0. The model: the 0.6 mm FR4 board (εr 4.4,
tan δ 0.02), 35 µm copper sheets for traces, thin PEC wires for vias, the 34 × 36 mm
ground as solid metal, a 50 Ω lumped port at the ground edge, 0.25 mm mesh on the
antenna, PML boundaries, radiation efficiency from the near-to-far-field box over the
accepted power. Wrist: a 60 × 120 × 40 mm muscle block (εr 56.9 / 55.1, σ 0.81 /
0.93 S/m at 433 / 868 MHz) 8 mm under the board.

Checks, on the reference helix:

- **The wrist model**: with 1.5 mm skin and 3 mm fat over the muscle (Gabriel's values, `layered`) the helix's impedance moves by less than 1.5 Ω and the radiation efficiency is 2.8 % (433) and 6.6 % (868), against 2.9 % and 5.2 % on bare muscle. The "wrist" sets then give −18.8 dB and −12.2 dB: the bare muscle block is, if anything, pessimistic.
- **The mesh**: the helix at 868 MHz, free, on a 0.35 / 0.25 / 0.18 mm mesh: self-resonance 870 / 872 / 875 MHz, Z 4.98 − j1.3 / 5.0 − j2.6 / 5.1 − j3.9 Ω, radiation efficiency 70.4 / 69.7 / 68.9 %. Converged at 0.25 mm.
- **MoM against openEMS**: the same efficiencies in free space (table), and the self-resonance about 7 % lower in openEMS (869 against 936 MHz); MoM's wrist misses the absorption.

| Band | Case | openEMS Z | MoM Z | openEMS rad. eff. | MoM |
|---|---|---|---|---|---|
| 433 | free | 2.1 − j264 | 2.9 − j312 | 27.3 % | 23.9 % |
| 433 | wrist | 4.2 − j214 | 3.9 − j258 | 2.9 % | 23.1 % |
| 868 | free | 5.0 − j2.6 | 5.5 − j36.7 | 69.7 % | 68.7 % |
| 868 | wrist | 10.6 + j32.4 | 7.4 + j1.8 | 5.2 % | 69.2 % |

Each run takes 10–30 min on 4 threads.

The dual-band helices (`--antenna <name>`, names as in `dualmode.py`) run as `both`:
the two bands in one run, the FR4 and tissue losses set at 650 MHz. On the reference helix
this gives the same as the two runs to 0.3 dB (433 MHz radiation efficiency 2.7 against
2.9 %, 868 MHz 5.2 against 5.2 %). The mesh puts lines on every via row (a zone with its
own width included) and runs 0.2 mm where the pitch is under 1.2 mm. A run takes about
2.5 h on 4 threads with `--end 1e-4`.

With its loop a helix rings for hours (Q about 30 in both bands). After the first 10 ns
the port voltage and current are a sum of damped exponentials, so `loopfit.py` fits them
with the matrix pencil and extends them: the first 18 ns give the impedance of the full
77 ns run of the 16 mm loop to 0.1 Ω (`--ns 20` stops a run there, about 40 min on 8
threads). The radiation efficiency needs the full run (nf2ff): with the loop it is 5 %
below the helix alone in both bands with the 16 mm loop, 9 % with the 24 mm one, whose
ratio `loopfit.py` uses for capped runs.

A part in the helix (`_L<turn>`) is a 1 mm gap in that turn's top trace with a second
50 Ω port; `_s<dx>x<dy>p` puts one more at the loop's ground end. `--excite k` drives
port k with the others as 50 Ω loads, each run writes the ports' voltages and currents
and the far field (`ports.npz`). FDTD is linear, so `multiport.py` mixes the runs to put
any part (or a short, an open) on the extra ports: the feed impedance and the radiation
efficiency (the far fields added) without a run per part. The passive ports read
−50.0 Ω and the far-field power matches openEMS's to 2–7 %, scaled to it. The 50 Ω in
the gap damps the helix: 25 min per run on 8 threads (55–75 min with the loop).

To install (Ubuntu):

```
sudo apt-get install build-essential cmake git libhdf5-dev libboost-all-dev libtinyxml-dev \
    zlib1g-dev libvtk9-dev libvtk9-qt-dev qt6-5compat-dev libcgal-dev python3-dev python3-venv
git clone --recursive --branch v0.37.0 https://github.com/thliebig/openEMS-Project.git
cd openEMS-Project && ./update_openEMS.sh ~/opt/openEMS --python
```

Then, with the venv it creates (`~/opt/openEMS/venv`) for `fdtd.py`, and a python3
with numpy and scipy for the rest:

```
~/opt/openEMS/venv/bin/python fdtd.py 868 wrist                 # the reference helix
~/opt/openEMS/venv/bin/python fdtd.py both wrist --antenna z8.4g5t_4x0.8_7x2.0_19x0.8 --end 1e-4 --threads 4
~/opt/openEMS/venv/bin/python fdtd.py both wrist --antenna z8.4g5t_4x0.8_7x2.0_19x0.8_s-24x1 --ns 20 --threads 8
python3 loopfit.py /tmp/lightink_fdtd/z8.4g5t_4x0.8_7x2.0_19x0.8_s-24x1_both_wrist z8.4g5t_4x0.8_7x2.0_19x0.8
~/opt/openEMS/venv/bin/python fdtd.py both free --antenna loop8.4g5_s-24x1 --end 1e-4   # the loop alone: L
~/opt/openEMS/bin/AppCSXCAD /tmp/lightink_fdtd/868_wrist/geometry.xml   # look at the model
python3 compare.py                                              # the reference's part sets, options.json
```

### MoM (`mom.py`)

The design tool: a thin-wire method of moments written for this, fast enough to
sweep the geometry (turns, gap, length).

- Mixed-potential EFIE, rooftop basis functions, Galerkin, delta-gap feed at the ground edge.
- Copper loss from the skin resistance (×1.5 on traces, ×1.2 on vias and ground for edge crowding and roughness).
- FR4: quasi-static image series of the dielectric slab, checked against the Sommerfeld integral to 4 digits (`validate.py`).
- Wrist: a muscle half-space 8 mm under the board, as one quasi-static image: good for the detuning, but it misses most of the body absorption (above).
- Ground pour: a 3 mm wire grid, 34 × 36 mm.
- Checks: half-wave dipole resonance at 0.474 λ, 71 Ω, radiation efficiency 1.000 without loss.

```
python3 validate.py                                             # the MoM checks
python3 gen_footprint.py z3.45g2t_23x0.8_1x1.6_9x0.8_L24 SmallHelix_27x6        # the V5 strip helix
python3 gen_footprint.py z8.4g5t_4x0.8_7x2.0_19x0.8_s-24x1 DualHelix_32x8       # the dual-band one
python3 dualmode.py z8.4g5t_4x0.8_7x2.0_19x0.8 # MoM sweep of a dual-band helix (dualmode.json)
python3 dualmode.py stub z8.4g5t_4x0.8_7x2.0_19x0.8    # the best ideal shunt inductor on its openEMS run
MAX_PARTS=3 python3 dualband.py ours          # the best fixed part networks for both bands
python3 dualband.py table                     # their tables (dualband.json)
```

Not modelled: the display, battery, case, components and the module itself. These move the resonance, hence the VNA step.
