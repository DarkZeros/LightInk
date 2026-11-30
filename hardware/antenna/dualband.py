"""One set of parts for both bands: matching networks that serve 433.92 and 868 MHz at once.

    python3 dualband.py [antenna ...]           search, adds them to dualband.json (default: ours lcsc)
    python3 dualband.py table                   markdown tables from dualband.json
    python3 dualband.py tune wrist.s1p [free.s1p]   the same search on NanoVNA sweeps

Ladder networks from the module to the antenna, each branch (shunt or series) an
L, a C, or an L and a C in series or in parallel, up to MAX_PARTS parts.
1. Every topology with continuous values: the catalogue's measured impedance
   interpolated between its values (log scale), differential evolution.
2. The best topologies again at several 433 / 868 trade-offs.
3. Each result snapped to real LCSC parts (the nearest values around it) and
   scored at the worst corner of their tolerances.
Target: the wrist. Penalty = total against the best single-band set (compare.py's
choice) in that band; the networks maximise the smaller of the two penalties.

tune: sweep 400-900 MHz at the antenna-side pad of the last series part, the
network not placed (as in tune.py). The radiation efficiency is unknown there but
the same for every network, so the penalties still hold.
"""
import itertools
import json
import os
import sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from scipy.optimize import differential_evolution
import compare
import match
import parts

HERE = os.path.dirname(os.path.abspath(__file__))
F0 = {"433": 433.92e6, "868": 868.0e6}
EDGES = {"433": (433.05e6, 434.79e6), "868": (863.0e6, 870.0e6)}
MAX_PARTS = int(os.environ.get("MAX_PARTS", "6"))
LVIA = parts.SHUNT_VIA_L
BRANCH = {"L": "L", "C": "C", "LsC": "LC", "LpC": "LC"}
TRADE = (-6, -3, 0, 3, 6)        # dB of extra 433 penalty accepted for 868 (0 = equal penalties)
DETUNE = (0.98, 1.02)            # the antenna's impedance curve moved in frequency
CAT = parts.load()


def family(kind):
    seen, out = set(), []
    for p in sorted((p for p in CAT if p.kind == kind and p.size != "0805"), key=lambda p: p.value):
        if p.value not in seen:
            seen.add(p.value)
            out.append(p)
    return out


FAM = {k: family(k) for k in "LC"}
LOG = {k: np.log([p.value for p in v]) for k, v in FAM.items()}


class Cont:
    """A catalogue L or C at any value in its range: each part's measured impedance,
    normalised by its value, interpolated on a log scale."""
    cache = {}

    def __init__(self, kind, v):
        self.kind, self.v = kind, np.asarray(v)

    def z(self, f):
        key = (self.kind, f)
        if key not in Cont.cache:
            Cont.cache[key] = np.array([p.z(f) / p.value if self.kind == "L" else p.z(f) * p.value
                                        for p in FAM[self.kind]])
        zn, lv = Cont.cache[key], np.log(self.v)
        z = np.interp(lv, LOG[self.kind], zn.real) + 1j * np.interp(lv, LOG[self.kind], zn.imag)
        return z * self.v if self.kind == "L" else z / self.v


def topologies():
    """Ladders from the module to the antenna: (position, branch), position p (shunt) or s (series)."""
    out = set()

    def add(t):
        t = tuple(e for e in t if e[1] is not None)
        if sum(len(BRANCH[b]) for _, b in t) <= MAX_PARTS:
            out.add(t)

    P, S = [None, "L", "C", "LsC", "LpC"], ["L", "C", "LsC", "LpC"]
    for p1, s1, p2 in itertools.product(P, S, P):
        add((("p", p1), ("s", s1), ("p", p2)))
    for p1, s1, p2, s2, p3 in itertools.product(P, S, P[1:], S, P):
        add((("p", p1), ("s", s1), ("p", p2), ("s", s2), ("p", p3)))
    P, S = [None, "L", "C"], ["L", "C"]
    for p1, s1, p2, s2, p3, s3, p4 in itertools.product(P, S, P[1:], S, P[1:], S, P):
        add((("p", p1), ("s", s1), ("p", p2), ("s", s2), ("p", p3), ("s", s3), ("p", p4)))
    return sorted(out, key=lambda t: (sum(len(BRANCH[b]) for _, b in t), str(t)))


def kinds(top):
    return [k for _, b in top for k in BRANCH[b]]


def branch_z(b, zs):
    if b in ("L", "C"):
        return zs[0]
    zl, zc = zs
    return zl + zc if b == "LsC" else zl * zc / (zl + zc)


def deliver(top, prts, f, zant):
    """Fraction of the module's available power that reaches the antenna, and S11.
    prts: one object with z(f) per part, in the order of kinds(top)."""
    zs, i = [], 0
    for _, b in top:
        n = len(BRANCH[b])
        zs.append(branch_z(b, [p.z(f) for p in prts[i:i + n]]))
        i += n
    v = np.ones(np.shape(zs[0]), complex)
    cur = v / zant
    for (pos, _), z in zip(reversed(top), reversed(zs)):
        if pos == "s":
            v = v + cur * z
        else:
            cur = cur + v / (z + 2j * np.pi * f * LVIA)
    g = (v / cur - 50) / (v / cur + 50)
    pl = 0.5 * zant.real / abs(zant) ** 2
    return pl / (0.5 * np.real(v * np.conj(cur))) * (1 - abs(g) ** 2), g


