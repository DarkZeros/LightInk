"""openEMS (FDTD) model of the antennas on the watch board, to check the MoM results
and compare footprints.

    python fdtd.py <433|868|both> <free|wrist|layered> [--antenna ours|lcsc|v4|spring|z...]
                   [--res 0.25] [--sim DIR] [--threads N] [--end 1e-5] [--ns T] [--excite N]
                   [--setup-only]

Run it with the python of the openEMS venv. Writes fdtd_<band>_<case>.json here for
our helix, fdtd_<antenna>_<band>_<case>.json for the others (impedance over the
band, radiation efficiency at the band centre), and the model as <sim>/geometry.xml
(open it with AppCSXCAD to check the geometry). --ns stops after T ns of simulated
time and writes nothing here: a helix with its loop rings for hours, loopfit.py takes
its impedance from the first 20 ns. A helix with a part gap (_L<turn>) has two ports:
run it with --excite 1, 2 (3 with a loop port), each writes <sim>/ports.npz, and multiport.py
puts any part in the gap.

Model (mm): x along the board's top edge, y into the board, z normal (bottom
copper z = 0, top z = h). Common to all antennas:
- 0.6 mm FR4 board 34 mm wide, from the antenna's outer edge to the end of a
  34 x 36 mm ground (solid metal through the board = ground on both layers with
  stitching); the V4 ground pour is this size too
- traces and pads: 35 um copper sheets, vias: thin PEC wires
- a 50 ohm port at the ground edge
- wrist: 60 x 120 x 40 mm muscle block 8 mm under the board; "layered": the same
  block as 1.5 mm skin, 3 mm fat and muscle
FR4 and muscle losses are set for the band, so each band is its own run; "both"
runs the two bands at once with the losses at 650 MHz (for screening).

Antennas:
- ours: the 16-turn helix of gen_footprint.py / study.geometry(16), outer via row
  at y = 0, inner row at y = W, ground from y = W + 8; the feed is a 1 mm trace
  from the inner row to the port
- lcsc: the EasyEDA library "ANTENNA 433MHZ HELICAL PCB 0.8MM" (lcsc_helix.py):
  12 turns, 24 x 5 mm, top straight, bottom slanted, fed from the outer row; on
  the same board, feed end and ground gap as ours
- v4: the "ANTENNA 868MHZ" meander of the V4 board where V4 has it: 9 rows of
  0.254 mm trace at 0.4 mm pitch, 10 mm long, the feed row 0.76 mm from the
  ground edge, the board edge 5.2 mm from the ground; the port goes from the
  feed pad straight down to the ground
- z...: a helix named as in dualmode.parse() (zones of pitches, fins, the copper
  loop), its feed end where ours has it or at _x<mm>; via rows on mesh lines; _L<turn>:
  a PART_GAP gap in the middle of that turn's top trace, a second 50 ohm port; _s..p: one
  more at the loop's ground end
- loop<W>g<gap>_s<dx>x<dy>: the feed trace and the loop of such a helix alone (its
  inductance: run "both free")
- spring: an external wire helix (spring.py: 20 turns of 0.6 mm wire, 18.5 mm
  long, 4.25 mm outside diameter) along the board edge, 1 mm past it, axis at the
  top copper; the board ends 2 mm past the ground; a 0.6 mm top trace from the
  port to the board edge and a wire lead to the first turn; no matching. The wire
  is PEC (0.1 mm mesh around it): spring.py adds its copper loss
"""
import argparse
import json
import os
import time
import numpy as np

from CSXCAD import ContinuousStructure
from openEMS import openEMS
from openEMS.physical_constants import C0, EPS0

