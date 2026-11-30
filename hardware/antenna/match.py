"""Pi matching network between a 50 ohm port (module ANT pin) and the antenna.

    port --+-- [ S ] --+-- antenna
           |           |
          [P1]        [P2]
           |           |
          GND         GND

An L-network is the pi with P1 or P2 not placed. Parts are lossy: inductors
with Q_L, capacitors with Q_C, at the working frequency.
"""
import numpy as np

E24 = np.array([1.0, 1.1, 1.2, 1.3, 1.5, 1.6, 1.8, 2.0, 2.2, 2.4, 2.7, 3.0,
                3.3, 3.6, 3.9, 4.3, 4.7, 5.1, 5.6, 6.2, 6.8, 7.5, 8.2, 9.1])


def snap(v):
    """Nearest E24 value (any decade)."""
    d = 10 ** np.floor(np.log10(v))
    c = E24 * d
    c = np.append(c, 10 * d)
    return float(c[np.argmin(abs(np.log(c / v)))])


class Part:
    def __init__(self, kind, value):
        self.kind, self.value = kind, value      # 'L' henry, 'C' farad

    def z(self, f, QL, QC):
        w = 2 * np.pi * f
        if self.kind == "L":
            x = w * self.value
            q = QL(f) if callable(QL) else QL
            return x / q + 1j * x
        x = 1 / (w * self.value)
        q = QC(f) if callable(QC) else QC
        return x / q - 1j * x

    def __repr__(self):
        if self.kind == "L":
            return f"{self.value * 1e9:.3g} nH"
        return f"{self.value * 1e12:.3g} pF"


def abcd_series(z):
    return np.array([[1, z], [0, 1]], complex)


def abcd_shunt(z):
    return np.array([[1, 0], [1 / z, 1]], complex)


def evaluate(net, f, Zant, QL=40.0, QC=150.0, Z0=50.0, lvia=0.0):
    """net = (P1, S, P2), None for not placed. Returns S11 (dB), and the fraction of
    the available source power that reaches the antenna (network loss + mismatch).
    lvia: inductance of each shunt part's via to ground."""
    P1, S, P2 = net
    jwv = 2j * np.pi * f * lvia
    M = np.eye(2, dtype=complex)
    if P1 is not None:
        M = M @ abcd_shunt(P1.z(f, QL, QC) + jwv)
    if S is not None:
        M = M @ abcd_series(S.z(f, QL, QC))
    if P2 is not None:
        M = M @ abcd_shunt(P2.z(f, QL, QC) + jwv)
    A, B, C, D = M.ravel()
    Zin = (A * Zant + B) / (C * Zant + D)
    G = (Zin - Z0) / (Zin + Z0)
    # voltage/current at the antenna for a 1 V source behind Z0
    Vs = 1.0
    I1 = Vs / (Z0 + Zin)
    V1 = Zin * I1
    # [V1, I1] = M [V2, I2]
    V2, I2 = np.linalg.solve(M, np.array([V1, I1]))
    Pload = 0.5 * np.real(V2 * np.conj(I2))
    Pavail = abs(Vs) ** 2 / (8 * Z0)
    return 20 * np.log10(abs(G) + 1e-12), Pload / Pavail, Zin


def l_networks(f, Zant, Z0=50.0):
    """Lossless L-network solutions (shunt on the port side for R < Z0, else on the
    antenna side). Returns a list of (P1, S, P2) with ideal values."""
    w = 2 * np.pi * f
    R, X = Zant.real, Zant.imag
    out = []

    def part(x):              # reactance -> part
        return Part("L", x / w) if x > 0 else Part("C", -1 / (w * x))

    if R < Z0:
        q = np.sqrt(Z0 / R - 1)
        for sgn in (+1, -1):
            xs = sgn * q * R - X          # series reactance at the antenna
            xp = -sgn * Z0 / q            # shunt reactance at the port
            out.append((part(xp), part(xs), None))
    else:
        # shunt at the antenna brings G to 1/Z0, then series
        Y = 1 / Zant
        Gl, Bl = Y.real, Y.imag
        q = np.sqrt(Z0 * Gl * (1 - Z0 * Gl)) if Z0 * Gl < 1 else None
        if q is not None:
            for sgn in (+1, -1):
                Bsh = -Bl + sgn * np.sqrt(Gl / Z0 - Gl ** 2)
                Ynew = Gl + 1j * (Bl + Bsh)
                xs = -np.imag(1 / Ynew)
                out.append((None, part(xs), part(-1 / Bsh)))
    return out


