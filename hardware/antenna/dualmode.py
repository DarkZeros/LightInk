"""Antennas that resonate at both 433 and 868 MHz by themselves, screened with the MoM.

    python3 dualmode.py <name> [<name> ...]     sweep the named geometries, add them to dualmode.json
    python3 dualmode.py list                    what dualmode.json holds
    python3 dualmode.py stub <name> ...         the best copper loop on an openEMS run (both bands)
    python3 dualmode.py copper <name> ...       copper ladders (loops, meanders, pads to the ground) on an openEMS run
    python3 dualmode.py loop <name> <dx>x<dy> <MHz>,...   the loop as wires with the helix against beside it

Free space with the FR4 slab (helix.py). MoM puts our helix's resonance at 936 MHz,
openEMS at 869 free and 813 on the wrist: the targets here are about 500 and 1000 MHz.
stub and copper treat the loop as an ideal inductor at the feed (Q_LOOP), which is what a
part at pad 1 would do. A real copper loop also taps the feed (n2 about 0.6 for a loop
1 mm above the ground edge) and its inductance is lower than MoM gives (its ground is a
wire grid): openEMS and loopfit.py for the loop itself.
"""
import json
import os
import sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np
import helix

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "dualmode.json")
FREQS = np.concatenate([np.arange(350e6, 700e6 + 1, 25e6), np.arange(750e6, 1400e6 + 1, 50e6)])
L0, X0 = 31.4, 1.0      # the strip of our helix: x from X0 to X0 + L0 (feed end)


def uniform(n, length=L0, trace=None):
    p = length / n
    return dict(length=length, branches=[(-1, [p] * n)], trace=trace or min(1.0, p / 2))


GEOMETRIES = {
    "u16": uniform(16),
    "u28": uniform(28),
    "u36": uniform(36),
    "u44": uniform(44),
}


def parse(name):
    """z<W>[g<gap>][t]_<n>x<pitch>[w<width>]_...: one helix to the left, zones of n turns at a
    pitch (mm) from the feed, helix width W (via rows; a zone's own width moves its inner
    row), the ground at W + gap (default 8); t: traces half the pitch, at most
    1 mm (helix.py: taper); _f<turn>b<bar>g<gap>: a fin (helix.py); _s<dx>x<dy>: a 0.3 mm
    copper loop from the feed, dy above the ground edge, dx along it, into the ground (p: a
    port at its ground end, fdtd.py);
    _x<mm>: the feed at this x on the 34 mm ground (default where ours has it); _L<turn>: a
    part in the middle of that turn's top trace (fdtd.py: a second port, multiport.py)."""
    if name in GEOMETRIES:
        return dict(GEOMETRIES[name])
    head, *zones = name.split("_")
    w, _, gap = head[1:].rstrip("t").partition("g")
    t, fins, shunt, feed_x, part, loop_port = [], [], None, None, None, False
    for z in zones:
        if z[0] == "s":
            loop_port = z.endswith("p")
            shunt = tuple(float(v) for v in z[1:].rstrip("p").split("x"))
            continue
        if z[0] == "x":
            feed_x = float(z[1:])
            continue
        if z[0] == "L":
            part = int(z[1:])
            continue
        if z[0] == "f":
            k, b, g = z[1:].replace("b", " ").replace("g", " ").split()
            fins.append((int(k), float(b), float(g)))
            continue
        n, rest = z.split("x")
        q, _, wz = rest.partition("w")
        t += [(float(q), float(wz or w))] * int(n)
    p = [q for q, _ in t]
    return dict(length=sum(p), branches=[(-1, t)], trace=min(1.0, min(p) / 2), width=float(w),
                gap=float(gap or 8.0), fins=fins, taper=head.endswith("t"), shunt=shunt, feed_x=feed_x,
                part=part, loop_port=loop_port)


def solve(job):
    name, kw, f = job
    kw = dict(kw)
    kw.setdefault("width", 5.4)
    # feed end fixed at X0 + L0
    kw["x0"] = (kw.get("feed_x") or X0 + L0) - kw["length"]
    r = helix.sweep([f], **kw)[0]
    return complex(r[1]), float(r[2])


def resonances(f, Z):
    x = np.imag(Z)
    up = [float(f[i] - x[i] * (f[i + 1] - f[i]) / (x[i + 1] - x[i])) for i in range(len(f) - 1) if x[i] < 0 <= x[i + 1]]
    down = [float(f[i]) for i in range(len(f) - 1) if x[i] > 0 and x[i + 1] < 0]
    return up, down