BOARD = dict(h=0.6, gnd_w=34.0, gnd_h=36.0, port=0.5)
PART_GAP = 1.0     # mm: the gap (port) for a part in a helix trace, an 0402 or 0603 body
ANTENNAS = {
    "ours": dict(kind="helix", style="angled", turns=16, length=31.4, width=5.4, trace=1.0, cap=1.0,
                 x0=1.3, gap=8.0, edge=0.8),
    "lcsc": dict(kind="helix", style="straight", turns=12, length=24.0, width=5.0, trace=1.0, cap=0.76,
                 x0=32.7 - 24.0, gap=8.0, edge=0.8),
    # from hardware/pcb/v4/pcb_easyeda.json, x from the ground's left edge
    "v4": dict(kind="meander", x=(21.59, 31.59), rows=9, row0=0.762, pitch=0.4, stub=0.3, trace=0.254,
               board=5.207),
    "spring": dict(kind="spring", turns=20, length=18.5, d_out=4.25, wire=0.6, board=2.0, clear=1.0,
                   x_feed=32.7, fine=0.1),
}
FR4 = dict(eps=4.4, tand=0.02)
# tissue (eps_r, sigma S/m), Gabriel; "layered" puts skin and fat (thickness mm) over the muscle
BANDS = {
    "433": dict(f0=433.92e6, span=25e6, exc=(0.55e9, 0.45e9), muscle=(56.9, 0.805),
                layers=(("skin", 1.5, 46.1, 0.70), ("fat", 3.0, 5.57, 0.042))),
    "868": dict(f0=868.0e6, span=50e6, exc=(0.85e9, 0.35e9), muscle=(55.1, 0.93),
                layers=(("skin", 1.5, 41.6, 0.86), ("fat", 3.0, 5.46, 0.051))),
    # both bands in one run, FR4 and tissue losses set at 650 MHz: for screening
    "both": dict(f0=650e6, span=400e6, exc=(0.65e9, 0.40e9), muscle=(56.0, 0.87), fs=("433", "868"),
                 layers=(("skin", 1.5, 43.8, 0.78), ("fat", 3.0, 5.5, 0.047))),
}
WRIST = dict(gap=8.0, w=60.0, l=120.0, t=40.0)


def geometry(name):
    """An ANTENNAS entry, or a helix named as in dualmode.parse(), its feed end where ours has
    it. The shunt loop: a 0.3 mm trace from the feed dy above the ground edge, dx along x,
    down into the ground."""
    if name in ANTENNAS:
        return ANTENNAS[name]
    if name.startswith("loop"):     # loop<W>g<gap>_s<dx>x<dy>: the feed trace and the loop alone
        w, rest = name[4:].split("g", 1)
        gap, s = rest.split("_s")
        return dict(ANTENNAS["ours"], turns=0, width=float(w), gap=float(gap), res=0.2,
                    shunt=tuple(float(v) for v in s.split("x")))
    import dualmode
    g = dualmode.parse(name)
    p = [q for q, _ in g["branches"][0][1]]
    o = ANTENNAS["ours"]
    return dict(o, turns=0, length=g["length"], width=g["width"], gap=g["gap"], trace=g["trace"],
                cap=min(1.0, 0.6 * min(p)), x0=(g["feed_x"] or o["x0"] + o["length"]) - g["length"],
                branches=g["branches"], res=0.2 if min(p) < 1.2 else 0.25, taper=g["taper"], fins=g["fins"],
                shunt=g["shunt"], part=g["part"], loop_port=g["loop_port"])


def octagon(xc, yc, d):
    a = np.radians(22.5 + 45 * np.arange(8))
    r = d / 2 / np.cos(np.radians(22.5))
    return [list(xc + r * np.cos(a)), list(yc + r * np.sin(a))]


def strip(a, b, w):
    d = np.subtract(b, a)
    n = np.array([-d[1], d[0]]) / np.hypot(*d) * w / 2
    pts = [a + n, b + n, b - n, a - n]
    return [[p[0] for p in pts], [p[1] for p in pts]]


def lines(fixed, fills):
    """Fixed lines (exact: thin vias must sit on them), then each fill (lo, hi, step)
    splits the gaps inside [lo, hi] evenly into cells of at most step."""
    out = np.unique(np.round(np.asarray(fixed, float), 6))
    for lo, hi, step in fills:
        out = np.unique(np.concatenate([out, [lo, hi]]))
        new = []
        for a, b in zip(out[:-1], out[1:]):
            if a >= lo and b <= hi:
                n = int(np.ceil((b - a) / step - 1e-9))
                new += list(np.linspace(a, b, n + 1)[1:-1])
        out = np.unique(np.concatenate([out, new]))
    return out


