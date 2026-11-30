"""A helix with extra ports (a part's gap in a trace, _L<turn>; a gap at the copper loop's
ground end, _s<dx>x<dy>p), from one openEMS run per port: fdtd.py --excite k drives port k,
the others are 50 ohm loads. FDTD is linear, so any loads on ports 2.. are a mix of the
runs: the feed impedance, the radiation efficiency (far fields added), then a shunt part
at the feed.

    python3 multiport.py <sim, port 1 driven> <sim, port 2 driven> [...] -- <load 2> [<load 3> ...]
                         [--shunt <part> ...]

A load is an LCSC code or MPN from parts.py (measured impedance), <nH>nH[q<Q>], <pF>pF,
"short" (the copper loop as drawn) or "open". On the loop's port a small series nH or pF
stands for a longer or shorter loop. Each line: as is, with the best ideal shunt inductor
at the feed, and with each --shunt part (plus its via to the ground pour).
"""
import json
import os
import sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
Z0 = 376.730313668
F0 = {"433": 433.92e6, "868": 868.0e6}
EDGES = {"433": (433.05e6, 434.79e6), "868": (863.0e6, 870.0e6)}
Q_FEED = 50.0       # an ideal inductor (an 0603 wire-wound part is ~50)
SHUNT_VIA_L = 0.3e-9    # a shunt part's via to the ground pour (parts.py)


def load(sim):
    d = np.load(os.path.join(sim, "ports.npz"))
    return {k: d[k] for k in d.files}


def prad(d, E_th, E_ph):
    """Radiated power of far fields on d's theta/phi grid (radius d["r"])."""
    th, ph = np.radians(d["theta"]), np.radians(d["phi"])
    w = np.sin(th)[:, None] * np.gradient(th)[:, None] * np.gradient(ph)[None, :]
    r = float(np.ravel(d["r"])[0])
    return float(np.sum((abs(E_th) ** 2 + abs(E_ph) ** 2) * w) * r ** 2 / (2 * Z0))


def part_z(spec):
    """f -> Z: an LCSC code / MPN (parts_z.json), '12nH', '12nHq40', '1.5pF', 'short';
    None for 'open'."""
    if spec == "open":
        return None
    if spec == "short":
        return lambda f: 0.0
    if spec.endswith("pF"):
        c = float(spec[:-2]) * 1e-12
        return lambda f: 1 / (1j * 2 * np.pi * f * c) + 1 / (2 * np.pi * f * c * 300)
    if "nH" in spec:
        v, _, q = spec.partition("nH")
        L, q = float(v) * 1e-9, float(q[1:]) if q else Q_FEED
        return lambda f: 2 * np.pi * f * L * (1j + 1 / q)
    pz = json.load(open(os.path.join(HERE, "parts_z.json")))
    p = next(p for p in pz["parts"] if spec in (p["lcsc"], p["mpn"]))
    fz = np.array(pz["f_MHz"]) * 1e6
    return lambda f: np.interp(f, fz, p["R"]) + 1j * np.interp(f, fz, p["X"])


def combine(runs, loads):
    """runs[k]: port k+1 driven; loads[k]: f -> Z (or None = open) on port k+2.
    Feed impedance over the grid and efficiency at the f0s."""
    f = runs[0]["f"]
    n = len(runs)
    V = np.array([r["V"] for r in runs])        # [run, port, f]
    I = np.array([r["I"] for r in runs])
    zl = [None if z is None else np.array([z(x) for x in f]) for z in loads]
    # c[0] = 1; for each loaded port k: sum_j c_j (V_kj + Z_k I_kj) = 0 (open: sum c_j I_kj = 0)
    c = np.ones((n, len(f)), complex)
    for i in range(len(f)):
        A = np.zeros((n - 1, n - 1), complex)
        b = np.zeros(n - 1, complex)
        for k in range(1, n):
            row = I[:, k, i] if zl[k - 1] is None else V[:, k, i] + zl[k - 1][i] * I[:, k, i]
            A[k - 1] = row[1:]
            b[k - 1] = -row[0]
        c[1:, i] = np.linalg.solve(A, b)
    V1, I1 = np.einsum("jf,jf->f", c, V[:, 0]), np.einsum("jf,jf->f", c, I[:, 0])
    eta = {}
    for m, f0 in enumerate(runs[0]["f0"]):
        j = int(np.argmin(abs(f - f0)))
        E_th = sum(c[q, j] * runs[q]["Eth"][m] for q in range(n))
        E_ph = sum(c[q, j] * runs[q]["Eph"][m] for q in range(n))
        # on openEMS's scale: its Prad over our sum for the feed-driven run (2-7 % apart)
        k = runs[0]["Prad"][m] / prad(runs[0], runs[0]["Eth"][m], runs[0]["Eph"][m])
        eta[float(f0)] = k * prad(runs[0], E_th, E_ph) / (0.5 * np.real(V1[j] * np.conj(I1[j])))
    return f, V1 / I1, eta