F0 = {"433": 433.92e6, "868": 868.0e6}
EDGES = {"433": (433.05e6, 434.79e6), "868": (863.0e6, 870.0e6)}
Q_LOOP = 100        # copper loop at 433.92 MHz, rising with sqrt(f)


def loop_total(z, f, L, eta):
    ya = 1 / z
    yl = 0 if L is None else 1 / (2 * np.pi * f * L * (1j + 1 / (Q_LOOP * np.sqrt(f / F0["433"]))))
    zin = 1 / (ya + yl)
    g = (zin - 50) / (zin + 50)
    return 10 * np.log10((1 - abs(g) ** 2) * ya.real / (ya + yl).real * eta)


def loop_db(src, L, case="wrist", k=1.0):
    """dB delivered x radiation efficiency per band, at the band centre and the worse edge,
    with a shunt loop L (None: no match) at the port; k moves the antenna's curve in frequency.
    "H2": the 2nd harmonic of 433.92 against its carrier (dB, the 868 run's efficiency)."""
    import compare
    out = {}
    for b, f0 in F0.items():
        d = compare.load(src, b, case)
        vals = [loop_total(compare.zat(d, f / k), f, L, d["eta"]) for f in (f0, *EDGES[b])]
        out[b] = (vals[0], min(vals))
    d = compare.load(src, "868", case)
    f2 = 2 * F0["433"]
    out["H2"] = loop_total(compare.zat(d, f2 / k), f2, L, d["eta"]) - out["433"][0]
    return out


def stub(src, case="wrist"):
    """The shunt loop that serves both bands best (the smaller margin to ours' best
    single-band totals), and how it holds up with the antenna 2% off."""
    import dualband
    ref = dualband.refs(src)
    Ls = np.geomspace(0.5e-9, 80e-9, 600)
    sc = [min(loop_db(src, L, case)[b][1] - ref[b] for b in F0) for L in Ls]
    L = float(Ls[int(np.argmax(sc))])
    nom, none = loop_db(src, L, case), loop_db(src, None, case)
    det = [loop_db(src, L, case, k) for k in (0.98, 1.02)]
    print(f"{src} {case}: loop {L * 1e9:.1f} nH  433 {nom['433'][0]:.1f} (edge {nom['433'][1]:.1f}, ±2% "
          f"{min(x['433'][1] for x in det):.1f})  868 {nom['868'][0]:.1f} (edge {nom['868'][1]:.1f}, ±2% "
          f"{min(x['868'][1] for x in det):.1f})  H2 {nom['H2']:+.0f}  no loop {none['433'][0]:.1f} / "
          f"{none['868'][0]:.1f}  ref {ref['433']:.1f} / {ref['868']:.1f}")
    return L, nom


def copper_z(kind, v, f):
    """A copper element: loop or meander L (Q_LOOP, rising with sqrt(f)), or a pad to the
    ground C (FR4 Q 50)."""
    w = 2 * np.pi * f
    if kind == "L":
        return w * v * (1j + 1 / (Q_LOOP * np.sqrt(f / F0["433"])))
    return 1 / (1j * w * v * (1 - 0.02j))


def ladder_db(top, vals, z, f, eta):
    """top: [(shunt|series, L|C)] from the module to the antenna; dB delivered x eta."""
    v, cur = 1.0 + 0j, 1 / z
    for (pos, kind), x in reversed(list(zip(top, vals))):
        ze = copper_z(kind, x, f)
        if pos == "series":
            v = v + cur * ze
        else:
            cur = cur + v / ze
    zin = v / cur
    g = (zin - 50) / (zin + 50)
    pl = 0.5 * np.real(1 / z)           # power into the antenna for v = 1 at it
    return 10 * np.log10(pl / (0.5 * np.real(v * np.conj(cur))) * (1 - abs(g) ** 2) * eta)


COPPER_TOPS = [[("shunt", "L")], [("shunt", "L"), ("series", "L")], [("series", "L"), ("shunt", "L")],
               [("shunt", "L"), ("series", "L"), ("shunt", "L")], [("shunt", "L"), ("series", "L"), ("shunt", "C")],
               [("shunt", "C"), ("series", "L"), ("shunt", "L")], [("shunt", "L"), ("shunt", "C")],
               [("shunt", "L"), ("series", "L"), ("shunt", "L"), ("series", "L")]]
BOUNDS = {"L": (0.5e-9, 60e-9), "C": (0.02e-12, 0.6e-12)}