def helix(CSX, cu, a, h):
    N, L, W, w = a.get("turns", 0), a["length"], a["width"], a["trace"]
    p = L / N if N else 0.0
    xe = a["x0"] + L
    yg = W + a["gap"]
    vias = CSX.AddMetal("vias")
    vx, vy, fins, parts = [], [], [], []

    def via(xv, yv):
        xv, yv = round(float(xv), 6), round(float(yv), 6)
        vias.AddBox([xv, yv, 0], [xv, yv, h], priority=20)
        for z in (0, h):
            cu.AddPolygon(octagon(xv, yv, a["cap"]), "z", z, priority=10)
        vx.append(xv)
        vy.append(yv)

    if a["style"] == "straight":
        # feed via on the outer row, bottom slanted to the next inner via, top straight back out
        for k in range(N):
            x = xe - k * p
            via(x, 0.0)
            cu.AddPolygon(strip(np.array([x, 0.0]), np.array([x - p, W]), w), "z", 0, priority=10)
            via(x - p, W)
            cu.AddBox([x - p - w / 2, 0, h], [x - p + w / 2, W, h], priority=10)
        via(xe - N * p, 0.0)
        cu.AddBox([xe - w / 2, 0, h], [xe + w / 2, yg - BOARD["port"], h], priority=10)
    elif a.get("branches"):
        # angled turns from the feed, each branch to the left (-1) or right (+1); a turn is a
        # pitch or (pitch, width), width = its inner row (default W)
        yf, inner = W, []
        for d, pitches in a["branches"]:
            x, y0 = xe, None
            for k, t in enumerate(pitches):
                q, y1 = (t, W) if np.isscalar(t) else t
                q *= d
                y0 = y1 if y0 is None else y0
                yf = y0 if k == 0 else yf
                wt = min(1.0, abs(q) / 2) if a.get("taper") else w
                A, B = np.array([x, y0]), np.array([x + q / 2, 0.0])
                if a.get("part") == k + 1:
                    # a PART_GAP gap in the middle of the trace: the part's port
                    ym = y0 / 2
                    P1, P2 = (A + (yv - y0) / -y0 * (B - A) for yv in (ym + PART_GAP / 2, ym - PART_GAP / 2))
                    cu.AddPolygon(strip(A, P1, wt), "z", h, priority=10)
                    cu.AddPolygon(strip(P2, B, wt), "z", h, priority=10)
                    xm = (P1[0] + P2[0]) / 2
                    parts.append(([xm - wt / 2, ym - PART_GAP / 2, h], [xm + wt / 2, ym + PART_GAP / 2, h]))
                    vx += [xm - wt / 2, xm + wt / 2]
                    vy += [ym - PART_GAP / 2, ym + PART_GAP / 2]
                else:
                    cu.AddPolygon(strip(A, B, wt), "z", h, priority=10)
                cu.AddPolygon(strip(np.array([x + q / 2, 0.0]), np.array([x + q, y1]), wt), "z", 0, priority=10)
                for xv, yv in ((x + q / 2, 0.0), (x + q, y1)):
                    via(xv, yv)
                x, y0 = x + q, y1
                inner.append((x, y1))
        for k, bar, gap in a.get("fins", ()):
            # 0.4 mm trace from the turn's inner via, 1 mm bar gap from the ground edge
            xk, yk = inner[k]
            yb = yg - gap - 0.5
            cu.AddBox([xk - 0.2, yk, h], [xk + 0.2, yb, h], priority=10)
            cu.AddBox([xk - bar / 2, yb - 0.5, h], [xk + bar / 2, yb + 0.5, h], priority=10)
            fins += [(xk - bar / 2, xk + bar / 2), (yb - 0.5, yb + 0.5)]
        w = 1.0 if a.get("taper") else w
        cu.AddPolygon(octagon(xe, yf, max(a["cap"], w)), "z", h, priority=10)
        cu.AddBox([xe - w / 2, yf, h], [xe + w / 2, yg - BOARD["port"], h], priority=10)
    else:
        for k in range(N):
            x = xe - k * p
            cu.AddPolygon(strip(np.array([x, W]), np.array([x - p / 2, 0.0]), w), "z", h, priority=10)
            cu.AddPolygon(strip(np.array([x - p / 2, 0.0]), np.array([x - p, W]), w), "z", 0, priority=10)
            for xv, yv in ((x - p / 2, 0.0), (x - p, W)):
                via(xv, yv)
        cu.AddPolygon(octagon(xe, W, a["cap"]), "z", h, priority=10)
        cu.AddBox([xe - w / 2, W, h], [xe + w / 2, yg - BOARD["port"], h], priority=10)
    port = ([xe - w / 2, yg - BOARD["port"], h], [xe + w / 2, yg, h])
    fx, fy = [xe - w / 2, xe + w / 2, xe] + vx + [v for p in fins[0::2] for v in p], \
        [0, W, yg - BOARD["port"]] + vy + [v for p in fins[1::2] for v in p]
    if a.get("shunt"):
        dx, dy = a["shunt"]
        ws, xs, ys = 0.3, xe + dx, yg - dy
        cu.AddBox([min(xe, xs) - ws / 2, ys - ws / 2, h], [max(xe, xs) + ws / 2, ys + ws / 2, h], priority=10)
        ye = yg - BOARD["port"] if a.get("loop_port") else yg
        cu.AddBox([xs - ws / 2, ys - ws / 2, h], [xs + ws / 2, ye, h], priority=10)
        if a.get("loop_port"):
            parts.append(([xs - ws / 2, ye, h], [xs + ws / 2, yg, h]))
        fx += [xs - ws / 2, xs + ws / 2]
        fy += [ys - ws / 2, ys + ws / 2]
    return dict(y0=-a["edge"], yg=yg, port=port, ports=parts, fx=fx, fy=fy, fine_y=max([W] + vy) + 1.0)


