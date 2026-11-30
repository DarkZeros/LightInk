"""The EasyEDA library footprint "ANTENNA 433MHZ HELICAL PCB 0.8MM" (contributor
holotech) against our helix, on the same board, ground and wrist (MoM).

    python3 lcsc_helix.py

Footprint, read from its EasyEDA export (10 mil units): 12 turns at 2.0 mm pitch
(24 mm), via rows 5.0 mm apart, 1.0 mm traces, 0.38 mm drill; the top layer is
straight across, the bottom slanted; the feed leaves the outer via row on the top
layer to a pad 6 mm inside the inner row. Its feed end sits where ours does
(same matching network and ground). Writes lcsc_helix.json.
"""
import json
import os
import numpy as np
import helix
import match
import parts
import study

HERE = os.path.dirname(os.path.abspath(__file__))
F433, F868 = study.F433, study.F868
WRIST_MM = 8.0
OURS = study.geometry(16)
XE = OURS["x0"] + OURS["length"]          # feed end, kept for every variant
LCSC = dict(turns=12, length=24.0, width=5.0, trace=1.0, via_drill=0.38, h=0.6, gap=8.0,
            x0=XE - 24.0, style="straight")
VARIANTS = {
    "ours 16t angled": OURS,
    "ours 16t straight": dict(OURS, style="straight"),
    "LCSC 12t on 0.6 mm": LCSC,
    "LCSC 12t on 0.8 mm": dict(LCSC, h=0.8),
}


def sweep(geo, freqs, tissue):
    r = helix.sweep(freqs, tissue_mm=tissue, **geo)
    return np.array([x[1] for x in r]), np.array([x[2] for x in r])


def main():
    cat = parts.load()
    freqs = np.unique(np.concatenate([np.arange(300e6, 1450e6, 50e6), [F433, F868]]))
    out = {}
    for name, geo in VARIANTS.items():
        row = dict(geo=geo)
        print(f"{name}: {geo['turns']} turns, {geo['length']} x {geo['width']} mm, h {geo['h']} mm", flush=True)
        for case, tis in (("free", None), ("wrist", WRIST_MM)):
            Z, eta = sweep(geo, freqs, tis)
            res = helix.resonance(freqs, Z)
            row[case] = dict(res_MHz=[round(float(x) / 1e6) for x in res])
            for f0 in (F433, F868):
                i = int(np.argmin(abs(freqs - f0)))
                row[case][f"{f0 / 1e6:.0f}"] = dict(Z=[float(Z[i].real), float(Z[i].imag)], eta=float(eta[i]))
            print(f"  {case:5s} resonance {row[case]['res_MHz']} MHz | "
                  + " | ".join(f"{k}: {Z[int(np.argmin(abs(freqs - f)))]:.1f} eta "
                               f"{eta[int(np.argmin(abs(freqs - f)))] * 100:.1f}%" for k, f in (("433", F433), ("868", F868))),
                  flush=True)
        # real LCSC parts, tuned on the wrist; total = delivered x radiation efficiency
        for band, f0 in (("434", F433), ("868", F868)):
            zw = complex(*row["wrist"][band]["Z"])
            zf = complex(*row["free"][band]["Z"])
            net, frac, s11 = match.best_real(f0, zw, cat, parts.SHUNT_VIA_L, ("0603", "0402"))
            tot_w = frac * row["wrist"][band]["eta"]
            frac_f = match.evaluate(net, f0, zf, lvia=parts.SHUNT_VIA_L)[1]
            tot_f = frac_f * row["free"][band]["eta"]
            row[f"match_{band}"] = dict(parts=match.describe(net), wrist_dB=float(10 * np.log10(tot_w)),
                                        free_dB=float(10 * np.log10(tot_f)), s11_wrist=float(s11))
            print(f"  {band} MHz match {match.describe(net)}: total wrist {10 * np.log10(tot_w):.1f} dB, "
                  f"off wrist {10 * np.log10(tot_f):.1f} dB", flush=True)
        out[name] = row
    json.dump(out, open(os.path.join(HERE, "lcsc_helix.json"), "w"), indent=1)


if __name__ == "__main__":
    main()
