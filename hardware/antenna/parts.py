"""LCSC matching parts with their measured impedance.

parts_z.json holds each part's impedance from Murata's S-parameter data
(series-mode fixture: Z = 2 Z0 (1 - S21) / S21), 350-1000 MHz. Rebuild it with
    python3 -I parts.py <dir with the Murata .s2p files>
Stock and prices: LCSC, 2026-11-30. All are JLCPCB extended parts.
"""
import json
import os
import sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
F = np.arange(350e6, 1000e6 + 1, 5e6)
SHUNT_VIA_L = 0.3e-9     # a shunt part's via to the ground pour, 0.6 mm board

# order code, LCSC, kind, size, nominal (H or F), S-parameter file, LCSC stock
CATALOG = [
    # 433 MHz series inductors
    ("LQW18AN68NG00D", "C86135", "L", "0603", 68e-9, "LQW18AN68NG00", "35.7k"),
    ("LQW18AN75NG00D", "C309110", "L", "0603", 75e-9, "LQW18AN75NG00", "1.6k"),
    ("LQW18AS82NG0CD", "C1857995", "L", "0603", 82e-9, "LQW18AS82NG00", "3.6k"),
    ("LQW18AN82NG00D", "C98085", "L", "0603", 82e-9, "LQW18AN82NG00", "13.1k"),
    ("LQW18AN91NG00D", "C189920", "L", "0603", 91e-9, "LQW18AN91NG00", "2.4k"),
    ("LQW18ASR10J0ZD", "C1330687", "L", "0603", 100e-9, "LQW18ASR10J00", "1.6k"),
    ("LQW18ANR10G00D", "C98088", "L", "0603", 100e-9, "LQW18ANR10G00", "22.9k"),
    ("LQW18ANR11G8ZD", "C1329814", "L", "0603", 110e-9, "LQW18ANR11G80", "1.6k"),
    ("LQW18ASR12J00D", "C7295898", "L", "0603", 120e-9, "LQW18ASR12J00", "4.0k"),
    ("LQW18ANR12G00D", "C86138", "L", "0603", 120e-9, "LQW18ANR12G00", "9.3k"),
    ("LQW2BAS82NG00L", "C703723", "L", "0805", 82e-9, "LQW2BAS82NG00", "1.3k"),
    ("LQW2BASR10J00L", "C341802", "L", "0805", 100e-9, "LQW2BASR10J00", "2.85k"),
    ("LQW18ANR13G00D", "C307613", "L", "0603", 130e-9, "LQW18ANR13G00", "–"),
    ("LQW18ANR15G00D", "C113131", "L", "0603", 150e-9, "LQW18ANR15G00", "9.0k"),
    # in between (the V5 strip helix uses 51-62 nH)
    ("LQW18AN18NG00D", "C86133", "L", "0603", 18e-9, "LQW18AN18NG00", "–"),
    ("LQW18AN22NG10D", "C162643", "L", "0603", 22e-9, "LQW18AN22NG10", "21k"),
    ("LQW18AN27NG00D", "C148128", "L", "0603", 27e-9, "LQW18AN27NG00", "9.6k"),
    ("LQW18AN39NJ00D", "C98075", "L", "0603", 39e-9, "LQW18AN39NJ00", "3.7k"),
    ("LQW18AN47NG00D", "C98076", "L", "0603", 47e-9, "LQW18AN47NG00", "–"),
    ("LQW18AN51NG00D", "C162648", "L", "0603", 51e-9, "LQW18AN51NG00", "2.1k"),
    ("LQW18AN56NG00D", "C98079", "L", "0603", 56e-9, "LQW18AN56NG00", "378"),
    ("LQW18AN62NG00D", "C162649", "L", "0603", 62e-9, "LQW18AN62NG00", "7.4k"),
    # 868 MHz series inductors
    ("LQW18AN2N2D10D", "C701164", "L", "0603", 2.2e-9, "LQW18AN2N2D10", "975"),
    ("LQW18AN2N2C80D", "C71648", "L", "0603", 2.2e-9, "LQW18AN2N2C80", "8.7k"),
    ("LQW15AN2N7G80D", "C412269", "L", "0402", 2.7e-9, "LQW15AN2N7G80", "9.3k"),
    ("LQW18AS3N3G00D", "C341699", "L", "0603", 3.3e-9, "LQW18AS3N3G00", "4.0k"),
    ("LQW18AN3N9C10D", "C521237", "L", "0603", 3.9e-9, "LQW18AN3N9C10", "740"),
    ("LQW18AN4N7G80D", "C162647", "L", "0603", 4.7e-9, "LQW18AN4N7G80", "5.6k"),
    ("LQW18AS5N6G0ZD", "C2042054", "L", "0603", 5.6e-9, "LQW18AS5N6G00", "2.7k"),
    ("LQW18AN5N6G80D", "C909847", "L", "0603", 5.6e-9, "LQW18AN5N6G80", "3.0k"),
    ("LQW18AN6N8G80D", "C2050381", "L", "0603", 6.8e-9, "LQW18AN6N8G80", "8.0k"),
    ("LQW18AN8N2G80D", "C5788432", "L", "0603", 8.2e-9, "LQW18AN8N2G80", "9.3k"),
    ("LQW18AN9N1G80D", "C2049208", "L", "0603", 9.1e-9, "LQW18AN9N1G80", "1.5k"),
    ("LQW18AN10NG80D", "C668467", "L", "0603", 10e-9, "LQW18AN10NG80", "3.2k"),
    ("LQW18AN11NG80D", "C2048900", "L", "0603", 11e-9, "LQW18AN11NG80", "6.3k"),
    ("LQW18AN12NG80D", "C341691", "L", "0603", 12e-9, "LQW18AN12NG80", "7.6k"),
    # 0402 C0G high-Q capacitors
    ("GJM1555C1HR50WB01D", "C76912", "C", "0402", 0.5e-12, "GJM1555C1HR50WB01", "109k"),
    ("GJM1555C1H1R0WB01D", "C72134", "C", "0402", 1.0e-12, "GJM1555C1H1R0WB01", "32k"),
    ("GJM1555C1H1R5WB01D", "C76901", "C", "0402", 1.5e-12, "GJM1555C1H1R5WB01", "16.6k"),
    ("GJM1555C1H2R2WB01D", "C88887", "C", "0402", 2.2e-12, "GJM1555C1H2R2WB01", "18.6k"),
    ("GJM1555C1H2R7WB01D", "C88890", "C", "0402", 2.7e-12, "GJM1555C1H2R7WB01", "14.3k"),
    ("GJM1555C1H3R3WB01D", "C88892", "C", "0402", 3.3e-12, "GJM1555C1H3R3WB01", "7.5k"),
    ("GJM1555C1H4R7WB01D", "C88894", "C", "0402", 4.7e-12, "GJM1555C1H4R7WB01", "40k"),
    ("GJM1555C1H5R6BB01D", "C161329", "C", "0402", 5.6e-12, "GJM1555C1H5R6BB01", "63k"),
    ("GJM1555C1H6R8WB01D", "C2169817", "C", "0402", 6.8e-12, "GJM1555C1H6R8WB01", "4.5k"),
    ("GJM1555C1H7R5BB01D", "C497526", "C", "0402", 7.5e-12, "GJM1555C1H7R5BB01", "9.3k"),
    ("GJM1555C1H8R2BB01D", "C161336", "C", "0402", 8.2e-12, "GJM1555C1H8R2BB01", "19.9k"),
    ("GJM1555C1H9R1BB01D", "C497527", "C", "0402", 9.1e-12, "GJM1555C1H9R1BB01", "10k"),
    ("GJM1555C1H100GB01D", "C85873", "C", "0402", 10e-12, "GJM1555C1H100GB01", "10.5k"),
    ("GJM1555C1H120GB01D", "C161305", "C", "0402", 12e-12, "GJM1555C1H120GB01", "16.6k"),
    ("GJM1555C1H150FB01D", "C441742", "C", "0402", 15e-12, "GJM1555C1H150FB01", "316k"),
    ("GJM1555C1H180FB01D", "C237497", "C", "0402", 18e-12, "GJM1555C1H180FB01", "18.6k"),
    ("GJM1555C1H200JB01D", "C2169175", "C", "0402", 20e-12, "GJM1555C1H200JB01", "10.4k"),
    ("GJM1555C1H220FB01D", "C882567", "C", "0402", 22e-12, "GJM1555C1H220FB01", "35.7k"),
    ("GJM1555C1H240FB01D", "C415394", "C", "0402", 24e-12, "GJM1555C1H240FB01", "22.8k"),
    ("GJM1555C1H270FB01D", "C88883", "C", "0402", 27e-12, "GJM1555C1H270FB01", "1.3k"),
]