def meander(CSX, cu, a, h):
    yg = a["board"]                       # board edge at y = 0
    w, xl, xr = a["trace"], a["x"][0], a["x"][1]
    ys = [yg - a["row0"] - i * a["pitch"] for i in range(a["rows"])]
    for i, y in enumerate(ys):
        x1 = xr + w / 2 if i < a["rows"] - 1 else xl + a["stub"]
        cu.AddBox([xl - w / 2, y - w / 2, h], [x1, y + w / 2, h], priority=10)
        if i < a["rows"] - 1:             # to the next row, right end after even rows
            xc = xr if i % 2 == 0 else xl
            cu.AddBox([xc - w / 2, ys[i + 1], h], [xc + w / 2, y, h], priority=10)
    port = ([xl - w / 2, ys[0] + w / 2, h], [xl + w / 2, yg, h])
    fy = [y + d for y in ys for d in (-w / 2, 0, w / 2)]
    fx = [x + d for x in (xl, xr) for d in (-w / 2, 0, w / 2)] + [xl + a["stub"]]
    return dict(y0=0.0, yg=yg, port=port, fx=fx, fy=fy, fine_y=yg)


def spring(CSX, cu, a, h):
    yg, w, xe = a["board"], a["wire"], a["x_feed"]
    r = (a["d_out"] - w) / 2
    yc, zc = -a["clear"] - a["d_out"] / 2, h
    th = np.linspace(0, 2 * np.pi * a["turns"], a["turns"] * 24 + 1)
    pts = [list(xe - a["length"] * th / th[-1]), list(yc + r * np.cos(th)), list(zc + r * np.sin(th))]
    coil = CSX.AddMetal("spring")
    coil.AddWire(pts, w / 2, priority=20)
    coil.AddWire([[xe, xe], [0.0, yc + r], [h, zc]], w / 2, priority=20)
    cu.AddBox([xe - w / 2, 0, h], [xe + w / 2, yg - BOARD["port"], h], priority=10)
    port = ([xe - w / 2, yg - BOARD["port"], h], [xe + w / 2, yg, h])
    c = a["fine"]
    rc = a["d_out"] / 2 + 0.4
    return dict(y0=0.0, yg=yg, port=port, fx=[xe - w / 2, xe + w / 2, xe], fy=[0.0, yg - BOARD["port"]],
                fine_y=yg,
                fills=dict(x=[(xe - a["length"] - 0.6, xe + 0.6, c)], y=[(yc - rc, 0.3, c)], z=[(zc - rc, zc + rc, c)]))