def snapped(net):
    return tuple(None if p is None else Part(p.kind, snap(p.value)) for p in net)


def neighbours(p, steps=3):
    """E24 values within +-steps of the part's value, same kind."""
    if p is None:
        return [None]
    d = 10 ** np.floor(np.log10(p.value))
    vals = np.concatenate([E24 * d / 10, E24 * d, E24 * d * 10])
    i = np.argmin(abs(np.log(vals / p.value)))
    return [Part(p.kind, float(v)) for v in vals[max(0, i - steps):i + steps + 1]]


TRIM_C = [None] + [Part("C", v * 1e-12) for v in (0.3, 0.5, 0.7, 1.0, 1.2, 1.5, 1.8, 2.2, 2.7, 3.3)]


def best_parts(f, Zant, QL=40.0, QC=150.0, trim=True, lowpass=False):
    """Best E24 pi parts for one frequency: both L-network solutions, neighbours of
    their ideal values, plus an optional small trim capacitor in the empty shunt.
    Zant may be a list (e.g. on and off the wrist): the parts then maximise the
    worst case. lowpass keeps only shunt C / series L networks (harmonic filtering).
    Returns (parts, worst delivered fraction, worst S11 dB, ideal network)."""
    Zs = list(np.atleast_1d(Zant))
    best = None
    for net in l_networks(f, np.mean(Zs)):
        if lowpass and not all(p is None or p.kind == ("L" if i == 1 else "C") for i, p in enumerate(net)):
            continue
        empty = 2 if net[2] is None else 0
        trims = TRIM_C if trim else [None]
        for a in neighbours(net[0]):
            for b in neighbours(net[1], 4):
                for c in neighbours(net[2]):
                    for t in trims:
                        cand = [a, b, c]
                        if t is not None:
                            cand[empty] = t
                        r = [evaluate(tuple(cand), f, z, QL, QC) for z in Zs]
                        frac = min(x[1] for x in r)
                        if best is None or frac > best[1]:
                            best = (tuple(cand), frac, max(x[0] for x in r), net)
    return best


def best_real(f, Zant, catalog, lvia, s_sizes=("0603",), keep_s=None, corners=None):
    """Best low-pass pi (shunt C / series L / shunt C) from real parts with measured
    impedance. Zant may be a list: the parts then maximise the worst case.
    keep_s: an inductor already fitted, only the capacitors are chosen.
    corners(net): the network's tolerance variants, all of them count in the worst case.
    Returns (parts, worst delivered fraction, worst S11 dB)."""
    Zs = list(np.atleast_1d(Zant))
    caps = [None] + [p for p in catalog if p.kind == "C"]
    inds = [keep_s] if keep_s else [p for p in catalog if p.kind == "L" and p.size in s_sizes]
    best = None
    for s in inds:
        for a in caps:
            for c in caps:
                net = (a, s, c)
                # nominal first: skip the corners when it cannot win
                r = [evaluate(net, f, z, lvia=lvia) for z in Zs]
                frac = min(x[1] for x in r)
                if best is not None and frac <= best[1]:
                    continue
                if corners:
                    r += [evaluate(n, f, z, lvia=lvia) for n in corners(net) for z in Zs]
                    frac = min(x[1] for x in r)
                if best is None or frac > best[1]:
                    best = (net, frac, max(x[0] for x in r))
    return best


def describe(net):
    return "P1 " + (repr(net[0]) if net[0] else "-") + ", S " + (repr(net[1]) if net[1] else "-") + \
        ", P2 " + (repr(net[2]) if net[2] else "-")