def db(x):
    return 10 * np.log10(np.maximum(x, 1e-12))


# ---- antennas: openEMS runs, or NanoVNA sweeps ("s1p:wrist.s1p,free.s1p")

_RUNS = {}


def antenna(src):
    if src not in _RUNS:
        if src.startswith("s1p:"):
            import tune
            run = {}
            for c, path in zip(compare.CASES[::-1], src[4:].split(",")):     # wrist first
                f, s, z0 = tune.read_s1p(path)
                for b in F0:
                    run[(b, c)] = dict(f=f, Z=z0 * (1 + s) / (1 - s), eta=1.0)
            for b in F0:
                run.setdefault((b, "free"), run[(b, "wrist")])
        else:
            run = {(b, c): compare.load(src, b, c) for b in F0 for c in compare.CASES if compare.exists(src, b, c)}
            for b in F0:
                run.setdefault((b, "free"), run[(b, "wrist")])
        _RUNS[src] = run
    return _RUNS[src]


def refs(src):
    """The best single-band set's wrist total per band (compare.py's choice); ours for the
    antennas compare.py has not studied, so that they share a scale."""
    if not src.startswith("s1p:"):
        r = json.load(open(os.path.join(HERE, "options.json")))["results"]
        o = r[src if src in r else "ours"]["options"]
        return {b: o[f"{b}_wrist"]["wrist"]["total_dB"] for b in F0}
    run, out = antenna(src), {}
    for b, f in F0.items():
        d = run[(b, "wrist")]
        z = compare.zat(d, f)
        net = match.best_real(f, z, CAT, LVIA, compare.SIZES, corners=parts.corners)[0]
        out[b] = float(db(match.evaluate(net, f, z, lvia=LVIA)[1] * d["eta"]))
    return out


def totals(top, prts, run, case="wrist"):
    """dB total per band, and the 2nd harmonic of 433.92 against its carrier."""
    out = {}
    for b, f in F0.items():
        d = run[(b, case)]
        out[b] = deliver(top, prts, f, compare.zat(d, f))[0] * d["eta"]
    h = run[("868", case)]
    h2 = deliver(top, prts, 2 * F0["433"], compare.zat(h, 2 * F0["433"]))[0] * h["eta"]
    return {b: db(v) for b, v in out.items()}, db(h2) - db(out["433"])


def score(t, ref, trade):
    return np.minimum(t["433"] - ref["433"] + trade, t["868"] - ref["868"])


def optimise(job):
    src, ref, top, trade, seed = job
    run = antenna(src)
    ks = kinds(top)
    bounds = [(LOG[k][0], LOG[k][-1]) for k in ks]

    def cost(x):
        one = x.ndim == 1
        x = x[:, None] if one else x
        t, _ = totals(top, [Cont(k, np.exp(x[i])) for i, k in enumerate(ks)], run)
        c = -score(t, ref, trade)
        return c[0] if one else c

    r = differential_evolution(cost, bounds, vectorized=True, updating="deferred", popsize=20, maxiter=500,
                               tol=1e-9, seed=seed, polish=False)
    return dict(top=top, trade=trade, values=[float(v) for v in np.exp(r.x)], score=float(-r.fun))


def near(kind, v, n=2):
    """The catalogue parts closest to v on a log scale: n below and n above."""
    ps = [p for p in CAT if p.kind == kind]
    vals = sorted({p.value for p in ps})
    i = int(np.searchsorted(vals, v))
    keep = set(vals[max(0, i - n):i + n])
    return [p for p in ps if p.value in keep]


def snap(job):
    """Real parts around the continuous result, best worst-tolerance score."""
    src, ref, top, values, trade = job
    run = antenna(src)
    best = None
    for combo in itertools.product(*[near(k, v) for k, v in zip(kinds(top), values)]):
        s = score(totals(top, combo, run)[0], ref, trade)
        if best is not None and s <= best[0]:
            continue
        worst = min(float(score(totals(top, c, run)[0], ref, trade)) for c in parts.corners(combo))
        if best is None or worst > best[0]:
            best = (worst, combo)
    return [(p.lcsc, p.mpn) for p in best[1]]


def worst(top, prts, run, case="wrist"):
    """Per band, the worst total over the parts' tolerance corners."""
    return {b: min(float(totals(top, n, run, case)[0][b]) for n in parts.corners(prts)) for b in F0}


def shifted(run, k):
    return {key: dict(r, f=np.asarray(r["f"]) * k) for key, r in run.items()}


