"""openEMS results for every antenna, with matching networks of real LCSC parts.

    python3 compare.py

Antenna impedance and radiation efficiency come from the openEMS runs
(fdtd_[<antenna>_]<band>_<case>.json; antennas without all four runs are skipped;
the external spring is shown straight on the 50 ohm pin, see spring.py),
the parts from parts_z.json (measured impedance, plus a via to ground under each
shunt part). The parts maximise the worst case over the target impedances and the
parts' tolerance limits. Prints markdown tables, writes options.json.
"""
import json
import os
import numpy as np
import match
import parts

HERE = os.path.dirname(os.path.abspath(__file__))
SIZES = ("0603", "0402")
ANTENNAS = {"ours": "Ours: helix 16 turns, 32 x 6 mm", "lcsc": "LCSC library helix, 12 turns, 25 x 6 mm",
            "v4": "V4 meander, 10 x 3.2 mm", "spring": "External spring, 20 turns, 4.25 x 18.5 mm"}
SPRING = "External spring: 20 turns of 0.6 mm wire, 4.25 x 18.5 mm, straight on the module"
SPRING_OD = 4.25
BANDS = ("433", "868")
CASES = ("free", "wrist")


def path(ant, band, case):
    return os.path.join(HERE, f"fdtd_{'' if ant == 'ours' else ant + '_'}{band}_{case}.json")


def series_res(d):
    """First series resonance (X from - to +) in the broadband impedance, or None."""
    if "broad" not in d:
        return None
    f, x = np.array(d["broad"]["f"]), np.array(d["broad"]["X"])
    i = np.where((x[:-1] < 0) & (x[1:] >= 0))[0]
    if not len(i):
        return None
    i = i[0]
    return float(f[i] - x[i] * (f[i + 1] - f[i]) / (x[i + 1] - x[i]))


def spring_mom(band, case):
    """The spring from spring.py's MoM (copper loss included): its free-space case,
    where the PEC coil in openEMS rings too long to finish."""
    m = json.load(open(os.path.join(HERE, "spring.json")))[f"{SPRING_OD:g}"][case]
    f, Z = np.array(m["f"]), np.array(m["R"]) + 1j * np.array(m["X"])
    f0 = 433.92e6 if band == "433" else 868.0e6
    i = int(np.argmin(abs(f - f0)))
    return dict(f=f, Z=Z, f0=f0, Z0=[float(Z[i].real), float(Z[i].imag)], eta=m["eta_all"][i], Dmax_dBi=None,
                broad=dict(f=m["f"], R=m["R"], X=m["X"]), source="MoM", copper_ohm=0.0, res_MHz=0.0)


def exists(ant, band, case):
    return os.path.exists(path(ant, band, case)) or os.path.exists(path(ant, "both", case)) or \
        (ant == "spring" and case == "free")


def load(ant, band, case):
    if ant == "spring" and case == "free" and not os.path.exists(path(ant, band, case)):
        d = spring_mom(band, case)
        d["res_MHz"] = (series_res(d) or 0) / 1e6
        return d
    if os.path.exists(path(ant, band, case)):
        d = json.load(open(path(ant, band, case)))
    else:
        # fdtd.py "both": the two bands from one run
        b = json.load(open(path(ant, "both", case)))
        d = dict(b["bands"][band], broad=b["broad"], both=True)
    d["Z"] = np.array(d["R"]) + 1j * np.array(d["X"])
    d["f"] = np.array(d["f"])
    if ant == "spring":
        # openEMS has the wire as PEC: add its copper loss from spring.py, taken at the
        # same distance from the first series resonance (that of the 433 MHz run, whose
        # band reaches down to it)
        cu = json.load(open(os.path.join(HERE, "spring.json")))["copper"]
        p433 = path(ant, "433", case)
        fr = series_res(json.load(open(p433))) if os.path.exists(p433) else None
        k = cu["res"] / (fr or cu["res"])
        dr = np.interp(d["f"] * k, cu["f"], cu["dR"])
        dr0 = float(np.interp(d["f0"] * k, cu["f"], cu["dR"]))
        r0 = d["Z0"][0]
        d["eta"] *= r0 / (r0 + dr0)
        d["Z"] = d["Z"] + dr
        d["Z0"] = [r0 + dr0, d["Z0"][1]]
        d["copper_ohm"], d["res_MHz"] = dr0, (fr or 0) / 1e6
    return d


