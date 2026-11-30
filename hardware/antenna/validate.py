"""Checks of mom.py against known results. Run: python3 validate.py"""
import numpy as np
from scipy import integrate, special
import mom


def dipole(L, a, nseg, f=299792458.0):
    m = mom.Model()
    m.wire([0, 0, -L / 2], [0, 0, L / 2], a, nseg=nseg)
    m.build()
    r = mom.solve(m, f, feed=m.basis_at([0, 0, 0]))
    return r


print("1. Centre-fed dipole, lambda = 1 m, a = 1 mm")
for nseg in (20, 40):
    for L in (0.46, 0.47, 0.48, 0.50):
        r = dipole(L, 1e-3, nseg)
        print(f"   nseg {nseg:3d} L {L:.2f}  Zin {r['Zin']:.1f}  Prad/Pin {r['eta']:.4f}")
print("   reference (thin-wire, a/lambda=0.001): ~0.475 resonance at ~70 ohm, L=0.5: ~80+j45")

print("2. Short dipole L = 0.05 lambda")
r = dipole(0.05, 1e-4, 20)
print(f"   R {r['Zin'].real:.3f} ohm, 20 pi^2 (L/lambda)^2 = {20 * np.pi ** 2 * 0.05 ** 2:.3f}")

print("3. Slab static images vs Hankel integral (eps 4.4, h 0.6 mm)")
er, h = 4.4, 0.6e-3
K = (er - 1) / (er + 1)


def hankel(F, rho):
    v, _ = integrate.quad(lambda x: special.j0(x * rho) * F(x), 0, 2e5, limit=2000)
    return v


Ftop = lambda x: 2 * (1 + K * np.exp(-2 * x * h)) / ((1 + er) * (1 - K ** 2 * np.exp(-2 * x * h)))
Fbot = lambda x: 2 * np.exp(-x * h) * (1 + K) / ((1 + er) * (1 - K ** 2 * np.exp(-2 * x * h)))
imgs = mom.slab_images(er, h)
for rho in (0.3e-3, 1e-3, 3e-3, 20e-3):
    pots = []
    for z in (h / 2, -h / 2):
        zp = h / 2
        pots.append(sum(st / np.hypot(rho, z - (sg * zp + off)) for st, sg, off in imgs))
    # Hankel: subtract the 1/rho part of Ftop analytically for convergence
    Ft_inf = 2 / (1 + er)
    ht = hankel(lambda x: Ftop(x) - Ft_inf, rho) + Ft_inf / rho
    hb = hankel(Fbot, rho)
    print(f"   rho {rho*1e3:5.1f} mm  top {pots[0]*rho:.4f} vs {ht*rho:.4f}   "
          f"bottom {pots[1]*rho:.4f} vs {hb*rho:.4f}   (x rho; 1 = vacuum)")