def copper(src, case="wrist"):
    """The best copper-only ladder per topology, scored like stub()."""
    import compare
    import dualband
    from scipy.optimize import differential_evolution
    ref = dualband.refs(src)
    runs = {b: compare.load(src, b, case) for b in F0}

    def tot(top, vals, k=1.0):
        out = {}
        for b, f0 in F0.items():
            d = runs[b]
            out[b] = min(ladder_db(top, vals, compare.zat(d, f / k), f, d["eta"]) for f in (f0, *EDGES[b]))
        return out

    for top in COPPER_TOPS:
        lo = [np.log(BOUNDS[k][0]) for _, k in top]
        hi = [np.log(BOUNDS[k][1]) for _, k in top]
        r = differential_evolution(lambda x: -min(tot(top, np.exp(x))[b] - ref[b] for b in F0),
                                   list(zip(lo, hi)), seed=1, tol=1e-8, maxiter=300, polish=True)
        vals = np.exp(r.x)
        t = tot(top, vals)
        det = [tot(top, vals, k) for k in (0.98, 1.02)]
        desc = "; ".join(f"{p} {k} {x * (1e9 if k == 'L' else 1e12):.2f} {'nH' if k == 'L' else 'pF'}"
                         for (p, k), x in zip(top, vals))
        print(f"{t['433']:6.1f} / {t['868']:6.1f}  (±2% {min(x['433'] for x in det):6.1f} / "
              f"{min(x['868'] for x in det):6.1f})  {desc}")


def loop_job(job):
    name, shunt, kind, f = job
    g = parse(name)
    g["x0"] = (g.get("feed_x") or X0 + L0) - g["length"]
    g["shunt"] = shunt if kind != "helix" else None
    if kind == "loop":
        g["branches"] = [(-1, [])]
    r = helix.sweep([f], **g)[0]
    return complex(r[1]), float(r[2])


def loop(name, shunt, freqs):
    """MoM, free: the helix with the loop as wires, against the helix and the loop solved
    apart and put in parallel (what stub() and copper() assume)."""
    shunt = tuple(float(v) for v in shunt.split("x"))
    freqs = [float(x) * 1e6 for x in freqs.split(",")]
    jobs = [(name, shunt, k, f) for f in freqs for k in ("helix", "loop", "both")]
    with ProcessPoolExecutor(int(os.environ.get("JOBS", "7"))) as ex:
        r = dict(zip([(k, f) for _, _, k, f in jobs], ex.map(loop_job, jobs)))

    def tot(z, e):
        g = (z - 50) / (z + 50)
        return 10 * np.log10((1 - abs(g) ** 2) * e)
    for f in freqs:
        (za, ea), (zl, _), (zb, eb) = r["helix", f], r["loop", f], r["both", f]
        zp = 1 / (1 / za + 1 / zl)
        ep = (1 / za).real / (1 / zp).real * ea
        print(f"{f / 1e6:6.0f} MHz: loop {zl.imag / (2 * np.pi * f) * 1e9:5.2f} nH Q {zl.imag / zl.real:4.0f} | "
              f"together {zb:7.1f} eta {eb * 100:4.1f}% total {tot(zb, eb):6.1f} dB | apart {zp:7.1f} "
              f"eta {ep * 100:4.1f}% total {tot(zp, ep):6.1f} dB", flush=True)


def main(names):
    if names[:1] == ["copper"]:
        for src in names[1:]:
            print(src)
            copper(src)
        return
    if names[:1] == ["loop"]:
        loop(*names[1:4])
        return
    if names[:1] == ["stub"]:
        for src in names[1:]:
            stub(src)
        return
    out = json.load(open(OUT)) if os.path.exists(OUT) else {}
    if names == ["list"]:
        for k, v in out.items():
            s = v["series"]
            eta = [100 * np.interp(x, v["f"], v["eta"]) for x in s]
            print(f"{k}: series {[round(x / 1e6) for x in s]} MHz (eta {[round(e) for e in eta]} %), parallel "
                  f"{[round(x / 1e6) for x in v['parallel']]}" + (f", ratio {s[1] / s[0]:.2f}" if len(s) > 1 else ""))
        return
    with ProcessPoolExecutor(int(os.environ.get("JOBS", "7"))) as ex:
        for name in names:
            kw = parse(name)
            r = list(ex.map(solve, [(name, kw, f) for f in FREQS]))
            Z = np.array([x[0] for x in r])
            up, down = resonances(FREQS, Z)
            out[name] = dict(geo=kw, f=FREQS.tolist(), R=Z.real.tolist(), X=Z.imag.tolist(),
                             eta=[x[1] for x in r], series=up, parallel=down)
            json.dump(out, open(OUT, "w"), indent=1)
            print(f"{name}: series {[round(x / 1e6) for x in up]} MHz, parallel {[round(x / 1e6) for x in down]} MHz",
                  flush=True)


if __name__ == "__main__":
    main(sys.argv[1:])
