"""External wire helix (a 433 MHz "spring" antenna) at the board edge, MoM.

    python3 spring.py            along the board edge, 4.0 / 4.25 / 4.5 mm diameter
    python3 spring.py out        sticking out of the board edge (as a monopole), 4.25 mm
    python3 spring.py copper     the wire's loss over frequency, for compare.py

The spring as measured: 20 turns of 0.6 mm wire, 18.5 mm long, 4-4.5 mm outside
diameter. Connected straight to the module's RF pin, no matching. "edge": along
the board's top edge, axis parallel to the edge in the board plane, its side 1 mm
beyond the board, which ends 2 mm past the ground; "out": axis in the board plane
pointing away from the ground, starting 1 mm past the board. A straight lead from
the RF pin at the ground edge (same corner as our helix's feed) to the first turn.
Same 34 x 36 mm ground and wrist as helix.py; no FR4 (the coil is in air, the
board only carries the ground). Wire loss: skin loss x2 for the proximity of the
close-wound turns; the copper loss of the wire alone (feed resistance with it
minus without it) corrects the PEC openEMS runs. Writes spring.json.
"""
import json
import os
import sys
import numpy as np
import helix
import mom

MM = 1e-3
HERE = os.path.dirname(os.path.abspath(__file__))
F433, F868 = 433.92e6, 868.0e6
SPRING = dict(turns=20, d_out=4.25, wire=0.6, length=18.5, board=2.0, clear=1.0, proximity=2.0,
              orient="edge", x_feed=32.7, gnd_w=34.0, gnd_h=36.0, grid=3.0, per_turn=10)
DIAMETERS = (4.0, 4.25, 4.5)


def build(**kw):
    p = dict(SPRING, **kw)
    m = mom.Model()
    rs = mom.skin_rs
    a = p["wire"] / 2 * MM
    w_loss = lambda f: p["proximity"] * rs(f) / (2 * np.pi * a)
    r = (p["d_out"] - p["wire"]) / 2 * MM
    y1 = -(p["board"] + p["clear"]) * MM                       # ground edge at y = 0
    xe = p["x_feed"] * MM
    n = p["turns"] * p["per_turn"]
    th = np.linspace(0, 2 * np.pi * p["turns"], n + 1)
    run = p["length"] * MM * th / th[-1]
    if p["orient"] == "edge":
        yc = y1 - p["d_out"] / 2 * MM
        pts = np.stack([xe - run, yc + r * np.cos(th), r * np.sin(th)], 1)
    else:
        pts = np.stack([xe + r * np.cos(th), y1 - run, r * np.sin(th)], 1)
    for i in range(n):
        m.wire(pts[i], pts[i + 1], a, nseg=1, rloss=w_loss, tag="coil")
    a_g = p["grid"] * MM / (2 * np.pi)
    g_loss = lambda f: 1.2 * rs(f) / (2 * np.pi * a_g)
    gw, gh = p["gnd_w"] * MM, p["gnd_h"] * MM
    xs = np.linspace(0, gw, max(1, int(round(p["gnd_w"] / p["grid"]))) + 1)
    ys = np.linspace(0, gh, max(1, int(round(p["gnd_h"] / p["grid"]))) + 1)
    xs[int(np.argmin(np.abs(xs - xe)))] = xe
    for yv in ys:
        for i in range(len(xs) - 1):
            m.wire([xs[i], yv, 0], [xs[i + 1], yv, 0], a_g, nseg=1, rloss=g_loss, tag="gnd")
    for xv in xs:
        for i in range(len(ys) - 1):
            m.wire([xv, ys[i], 0], [xv, ys[i + 1], 0], a_g, nseg=1, rloss=g_loss, tag="gnd")
    fe = m.wire(pts[0], [xe, 0, 0], a, maxlen=1.0 * MM, rloss=w_loss, tag="feed")
    m.build()
    feed = helix._feed_basis(m, [xe, 0, 0], fe[-2])
    return m, feed, p


def sweep(freqs, tissue_mm=None, h=0.6, **kw):
    m, feed, p = build(**kw)
    out = []
    for f in freqs:
        t = (helix.tissue_eps(f), -h / 2 * MM - tissue_mm * MM) if tissue_mm is not None else None
        r = mom.solve(m, f, slab=None, tissue=t, feed=feed)
        out.append((f, r["Zin"], r["eta"]))
    return np.array([x[0] for x in out]), np.array([x[1] for x in out]), np.array([x[2] for x in out])


def direct(Z, z0=50.0):
    """Fraction of the available power accepted with no matching."""
    g = (Z - z0) / (Z + z0)
    return 1 - abs(g) ** 2


def copper(f, **kw):
    """Series resistance the wire's copper adds at the feed."""
    _, Z, _ = sweep(f, **kw)
    _, Z0, _ = sweep(f, proximity=0.0, **kw)
    return Z.real - Z0.real


def run(f, out, key, **kw):
    row = out[key] = {}
    for case, tis in (("free", None), ("wrist", 8.0)):
        fq, Z, eta = sweep(f, tissue_mm=tis, **kw)
        c = row[case] = dict(f=list(fq), R=list(Z.real), X=list(Z.imag), eta_all=list(eta),
                             resonances_MHz=[round(float(x) / 1e6) for x in helix.resonance(fq, Z)])
        print(f"{key} {case}: series resonances {c['resonances_MHz']} MHz", flush=True)
        for k, f0 in (("433", F433), ("868", F868)):
            i = int(np.argmin(abs(fq - f0)))
            acc = direct(Z[i])
            c[k] = dict(Z=[float(Z[i].real), float(Z[i].imag)], eta=float(eta[i]), accepted=float(acc),
                        total_dB=float(10 * np.log10(acc * eta[i])))
            print(f"  {k}: Z {Z[i]:.1f}, radiation eff {eta[i] * 100:.1f}%, accepted (no match) "
                  f"{acc * 100:.1f}%, total {10 * np.log10(acc * eta[i]):.1f} dB", flush=True)


def main():
    path = os.path.join(HERE, "spring.json")
    f = np.unique(np.concatenate([np.arange(300e6, 1200e6 + 1, 10e6), [F433, F868]]))
    if sys.argv[1:] == ["out"]:
        out = json.load(open(path))
        run(f, out, "out_4.25", orient="out")
        json.dump(out, open(path, "w"), indent=1)
        return
    if sys.argv[1:] == ["copper"]:
        # the wire loss over frequency at 4.25 mm along the edge, with the first series
        # resonance, to move it onto another model's resonance (compare.py)
        out = json.load(open(path))
        fq, Z, _ = sweep(f)
        _, Z0, _ = sweep(f, proximity=0.0)
        out["copper"] = dict(f=list(fq), dR=list(Z.real - Z0.real), res=float(helix.resonance(fq, Z)[0]))
        json.dump(out, open(path, "w"), indent=1)
        return
    out = dict(geo=SPRING)
    out["copper_ohm"] = dict(zip(("433", "868"), map(float, copper([F433, F868]))))
    print("wire copper loss at the feed:", out["copper_ohm"], flush=True)
    for od in DIAMETERS:
        run(f, out, f"{od:g}", d_out=od)
    json.dump(out, open(path, "w"), indent=1)


if __name__ == "__main__":
    main()