def zat(d, f):
    return np.interp(f, d["f"], d["Z"].real) + 1j * np.interp(f, d["f"], d["Z"].imag)


def bw(f, s11, level=-6):
    ok = s11 <= level
    if not ok.any():
        return 0.0
    lo = hi = int(np.argmin(s11))
    while lo > 0 and ok[lo - 1]:
        lo -= 1
    while hi < len(ok) - 1 and ok[hi + 1]:
        hi += 1
    return (f[hi] - f[lo]) / 1e6


def db(x):
    return float(10 * np.log10(x))


def worst_tol(net, f, z, lvia):
    return min(match.evaluate(n, f, z, lvia=lvia)[1] for n in parts.corners(net))


def short(p):
    if p is None:
        return "–"
    v = repr(p).split(" ")
    return f"{v[0]} {v[1]} {p.lcsc}"


def analyse(ant, cat, lvia):
    run = {(b, c): load(ant, b, c) for b in BANDS for c in CASES}
    out = dict(antenna={f"{b}_{c}": dict(Z=run[(b, c)]["Z0"], eta=run[(b, c)]["eta"],
                                         Dmax_dBi=run[(b, c)]["Dmax_dBi"]) for b in BANDS for c in CASES},
               options={},
               res_MHz={c: (series_res(run[("433", c)]) or series_res(run[("868", c)]) or 0) / 1e6 for c in CASES})
    for b in BANDS:
        w, fr = run[(b, "wrist")], run[(b, "free")]
        f0 = w["f0"]
        zw, zf = zat(w, f0), zat(fr, f0)
        for name, target in (("wrist", zw), ("both", [zw, zf])):
            net, _, _ = match.best_real(f0, target, cat, lvia, SIZES, corners=parts.corners)
            row = dict(parts=[None if p is None else dict(mpn=p.mpn, lcsc=p.lcsc, size=p.size, stock=p.stock)
                              for p in net], text=[short(p) for p in net])
            for c, d in (("wrist", w), ("free", fr)):
                s11 = np.array([match.evaluate(net, f, z, lvia=lvia)[0] for f, z in zip(d["f"], d["Z"])])
                frac = match.evaluate(net, f0, zat(d, f0), lvia=lvia)[1]
                r = row[c] = dict(s11=float(np.interp(f0, d["f"], s11)), delivered=float(frac),
                                  total_dB=db(frac * d["eta"]), bw6_MHz=bw(d["f"], s11),
                                  tol_total_dB=db(worst_tol(net, f0, zat(d, f0), lvia) * d["eta"]))
                if b == "433":
                    h = run[("868", c)]
                    h2 = match.evaluate(net, 2 * f0, zat(h, 2 * f0), lvia=lvia)[1] * h["eta"]
                    r["harmonic_dB"] = db(h2 / (frac * d["eta"]))
            out["options"][f"{b}_{name}"] = row
    return out


def spring():
    """The external spring straight on the 50 ohm pin."""
    out = {}
    for b in BANDS:
        for c in CASES:
            if not exists("spring", b, c):
                continue
            d = load("spring", b, c)
            z = complex(*d["Z0"])
            acc = 1 - abs((z - 50) / (z + 50)) ** 2
            out[(b, c)] = dict(Z=d["Z0"], eta=d["eta"], accepted=acc, total_dB=db(acc * d["eta"]),
                               copper_ohm=d["copper_ohm"], res_MHz=d["res_MHz"], source=d.get("source", "openEMS"))
    return out