class Real:
    """A catalogue part: impedance interpolated from the measured data."""

    def __init__(self, d):
        self.__dict__.update(d)
        self.value = d["nominal"]
        self._r, self._x = np.array(d["R"]), np.array(d["X"])

    def z(self, f, QL=None, QC=None):
        return np.interp(f, F, self._r) + 1j * np.interp(f, F, self._x)

    def __repr__(self):
        v = f"{self.value * 1e9:.3g} nH" if self.kind == "L" else f"{self.value * 1e12:.3g} pF"
        return f"{v} {self.mpn} ({self.lcsc})"


class Off:
    """A part at the edge of its tolerance: L or C scaled by (1 + d)."""

    def __init__(self, p, d):
        self.p, self.d = p, d

    def z(self, f, QL=None, QC=None):
        z = self.p.z(f)
        return z.real + 1j * (z.imag * (1 + self.d) if self.p.kind == "L" else z.imag / (1 + self.d))


def tolerance(p):
    """Relative tolerance from the Murata order code."""
    if p.kind == "L":
        code, absolute = p.mpn[10], {"B": 0.1e-9, "C": 0.2e-9, "D": 0.5e-9}
    else:
        code, absolute = p.mpn[13], {"W": 0.05e-12, "B": 0.1e-12, "C": 0.25e-12}
    rel = {"F": 0.01, "G": 0.02, "J": 0.05}.get(code)
    return rel if rel else absolute[code] / p.value