def report(src, ref, top, prts):
    run = antenna(src)
    out = dict(top=[list(e) for e in top], n=len(prts), text=describe(top, prts),
               parts=[dict(mpn=p.mpn, lcsc=p.lcsc, value=p.value, size=p.size, stock=p.stock) for p in prts])
    for c in compare.CASES:
        t, h2 = totals(top, prts, run, c)
        edge = {b: min(float(db(deliver(top, prts, f, compare.zat(run[(b, c)], f))[0] * run[(b, c)]["eta"]))
                       for f in EDGES[b]) for b in F0}
        s11 = {b: float(20 * np.log10(abs(deliver(top, prts, f, compare.zat(run[(b, c)], f))[1])))
               for b, f in F0.items()}
        out[c] = dict(total_dB={b: float(v) for b, v in t.items()}, tol_dB=worst(top, prts, run, c),
                      edge_dB=edge, s11_dB=s11, harmonic_dB=float(h2))
    w = out["wrist"]
    w["penalty_tol_dB"] = {b: w["tol_dB"][b] - ref[b] for b in F0}
    det = [worst(top, prts, shifted(run, k)) for k in DETUNE]
    w["detuned_tol_dB"] = {b: min(v[b] for v in det) for b in F0}
    if not src.startswith("s1p:") and all(os.path.exists(compare.path(src, b, "layered")) for b in F0):
        lay = {(b, "wrist"): compare.load(src, b, "layered") for b in F0}
        w["layered_tol_dB"] = worst(top, prts, lay)
    return out


def describe(top, prts):
    s, i = [], 0
    for pos, b in top:
        n = len(BRANCH[b])
        ps = prts[i:i + n]
        i += n
        s.append(("shunt " if pos == "p" else "series ") + (" ∥ " if b == "LpC" else " + ").join(
            compare.short(p) for p in ps))
    return "; ".join(s)


def search(src, ex):
    ref = refs(src)
    tops = topologies()
    first = list(ex.map(optimise, [(src, ref, t, 0, 1) for t in tops], chunksize=4))
    pick = []
    for n in range(1, MAX_PARTS + 1):
        rs = sorted((r for r in first if len(kinds(r["top"])) == n), key=lambda r: -r["score"])
        pick += rs[:6]
    second = list(ex.map(optimise, [(src, ref, r["top"], tr, s) for r in pick for tr in TRADE for s in (2, 3)],
                         chunksize=2))
    cands = pick + second
    lookup = {(p.lcsc, p.mpn): p for p in CAT}
    snapped = ex.map(snap, [(src, ref, r["top"], r["values"], r["trade"]) for r in cands])
    nets, seen = [], set()
    for r, ids in zip(cands, snapped):
        prts = [lookup[i] for i in ids]
        key = describe(r["top"], prts)
        if key in seen:
            continue
        seen.add(key)
        nets.append(dict(report(src, ref, r["top"], prts), trade=r["trade"], continuous_score=r["score"]))
    nets.sort(key=lambda x: -min(x["wrist"]["penalty_tol_dB"].values()))
    return dict(ref=ref, networks=nets,
                search=[dict(top=[list(e) for e in r["top"]], score=r["score"]) for r in first])


def best_per_count(res, k=1):
    out = []
    for n in range(1, MAX_PARTS + 1):
        out += [x for x in res["networks"] if x["n"] == n][:k]
    return out


def table(name, res, k=1):
    print(f"\n{name}: best single-band sets {res['ref']['433']:.1f} dB (433) / {res['ref']['868']:.1f} dB (868) "
          "on the wrist.\n")
    print("| Parts | Network, module → antenna | Wrist 433 / 868 | Detuned ±2 % | Skin + fat | Off the wrist "
          "| S11 wrist 433 / 868 | 2nd harm. |")
    print("|---|---|---|---|---|---|---|---|")
    for x in best_per_count(res, k):
        w, f = x["wrist"], x["free"]
        lay = w.get("layered_tol_dB")
        pair = lambda d: f"{d['433']:.1f} / {d['868']:.1f}"
        print(f"| {x['n']} | {x['text']} | **{pair(w['tol_dB'])}** | {pair(w['detuned_tol_dB'])} "
              f"| {pair(lay) if lay else '–'} | {pair(f['tol_dB'])} | {pair(w['s11_dB'])} "
              f"| {w['harmonic_dB']:+.0f} dB |")


def main(argv):
    jobs = int(os.environ.get("JOBS", "7"))
    if argv[:1] == ["table"]:
        res = json.load(open(os.path.join(HERE, "dualband.json")))
        for ant, r in res.items():
            table(compare.ANTENNAS.get(ant, ant), r)
        return
    if argv[:1] == ["tune"]:
        src = "s1p:" + ",".join(os.path.abspath(p) for p in argv[1:])
        with ProcessPoolExecutor(jobs) as ex:
            res = search(src, ex)
        table("Measured antenna", res, k=2)
        return
    path = os.path.join(HERE, "dualband.json")
    out = json.load(open(path)) if os.path.exists(path) else {}
    ants = argv or ["ours", "lcsc"]
    with ProcessPoolExecutor(jobs) as ex:
        for ant in ants:
            out[ant] = search(ant, ex)
            print(f"{ant}: done", flush=True)
            json.dump(out, open(path, "w"), indent=1)
    for ant in ants:
        table(compare.ANTENNAS.get(ant, ant), out[ant])


if __name__ == "__main__":
    main(sys.argv[1:])