def main():
    cat = parts.load()
    lvia = parts.SHUNT_VIA_L
    res = {a: analyse(a, cat, lvia) for a in ANTENNAS
           if all(exists(a, b, c) for b in BANDS for c in CASES)}

    print("## Antenna alone (openEMS)\n")
    print("Self-resonance: the first series resonance (0 = none up to 1.2 GHz). "
          "The spring off the wrist is MoM (spring.py).\n")
    print("| Antenna | Self-resonance free / wrist | Band | Z free (Ω) | Z wrist (Ω) | Radiation eff. free | wrist |")
    print("|---|---|---|---|---|---|---|")
    for a, r in res.items():
        for b in BANDS:
            zf, zw = r["antenna"][f"{b}_free"], r["antenna"][f"{b}_wrist"]
            print(f"| {ANTENNAS[a]} | {r['res_MHz']['free']:.0f} / {r['res_MHz']['wrist']:.0f} MHz | {b} "
                  f"| {zf['Z'][0]:.1f} {zf['Z'][1]:+.1f}j | {zw['Z'][0]:.1f} {zw['Z'][1]:+.1f}j "
                  f"| {zf['eta'] * 100:.1f}% | {zw['eta'] * 100:.1f}% |")

    print("\n## With the matching network (real LCSC parts)\n")
    print("Total = radiated / available from the 50 Ω module (parts, mismatch, antenna). "
          "Tolerance = the worst corner of the parts' tolerances.\n")
    print("| Antenna | Band | Tuned for | P1 | S | P2 | Wrist total (tolerance) | Off-wrist total (tolerance) "
          "| S11 wrist / off | BW −6 dB wrist | 2nd harm. wrist / off |")
    print("|---|---|---|---|---|---|---|---|---|---|---|")
    for a, r in res.items():
        for key, o in r["options"].items():
            b, name = key.split("_")
            w, f = o["wrist"], o["free"]
            hm = f"{w['harmonic_dB']:.0f} / {f['harmonic_dB']:.0f} dB" if "harmonic_dB" in w else ""
            print(f"| {ANTENNAS[a]} | {b} | {name} | {o['text'][0]} | {o['text'][1]} | {o['text'][2]} "
                  f"| **{w['total_dB']:.1f} dB** ({w['tol_total_dB']:.1f}) | {f['total_dB']:.1f} dB ({f['tol_total_dB']:.1f}) "
                  f"| {w['s11']:.1f} / {f['s11']:.1f} dB | {w['bw6_MHz']:.0f} MHz | {hm} |")

    sp = spring()
    if sp:
        print(f"\n## {SPRING}\n")
        print("On the wrist: openEMS with the wire as PEC, plus the wire's copper loss from spring.py. "
              "Off the wrist: spring.py's MoM (copper included). "
              "Total = radiated / available, straight on the 50 Ω pin.\n")
        print("| Band | Case | Model | First series resonance | Z (Ω) | of it copper | Radiation eff. | Accepted | Total |")
        print("|---|---|---|---|---|---|---|---|---|")
        for (b, c), r in sp.items():
            cu = f"{r['copper_ohm']:.1f} Ω" if r["source"] == "openEMS" else "incl."
            print(f"| {b} | {c} | {r['source']} | {r['res_MHz']:.0f} MHz | {r['Z'][0]:.1f} {r['Z'][1]:+.1f}j | {cu} "
                  f"| {r['eta'] * 100:.1f}% | {r['accepted'] * 100:.2f}% | **{r['total_dB']:.1f} dB** |")
        if "spring" in res:
            res["spring"]["direct"] = {f"{b}_{c}": r for (b, c), r in sp.items()}

    mom = json.load(open(os.path.join(HERE, "result_16t_gap8.json")))
    if "ours" in res:
        print("\n## openEMS vs MoM, our helix\n")
        print("| Band | Case | openEMS Z | MoM Z | openEMS rad. eff. | MoM |")
        print("|---|---|---|---|---|---|")
        for b, key in (("433", "f433"), ("868", "f868")):
            for c in CASES:
                z = res["ours"]["antenna"][f"{b}_{c}"]
                print(f"| {b} | {c} | {z['Z'][0]:.1f} {z['Z'][1]:+.1f}j | {mom[key]['Zant'][c]} "
                      f"| {z['eta'] * 100:.1f}% | {mom[key]['eta_rad'][c] * 100:.1f}% |")
    json.dump(dict(shunt_via_nH=lvia * 1e9, results=res), open(os.path.join(HERE, "options.json"), "w"), indent=1)


if __name__ == "__main__":
    main()