def corners(net):
    """The network at every combination of its parts' tolerance limits."""
    out = [()]
    for p in net:
        opts = [None] if p is None else [Off(p, -tolerance(p)), Off(p, tolerance(p))]
        out = [n + (o,) for n in out for o in opts]
    return out


def load():
    data = json.load(open(os.path.join(HERE, "parts_z.json")))
    return [Real(d) for d in data["parts"]]


def read_series_z(path, z0=50.0):
    f, s21 = [], []
    for line in open(path):
        line = line.split("!")[0].strip()
        if not line or line.startswith("#"):
            continue
        v = [float(x) for x in line.split()]
        f.append(v[0])
        s21.append(v[3] + 1j * v[4])      # RI format, checked in the header
    f, s21 = np.array(f), np.array(s21)
    z = 2 * z0 * (1 - s21) / s21
    return np.interp(F, f, z.real) + 1j * np.interp(F, f, z.imag)


def build(sdir):
    files = {}
    for root, _, names in os.walk(sdir):
        for n in names:
            files[n[:-4]] = os.path.join(root, n)
    out = []
    for mpn, lcsc, kind, size, nominal, sp, stock in CATALOG:
        head = open(files[sp]).read(600)
        assert "Series" in head and "# Hz S RI R 50" in head, sp
        z = read_series_z(files[sp])
        out.append(dict(mpn=mpn, lcsc=lcsc, kind=kind, size=size, nominal=nominal, sparam=sp, stock=stock,
                        R=[round(float(v), 4) for v in z.real], X=[round(float(v), 3) for v in z.imag]))
    json.dump(dict(source="Murata S-parameters (series mode), Z = 2*50*(1-S21)/S21",
                   f_MHz=[float(v / 1e6) for v in F], shunt_via_nH=SHUNT_VIA_L * 1e9, parts=out),
              open(os.path.join(HERE, "parts_z.json"), "w"))
    for p in out:
        w = 2 * np.pi * F
        r, x = np.array(p["R"]), np.array(p["X"])
        for fq in (433.92e6, 868e6):
            i = np.argmin(abs(F - fq))
            eff = x[i] / w[i] * 1e9 if p["kind"] == "L" else -1 / (w[i] * x[i]) * 1e12
            print(f"  {p['mpn']:20s} {fq / 1e6:6.1f} MHz: eff {eff:7.3g} {'nH' if p['kind'] == 'L' else 'pF'}, "
                  f"Q {abs(x[i]) / r[i]:5.0f}", end="")
        print()


if __name__ == "__main__":
    build(sys.argv[1])
