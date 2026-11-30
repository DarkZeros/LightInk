"""The copper loop on an openEMS run of a dual-band helix (fdtd.py both wrist --antenna z..._s...).

With its loop the helix rings for hours in openEMS (Q about 30 in both bands). After the
first 10 ns the port voltage and current are a sum of damped exponentials: fitted with
the matrix pencil and extended, 20 ns of simulated time (fdtd.py --ns 20) give the
impedance of the full run. Per band it is then fitted on the helix-alone run as

    Y_in = n2 * Y_helix(f / k) + 1 / (j w L)

the loop a shunt inductor L that also taps the feed (n2 under 1: the helix seen through
a transformer) and pulls the modes a little (k).

Totals as in compare.py, at the centre, the worse band edge and the worst of the curve
moved ±2 %. The radiation efficiency is the run's own when fdtd.py wrote its JSON (a full
run), otherwise the helix-alone run's times ETA_LOOP.

    python3 loopfit.py <sim dir> <helix>     # e.g. /tmp/lightink_fdtd/z..._s-24x1_both_wrist z8.4g5t_4x0.8_7x2.0_19x0.8
"""
import json
import os
import sys
import numpy as np
from scipy.optimize import least_squares

import compare
import dualmode as d

HERE = os.path.dirname(os.path.abspath(__file__))
# radiation efficiency with the loop / without, from the full _s-24x1 run (_s-16x1: 0.945 / 0.941)
ETA_LOOP = {"433": 0.912, "868": 0.908}


def series(sim):
    u = np.loadtxt(os.path.join(sim, "port_ut_1"), comments="%")
    i = np.loadtxt(os.path.join(sim, "port_it_1"), comments="%")
    n = min(len(u), len(i))
    return u[:n, 0], u[:n, 1], i[:n, 1]


def pencil(y, M):
    """Poles and amplitudes of y[n] = sum c z^n, decaying modes only."""
    N = len(y)
    L = N // 2
    Y = np.array([y[k:k + L + 1] for k in range(N - L)])
    V = np.linalg.svd(Y, full_matrices=False)[2][:M].conj().T
    z = np.linalg.eigvals(np.linalg.pinv(V[:-1]) @ V[1:])
    z = z[np.abs(z) < 1.0]
    c = np.linalg.lstsq(np.vander(z, N, increasing=True).T, y, rcond=None)[0]
    return z, c


def extend(t, y, t0, M=30, tmax=400e-9):
    dt = t[1] - t[0]
    n0 = int(np.argmax(t >= t0))
    z, c = pencil(y[n0:], M)
    k = np.arange(len(t) - n0, int(round((tmax - t[n0]) / dt)))
    tail = (np.vander(z, k[-1] + 1, increasing=True).T[k] @ c).real
    return np.concatenate([t, t[n0] + k * dt]), np.concatenate([y, tail])


def zcurve(sim, fs, t0=10e-9):
    t, u, i = series(sim)
    tu, ue = extend(t, u, t0)
    _, ie = extend(t, i, t0)
    e = np.exp(-2j * np.pi * np.outer(fs, tu))
    return (e @ ue) / (e @ ie)


def fit(sim, helix):
    out = {}
    for b, f0 in d.F0.items():
        h = compare.load(helix, b, "wrist")
        fs = np.linspace(f0 * 0.95, f0 * 1.05, 41)
        yw = 1 / zcurve(sim, fs)

        def model(p):
            n2, k, L = p
            return np.array([n2 / compare.zat(h, f / k) for f in fs]) + 1 / (2j * np.pi * fs * L * 1e-9)

        def res(p):
            r = (model(p) - yw) * 50
            return np.concatenate([r.real, r.imag])
        best = min((least_squares(res, [n2, k, L], bounds=([0.1, 0.95, 0.5], [3, 1.05, 80]))
                    for n2 in (0.5, 1.0) for k in (0.99, 1.01) for L in (3, 8, 20)), key=lambda r: r.cost)
        out[b] = dict(n2=best.x[0], k=best.x[1], L=best.x[2], rms=np.sqrt(2 * best.cost / len(fs)))
    return out


def totals(sim, helix):
    name = os.path.basename(os.path.normpath(sim)).removesuffix("_both_wrist")
    js = os.path.join(HERE, f"fdtd_{name}_both_wrist.json")
    full = json.load(open(js))["bands"] if os.path.exists(js) else None
    out = {}
    for b, f0 in d.F0.items():
        eta = full[b]["eta"] if full else compare.load(helix, b, "wrist")["eta"] * ETA_LOOP[b]
        fs = np.linspace(f0 * 0.96, f0 * 1.04, 161)
        z = zcurve(sim, fs)

        def tot(f):
            zz = np.interp(f, fs, z.real) + 1j * np.interp(f, fs, z.imag)
            return 10 * np.log10((1 - abs((zz - 50) / (zz + 50)) ** 2) * eta)
        v = {k: [tot(f / k) for f in (f0, *d.EDGES[b])] for k in (0.98, 1.0, 1.02)}
        out[b] = dict(z=z[80], nom=v[1.0][0], edge=min(v[1.0]), det=min(min(x) for x in v.values()),
                      eta=eta, eta_src="run" if full else "helix x ETA_LOOP")
    z2 = zcurve(sim, np.array([2 * d.F0["433"]]))[0]
    out["H2"] = 10 * np.log10((1 - abs((z2 - 50) / (z2 + 50)) ** 2) * out["868"]["eta"]) - out["433"]["nom"]
    return out


if __name__ == "__main__":
    sim, helix = sys.argv[1], sys.argv[2]
    t = series(sim)[0]
    print(f"{os.path.basename(os.path.normpath(sim))}: data to {t[-1] * 1e9:.0f} ns")
    f, o = fit(sim, helix), totals(sim, helix)
    for b in d.F0:
        p, x = f[b], o[b]
        print(f"{b}: n2 {p['n2']:.2f} k {p['k']:.3f} L {p['L']:.1f} nH (rms {p['rms']:.2f})  Z {x['z']:.1f}  "
              f"total {x['nom']:.1f} dB (edge {x['edge']:.1f}, ±2% {x['det']:.1f})  "
              f"rad. eff. {x['eta'] * 100:.2f} % ({x['eta_src']})")
    print(f"2nd harmonic of 433.92 MHz: {o['H2']:+.1f} dB against the carrier")
