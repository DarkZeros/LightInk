"""Matching parts from measured antenna impedances.

    python3 tune.py <MHz> <R> <X> [<R> <X> ...]      impedances in ohm
    python3 tune.py <MHz> <a.s1p> [<b.s1p> ...]      NanoVNA S11 exports
    add --keep-s <LCSC#> to keep the fitted inductor and choose only P1 and P2

Measure at the antenna-side pad of S, S and P2 not placed (the module stays out of
the measurement), coax shield on the P2 ground pad, calibrated at the end of the
coax, the watch closed with display and battery. Give one measurement on the
wrist and one off it: the parts maximise the worst of them.
"""
import sys
import numpy as np
import match
import parts


def read_s1p(path):
    unit, fmt, z0 = 1.0, "MA", 50.0
    scale = {"HZ": 1, "KHZ": 1e3, "MHZ": 1e6, "GHZ": 1e9}
    f, s = [], []
    for line in open(path):
        line = line.split("!")[0].strip()
        if not line:
            continue
        if line.startswith("#"):
            t = line[1:].upper().split()
            unit = scale.get(t[0], 1e9)
            fmt = t[2] if len(t) > 2 else "MA"
            if "R" in t:
                z0 = float(t[t.index("R") + 1])
            continue
        v = [float(x) for x in line.split()]
        f.append(v[0] * unit)
        if fmt == "RI":
            s.append(v[1] + 1j * v[2])
        elif fmt == "DB":
            s.append(10 ** (v[1] / 20) * np.exp(1j * np.radians(v[2])))
        else:
            s.append(v[1] * np.exp(1j * np.radians(v[2])))
    return np.array(f), np.array(s), z0


def QL(f):
    return 40.0 if f < 600e6 else 50.0


def main(argv):
    keep = None
    if "--keep-s" in argv:
        i = argv.index("--keep-s")
        keep = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    f0 = float(argv[0]) * 1e6
    Zs = []
    if argv[1].lower().endswith(".s1p"):
        for path in argv[1:]:
            f, s, z0 = read_s1p(path)
            S = np.interp(f0, f, s.real) + 1j * np.interp(f0, f, s.imag)
            Zs.append(z0 * (1 + S) / (1 - S))
    else:
        v = [float(x) for x in argv[1:]]
        Zs = [v[i] + 1j * v[i + 1] for i in range(0, len(v) - 1, 2)]
    for Z in Zs:
        print(f"antenna {Z:.2f} ohm at {f0 / 1e6:.2f} MHz")
    for net in match.l_networks(f0, np.mean(Zs)):
        print(f"  ideal  {match.describe(net)}")
    for lp in (True, False):
        net, frac, s11, _ = match.best_parts(f0, Zs, QL=QL, lowpass=lp)
        print(f"  E24    {match.describe(net)}  ->  worst S11 {s11:.1f} dB, worst {frac * 100:.0f}% "
              f"of the power reaches the antenna{'  (low-pass, preferred)' if lp else ''}")
    cat = parts.load()
    s = next((p for p in cat if p.lcsc == keep), None) if keep else None
    if keep and s is None:
        sys.exit(f"{keep} is not in parts_z.json")
    net, frac, s11 = match.best_real(f0, Zs, cat, parts.SHUNT_VIA_L, ("0603", "0402"), keep_s=s)
    print(f"  LCSC   {match.describe(net)}  ->  worst S11 {s11:.1f} dB, worst {frac * 100:.0f}% "
          f"(measured part impedance)")
    print("  then fine-tune on the VNA with the capacitors, one value at a time")


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(1)
    main(sys.argv[1:])