def check(runs):
    """Each passive port's V/I (-50), and our far-field power against openEMS's."""
    for q, d in enumerate(runs):
        j = int(np.argmin(abs(d["f"] - d["f0"][0])))
        vi = [f"{d['V'][p][j] / d['I'][p][j]:.1f}" for p in range(len(runs)) if p != q]
        print(f"port {q + 1} driven: passive V/I {', '.join(vi)}; Prad {prad(d, d['Eth'][0], d['Eph'][0]):.3e} "
              f"(openEMS {d['Prad'][0]:.3e})")


def total(z, f, eta, shunt=None):
    """dB: power accepted from a 50 ohm source times eta, with an optional shunt part at the feed."""
    zin = z if shunt is None else 1 / (1 / z + 1 / shunt(f))
    g = (zin - 50) / (zin + 50)
    keep = 1.0 if shunt is None else np.real(1 / z) / np.real(1 / zin)
    return 10 * np.log10((1 - abs(g) ** 2) * keep * eta)


def bands(f, Z, eta, shunt=None, k=1.0):
    """Per band: (centre, worse edge) dB; k moves the antenna's curve in frequency."""
    out = {}
    for bnd, f0 in F0.items():
        e = eta[min(eta, key=lambda x: abs(x - f0))]
        zs = [np.interp(x / k, f, Z.real) + 1j * np.interp(x / k, f, Z.imag) for x in (f0, *EDGES[bnd])]
        v = [total(z, x, e, shunt) for z, x in zip(zs, (f0, *EDGES[bnd]))]
        out[bnd] = (v[0], min(v))
    return out


def best_shunt(f, Z, eta, Ls=np.geomspace(1e-9, 120e-9, 400)):
    """The ideal shunt inductor at the feed that serves both bands best (the worse edge)."""
    sc = [min(bands(f, Z, eta, part_z(f"{L * 1e9}nH"))[b][1] for b in F0) for L in Ls]
    L = float(Ls[int(np.argmax(sc))])
    return L, bands(f, Z, eta, part_z(f"{L * 1e9}nH"))


def shunt_part(spec):
    """f -> Z of a shunt part and its via."""
    z = part_z(spec)
    return lambda f: z(f) + 2j * np.pi * f * SHUNT_VIA_L


def report(runs, specs, shunt=True):
    """shunt: False (as is), True (the best ideal inductor) or a part spec."""
    f, Z, eta = combine(runs, [part_z(s) for s in specs])
    up = [float(f[i]) for i in range(len(f) - 1) if Z.imag[i] < 0 <= Z.imag[i + 1]]
    es = " / ".join(f"{100 * e:.2f}%" for e in eta.values())
    zs = " / ".join(f"{np.interp(F0[b], f, Z.real):.1f}{np.interp(F0[b], f, Z.imag):+.1f}j" for b in F0)
    line = f"{' + '.join(specs):>18s}: series res {[round(x / 1e6) for x in up]} MHz, eta {es}, Z {zs}"
    det = lambda sh: [bands(f, Z, eta, sh, k) for k in (0.98, 1.02)]
    if isinstance(shunt, str):
        nom, dd = bands(f, Z, eta, shunt_part(shunt)), det(shunt_part(shunt))
        line += f" | shunt {shunt}"
    elif shunt:
        L, nom = best_shunt(f, Z, eta)
        dd = det(part_z(f"{L * 1e9}nH"))
        line += f" | shunt {L * 1e9:.1f} nH"
    else:
        nom, dd = bands(f, Z, eta), det(None)
        line += " | as is"
    print(line + f": {nom['433'][0]:.1f} / {nom['868'][0]:.1f} dB (edge {nom['433'][1]:.1f} / "
          f"{nom['868'][1]:.1f}, ±2% {min(x['433'][1] for x in dd):.1f} / {min(x['868'][1] for x in dd):.1f})")
    return f, Z, eta


if __name__ == "__main__":
    a = sys.argv[1:]
    shunts = []
    while "--shunt" in a:
        i = a.index("--shunt")
        shunts.append(a[i + 1])
        del a[i:i + 2]
    sims, specs = (a[:a.index("--")], a[a.index("--") + 1:]) if "--" in a else (a, [])
    runs = [load(s) for s in sims]
    check(runs)
    n = len(runs) - 1
    for i in range(0, len(specs) or n, n):
        for sh in [False, True] + shunts:
            report(runs, specs[i:i + n] or ["short"] * n, sh)