def build(antenna, band, case, res, end=1e-5, excite=1):
    a, b = geometry(antenna), BANDS[band]
    h, gw = BOARD["h"], BOARD["gnd_w"]
    f0, fc = b["exc"]

    # CFL timestep: 1.7x the default (Rennings) one on this mesh
    FDTD = openEMS(NrTS=600000, EndCriteria=end, TimeStepMethod=1)
    FDTD.SetGaussExcite(f0, fc)
    FDTD.SetBoundaryCond(["PML_8"] * 6)
    CSX = ContinuousStructure()
    FDTD.SetCSX(CSX)
    mesh = CSX.GetGrid()
    mesh.SetDeltaUnit(1e-3)

    cu = CSX.AddConductingSheet("copper", conductivity=5.8e7, thickness=35e-6)
    g = dict(helix=helix, meander=meander, spring=spring)[a["kind"]](CSX, cu, a, h)
    y0, yg = g["y0"], g["yg"]
    y_end = yg + BOARD["gnd_h"]

    kappa = 2 * np.pi * b["f0"] * EPS0 * FR4["eps"] * FR4["tand"]
    fr4 = CSX.AddMaterial("FR4", epsilon=FR4["eps"], kappa=kappa)
    fr4.AddBox([0, y0, 0], [gw, y_end, h], priority=0)
    gnd = CSX.AddMetal("gnd")
    gnd.AddBox([0, yg, 0], [gw, y_end, h], priority=10)
    ports = [FDTD.AddLumpedPort(i + 1, 50, p0, p1, "y", 1.0 if i + 1 == excite else 0.0, priority=5)
             for i, (p0, p1) in enumerate([g["port"]] + g.get("ports", []))]

    m_eps, m_sig = b["muscle"]
    cx, cy = gw / 2, (y0 + y_end) / 2
    tx = (cx - WRIST["w"] / 2, cx + WRIST["w"] / 2)
    ty = (cy - WRIST["l"] / 2, cy + WRIST["l"] / 2)
    tz = (-WRIST["gap"] - WRIST["t"], -WRIST["gap"])
    zl = []
    if case != "free":
        z = tz[1]
        for name, t, eps, sig in (b["layers"] if case == "layered" else ()):
            layer = CSX.AddMaterial(name, epsilon=eps, kappa=sig)
            layer.AddBox([tx[0], ty[0], z - t], [tx[1], ty[1], z], priority=1)
            z -= t
            zl.append(z)
        tissue = CSX.AddMaterial("muscle", epsilon=m_eps, kappa=m_sig)
        tissue.AddBox([tx[0], ty[0], tz[0]], [tx[1], ty[1], z], priority=1)

    # same mesh for free and wrist
    lam_t = C0 / (b["f0"] + b["span"]) / np.sqrt(m_eps) * 1e3
    t_res = min(4.0, lam_t / 15)
    max_res = C0 / (f0 + fc) / 1e-3 / 20
    air = 150.0
    fills = g.get("fills", {})
    mx = lines([0, gw] + g["fx"], fills.get("x", []) + [(0, gw, res), (tx[0], tx[1], t_res)])
    my = lines([y0, yg, y_end] + g["fy"], fills.get("y", []) +
               [(y0, g["fine_y"], res), (g["fine_y"], yg + 3, 2 * res), (ty[0], ty[1], t_res)])
    mz = lines(list(np.linspace(0, h, 5)) + [tz[0], tz[1]] + zl, fills.get("z", []) + [(tz[0], tz[1], t_res)])
    mesh.AddLine("x", mx)
    mesh.AddLine("y", my)
    mesh.AddLine("z", mz)
    mesh.AddLine("x", [-air, gw + air])
    mesh.AddLine("y", [-air, y_end + air])
    mesh.AddLine("z", [tz[0] - air, air])
    mesh.SmoothMeshLines("all", max_res, 1.4)
    nf2ff = FDTD.CreateNF2FFBox(frequency=[BANDS[k]["f0"] for k in b.get("fs", (band,))])
    return FDTD, CSX, ports, nf2ff, [len(mesh.GetLines(d)) for d in range(3)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("band", choices=BANDS)
    ap.add_argument("case", choices=("free", "wrist", "layered"))
    ap.add_argument("--antenna", default="ours", help="ours, lcsc, v4, spring or a z... helix (see geometry())")
    ap.add_argument("--res", type=float, default=None, help="mesh (mm) at the antenna, default 0.25 or the antenna's")
    ap.add_argument("--sim", default=None)
    ap.add_argument("--threads", type=int, default=0)
    ap.add_argument("--end", type=float, default=1e-5, help="energy end criterion; 1e-4 to screen")
    ap.add_argument("--ns", type=float, default=None,
                    help="stop after this much simulated time and keep only the port series (loopfit.py)")
    ap.add_argument("--excite", type=int, default=1,
                    help="the port driven (1 the feed, 2 a part's gap); others are 50 ohm loads")
    ap.add_argument("--setup-only", action="store_true")
    a = ap.parse_args()
    here = os.path.dirname(os.path.abspath(__file__))
    res0 = geometry(a.antenna).get("res", 0.25)
    name = ("" if a.antenna == "ours" else a.antenna + "_") + f"{a.band}_{a.case}" + \
        ("" if a.res in (None, res0) else f"_res{a.res:g}") + ("" if a.excite == 1 else f"_e{a.excite}")
    a.res = a.res or res0
    sim = os.path.abspath(a.sim or os.path.join("/tmp", "lightink_fdtd", name))
    os.makedirs(sim, exist_ok=True)

    FDTD, CSX, ports, nf2ff, ncells = build(a.antenna, a.band, a.case, a.res, a.end, a.excite)
    port = ports[0]
    if a.ns:
        FDTD.SetMaxTime(a.ns * 1e-9)
    CSX.Write2XML(os.path.join(sim, "geometry.xml"))
    print("mesh", ncells, "cells %.2f M" % (np.prod(ncells) / 1e6), flush=True)
    t = time.time()
    FDTD.Run(sim, cleanup=True, setup_only=a.setup_only, numThreads=a.threads)
    if a.setup_only:
        return
    if a.ns:
        print(f"{name}: {a.ns:g} ns in {(time.time() - t) / 60:.1f} min, port series in {sim}", flush=True)
        return
    run_s = time.time() - t

    b = BANDS[a.band]
    theta = np.arange(0, 181, 3.0)
    phi = np.arange(0, 360, 5.0)
    keys = b.get("fs", (a.band,))
    nf = nf2ff.CalcNF2FF(sim, [BANDS[k]["f0"] for k in keys], theta, phi,
                         center=[BOARD["gnd_w"] / 2 * 1e-3, 20e-3, 0])
    if len(ports) > 1:
        # every port's voltage and current and the far field, for multiport.py
        fp = np.unique(np.concatenate([np.arange(250e6, 1050e6 + 1, 2.5e6), np.arange(400e6, 470e6 + 1, 0.5e6),
                                       np.arange(820e6, 915e6 + 1, 1e6), [BANDS[k]["f0"] for k in keys]]))
        V, I = [], []
        for p in ports:
            p.CalcPort(sim, fp)
            V.append(p.uf_tot)
            I.append(p.if_tot)
        np.savez(os.path.join(sim, "ports.npz"), f=fp, V=np.array(V), I=np.array(I),
                 f0=[BANDS[k]["f0"] for k in keys], Eth=np.array(nf.E_theta), Eph=np.array(nf.E_phi),
                 theta=theta, phi=phi, r=nf.r, Prad=np.array(nf.Prad), run_s=run_s)
        print(f"{name}: {len(ports)} ports, {run_s / 60:.1f} min, ports.npz in {sim}", flush=True)
        return
    out = {}
    for i, k in enumerate(keys):
        f0, span = BANDS[k]["f0"], BANDS[k]["span"]
        f = np.unique(np.append(np.arange(f0 - span, f0 + span + 1, span / 25), f0))
        port.CalcPort(sim, f)
        Z = port.uf_tot / port.if_tot
        i0 = int(np.argmin(abs(f - f0)))
        eta = float(nf.Prad[i] / port.P_acc[i0])
        out[k] = dict(f=list(f), R=list(Z.real), X=list(Z.imag), f0=f0, Z0=[float(Z[i0].real), float(Z[i0].imag)],
                      eta=eta, Dmax_dBi=float(10 * np.log10(nf.Dmax[i])))
        print(f"{name}: Z({f0 / 1e6:.2f} MHz) = {Z[i0]:.2f} ohm, radiation efficiency {eta * 100:.1f}%, "
              f"Dmax {out[k]['Dmax_dBi']:.1f} dBi, {run_s / 60:.1f} min", flush=True)
    res = dict(antenna=a.antenna, band=a.band, case=a.case, res_mm=a.res, end=a.end, cells=ncells, run_s=run_s)
    if "fs" in b:
        res["bands"] = out
    else:
        res.update(out[a.band])
    # impedance over the excitation band
    fe, fc = b["exc"]
    fb = np.arange(max(100e6, fe - fc), fe + fc + 1, 5e6)
    port.CalcPort(sim, fb)
    Zb = port.uf_tot / port.if_tot
    res["broad"] = dict(f=list(fb), R=list(Zb.real), X=list(Zb.imag))
    json.dump(res, open(os.path.join(here, f"fdtd_{name}.json"), "w"), indent=1)


if __name__ == "__main__":
    main()
