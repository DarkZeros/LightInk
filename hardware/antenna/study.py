"""Design sweep for the 32 x 6 mm helix on 0.6 mm FR4. Run: python3 study.py [turns...]"""
import sys
import time
import numpy as np
import helix

F433, F868 = 433.92e6, 868.0e6


def geometry(turns, gap=8.0, pad=0.6):
    length = 32.0 - pad          # via centre to via centre over all turns
    pitch = length / turns
    width = 6.0 - pad
    # slanted traces: keep 0.2 mm copper clearance between neighbours, max 1 mm
    slant = np.arctan2(pitch / 2, width)
    trace = float(np.clip(np.floor((pitch * np.cos(slant) - 0.2) * 20) / 20, 0.25, 1.0))
    return dict(turns=turns, length=length, width=width, trace=trace, via_drill=0.3,
                h=0.6, gap=gap, x0=1.0 + pad / 2)


def run(geo, freqs, tissue_mm=None):
    r = helix.sweep(freqs, tissue_mm=tissue_mm, **geo)
    return np.array([x[0] for x in r]), np.array([x[1] for x in r]), np.array([x[2] for x in r])


def report(tag, f, Z, eta):
    res = helix.resonance(f, Z)
    i4 = np.argmin(abs(f - F433)); i8 = np.argmin(abs(f - F868))
    print(f"  {tag:6s} res {[round(x / 1e6) for x in res]} MHz | 433: {Z[i4]:.1f} eta {eta[i4]*100:.1f}% "
          f"| 868: {Z[i8]:.0f} eta {eta[i8]*100:.1f}%", flush=True)


if __name__ == "__main__":
    turns = [int(a) for a in sys.argv[1:]] or [16, 20, 24, 28, 32]
    freqs = np.unique(np.concatenate([np.arange(300e6, 1000e6, 20e6), [F433, F868]]))
    for gap in (8.0, 4.0):
        for n in turns:
            geo = geometry(n, gap)
            t = time.time()
            print(f"turns {n} pitch {geo['length']/n:.2f} trace {geo['trace']} gap {gap}", flush=True)
            for tissue in (None, 5.0):
                f, Z, eta = run(geo, freqs, tissue)
                report("free" if tissue is None else "wrist", f, Z, eta)
            print(f"  ({time.time() - t:.0f} s)", flush=True)
