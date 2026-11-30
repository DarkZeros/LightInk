"""End-to-end: antenna impedance (MoM) -> pi network on the wrist -> E24 parts ->
total efficiency, bandwidth, off-wrist detuning, 2nd-harmonic leakage.
Run: python3 design.py <turns> [gap_mm] [wrist_mm]"""
import sys
import json
import numpy as np
import helix
import match
from study import geometry

F433, F868 = 433.92e6, 868.0e6


def zsweep(geo, freqs, tissue):
    r = helix.sweep(freqs, tissue_mm=tissue, **geo)
    return np.array([x[1] for x in r]), np.array([x[2] for x in r])


def bandwidth(freqs, s11, level):
    ok = s11 <= level
    if not ok.any():
        return 0.0
    i = np.argmin(s11)
    lo = i
    while lo > 0 and ok[lo - 1]:
        lo -= 1
    hi = i
    while hi < len(ok) - 1 and ok[hi + 1]:
        hi += 1
    return freqs[hi] - freqs[lo]


def QL(f):           # 0402 wirewound (LQW15AN / 0402HP class), rough
    return 40.0 if f < 600e6 else 50.0


def analyse(geo, f0, span, wrist_mm, harmonic=None):
    fr = np.linspace(f0 - span, f0 + span, 41)
    if harmonic:
        fr = np.append(fr, 2 * f0)
    res = {}
    for tag, tis in (("wrist", wrist_mm), ("free", None)):
        Z, eta = zsweep(geo, fr, tis)
        res[tag] = (Z, eta)
    i0 = 20
    Zw, Zf = res["wrist"][0][i0], res["free"][0][i0]
    out = dict(f0=f0, Zant={t: f"{res[t][0][i0]:.1f}" for t in res},
               eta_rad={t: float(res[t][1][i0]) for t in res}, bom={})
    # tuned on the wrist, and one set for both on and off the wrist
    for name, target in (("wrist", Zw), ("both", [Zw, Zf])):
        sn = match.best_parts(f0, target, QL=QL, lowpass=True)[0]
        b = out["bom"][name] = dict(parts=match.describe(sn), cases={})
        for tag in ("wrist", "free"):
            Z, eta = res[tag]
            ev = [match.evaluate(sn, f, z, QL=QL) for f, z in zip(fr[:41], Z[:41])]
            s11 = np.array([x[0] for x in ev])
            frac = np.array([x[1] for x in ev])
            c = dict(s11_dB=float(s11[i0]), net_frac=float(frac[i0]),
                     total_dB=float(10 * np.log10(frac[i0] * eta[i0])),
                     bw_6dB_MHz=bandwidth(fr[:41], s11, -6) / 1e6,
                     best_f_MHz=float(fr[np.argmin(s11)] / 1e6))
            if harmonic:
                h2 = match.evaluate(sn, 2 * f0, Z[41], QL=QL)[1] * eta[41]
                c["harmonic_rel_dB"] = float(10 * np.log10(h2 / (frac[i0] * eta[i0])))
            b["cases"][tag] = c
    return out


if __name__ == "__main__":
    n = int(sys.argv[1])
    gap = float(sys.argv[2]) if len(sys.argv) > 2 else 8.0
    wrist = float(sys.argv[3]) if len(sys.argv) > 3 else 5.0
    geo = geometry(n, gap)
    r = dict(geo=geo, wrist_mm=wrist,
             f433=analyse(geo, F433, 20e6, wrist, harmonic=True),
             f868=analyse(geo, F868, 40e6, wrist))
    print(json.dumps(r, indent=1))
    json.dump(r, open(f"result_{n}t_gap{gap:g}.json", "w"), indent=1)
