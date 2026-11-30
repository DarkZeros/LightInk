"""Thin-wire method of moments (mixed potential EFIE, rooftop basis, Galerkin).

Wires are straight segments; a node shared by n segments carries n-1 rooftop
basis functions, free ends carry none. The excitation is a delta gap on one
node. Losses: a resistance per metre on each segment (skin effect).

Media, quasi-static (the structure is much smaller than a wavelength):
- an optional dielectric slab |z| <= h/2 (the PCB), all wires inside or on it;
  its effect is put in the scalar-potential kernel with the static image series
  of a slab, plus the free-space retardation term (e^-jkR - 1)/R;
- an optional lossy half-space z < zt (the wrist), one static image.
The vector-potential kernel stays the free-space one (non-magnetic media).

Radiated power is computed from the currents with the free-space kernel
sin(kR)/R, so efficiency = Prad / Pin.
"""
import numpy as np

C0 = 299792458.0
MU0 = 4e-7 * np.pi
EPS0 = 1.0 / (MU0 * C0 ** 2)


def gauss01(n):
    x, w = np.polynomial.legendre.leggauss(n)
    return (x + 1) / 2, w / 2


def skin_rs(f, sigma=5.8e7):
    """Surface resistance (ohm/square) of a good conductor."""
    return np.sqrt(np.pi * f * MU0 / sigma)


class Model:
    def __init__(self, tol=1e-8):
        self.pts, self.key, self.segs = [], {}, []
        self.rad, self.rloss, self.tags = [], [], []
        self.tol = tol

    def node(self, p):
        p = np.asarray(p, float)
        k = tuple(np.round(p / self.tol).astype(np.int64))
        if k not in self.key:
            self.key[k] = len(self.pts)
            self.pts.append(p)
        return self.key[k]

    def wire(self, a, b, radius, maxlen=None, nseg=None, rloss=0.0, tag=""):
        """rloss: callable f -> ohm/m, or a number."""
        a, b = np.asarray(a, float), np.asarray(b, float)
        if nseg is None:
            nseg = max(1, int(np.ceil(np.linalg.norm(b - a) / maxlen - 1e-9)))
        ids = [self.node(a + (b - a) * i / nseg) for i in range(nseg + 1)]
        for i in range(nseg):
            self.segs.append((ids[i], ids[i + 1]))
            self.rad.append(radius)
            self.rloss.append(rloss)
            self.tags.append(tag)
        return ids

    def build(self, ng=4):
        P = np.array(self.pts)
        S = np.array(self.segs)
        self.A, self.B = P[S[:, 0]], P[S[:, 1]]
        d = self.B - self.A
        self.L = np.linalg.norm(d, axis=1)
        self.u = d / self.L[:, None]
        self.a = np.array(self.rad, float)
        N = len(S)
        att = [[] for _ in self.pts]
        for q, (i, j) in enumerate(self.segs):
            att[i].append((q, 0))
            att[j].append((q, 1))
        halves, bnode = [], []
        for n, lst in enumerate(att):
            if len(lst) < 2:
                continue
            r, er = lst[0]
            for k, ek in lst[1:]:
                # current flows along the ref segment into the node, then out along k
                halves.append([(r, er, +1 if er == 1 else -1), (k, ek, +1 if ek == 0 else -1)])
                bnode.append(n)
        M = len(halves)
        Pm = np.zeros((2 * N, M))
        Qm = np.zeros((N, M))
        for m, h in enumerate(halves):
            for q, sh, sg in h:      # shape 1 = t (peak at B), shape 0 = 1 - t (peak at A)
                Pm[2 * q + sh, m] += sg
                Qm[q, m] += sg * (1.0 if sh == 1 else -1.0) / self.L[q]
        self.Pm, self.Qm, self.bnode = Pm, Qm, np.array(bnode)
        self.ng = ng
        t, w = gauss01(ng)
        self.t, self.w = t, w
        # Gauss points of every segment, [N*ng, 3]
        self.gp = (self.A[:, None, :] + d[:, None, :] * t[None, :, None]).reshape(-1, 3)
        return self

    def basis_at(self, p):
        n = self.key[tuple(np.round(np.asarray(p, float) / self.tol).astype(np.int64))]
        m = np.nonzero(self.bnode == n)[0]
        assert len(m) == 1, f"feed node has {len(m)} bases"
        return m[0]


def _line_int(R, A, u, L, a):
    """Analytic integrals over each segment of 1/Rr and (s/L)/Rr, Rr = reduced kernel."""
    d = R[:, None, :] - A[None, :, :]
    s0 = np.einsum("knj,nj->kn", d, u)
    rho2 = np.maximum(np.einsum("knj,knj->kn", d, d) - s0 ** 2, 0.0) + a[None, :] ** 2
    rho = np.sqrt(rho2)
    Ln = L[None, :]
    I0 = np.arcsinh((Ln - s0) / rho) + np.arcsinh(s0 / rho)
    R0 = np.sqrt(s0 ** 2 + rho2)
    R1 = np.sqrt((Ln - s0) ** 2 + rho2)
    I1 = ((R1 - R0) + s0 * I0) / Ln
    return I0, I1


def slab_images(eps_r, h, nimg=14):
    """Static images of a slab |z|<=h/2 for source and observer inside it.
    Returns a list of (strength, sign, offset): image z = sign*z' + offset,
    potential = sum strength / |r - r_img| (free-space units, i.e. 1/R alone
    is the vacuum). Strengths carry the 1/eps_r factor."""
    K = (eps_r - 1) / (eps_r + 1)
    out = [(1.0 / eps_r, +1, 0.0)]
    for n in range(-nimg, nimg + 1):
        if n != 0:
            out.append((K ** (2 * abs(n)) / eps_r, +1, 2 * n * h))
        out.append((K ** abs(2 * n + 1) / eps_r, -1, (2 * n + 1) * h))
    return out


def solve(model, f, slab=None, tissue=None, feed=None, need_rad=True):
    """slab = (eps_r complex, h); tissue = (eps complex, z_surface) with wires above.
    Returns dict with Zin, I, Prad, Pin, eta."""
    m = model
    k = 2 * np.pi * f / C0
    w0 = 2 * np.pi * f
    N, ng = len(m.L), m.ng
    gp = m.gp
    cache = m.__dict__.setdefault("_cache", {})
    # free-space singular part for the vector potential (static, cached)
    if "I01" not in cache:
        cache["I01"] = _line_int(gp, m.A, m.u, m.L, m.a)
        D = gp[:, None, :] - gp[None, :, :]
        cache["Rr"] = np.sqrt(np.einsum("kjc,kjc->kj", D, D) + np.repeat(m.a, ng)[None, :] ** 2)
        cache["R"] = np.sqrt(np.einsum("kjc,kjc->kj", D, D))
    I0, I1 = cache["I01"]
    # smooth part (e^-jkR - 1)/R, source Gauss points
    Rr = cache["Rr"]
    fs = np.expm1(-1j * k * Rr) / Rr
    wq = (m.w[None, :] * m.L[:, None]).reshape(-1)        # weights of source points
    tq = np.tile(m.t, N)
    fsw = (fs * wq[None, :]).reshape(N * ng, N, ng)
    S0 = fsw.sum(axis=2)
    S1 = (fsw * m.t[None, None, :]).sum(axis=2)
    J0 = I0 + S0
    J1 = I1 + S1
    # scalar-potential kernel
    if slab is None and tissue is None:
        Jp = J0
    else:
        skey = ("slab", slab)
        if skey not in cache:
            Ist = np.zeros_like(I0, dtype=complex)
            imgs = slab_images(*slab) if slab is not None else [(1.0, +1, 0.0)]
            for st, sg, off in imgs:
                Ai = m.A.copy(); Bi = m.B.copy()
                Ai[:, 2] = sg * Ai[:, 2] + off
                Bi[:, 2] = sg * Bi[:, 2] + off
                di = Bi - Ai
                Ist = Ist + st * _line_int(gp, Ai, di / m.L[:, None], m.L, m.a)[0]
            cache[skey] = Ist
        Ist = cache[skey]
        if tissue is not None:
            et, zt = tissue
            Kt = (1 - et) / (1 + et)
            tkey = ("tissue", zt)
            if tkey not in cache:
                Ai = m.A.copy(); Bi = m.B.copy()
                Ai[:, 2] = 2 * zt - Ai[:, 2]
                Bi[:, 2] = 2 * zt - Bi[:, 2]
                di = Bi - Ai
                cache[tkey] = _line_int(gp, Ai, di / m.L[:, None], m.L, m.a)[0]
            Ist = Ist + Kt * cache[tkey]
        Jp = Ist + S0
    # Galerkin outer integrals
    J0 = J0.reshape(N, ng, N); J1 = J1.reshape(N, ng, N); Jp = Jp.reshape(N, ng, N)
    wo = m.w[None, :, None] * m.L[:, None, None]
    Sa = [1 - m.t, m.t]
    Jb = [J0 - J1, J1]
    uu = m.u @ m.u.T
    A2 = np.zeros((N, 2, N, 2), complex)
    for a in range(2):
        for b in range(2):
            A2[:, a, :, b] = uu * (wo * Sa[a][None, :, None] * Jb[b]).sum(axis=1)
    A2 = A2.reshape(2 * N, 2 * N)
    Phi = (wo * Jp).sum(axis=1)
    Z = 1j * w0 * MU0 / (4 * np.pi) * (m.Pm.T @ A2 @ m.Pm) \
        - 1j / (4 * np.pi * w0 * EPS0) * (m.Qm.T @ Phi @ m.Qm)
    # conductor loss
    rl = np.array([r(f) if callable(r) else r for r in m.rloss])
    if np.any(rl):
        Lm = np.zeros((N, 2, N, 2))
        idx = np.arange(N)
        Lm[idx, 0, idx, 0] = Lm[idx, 1, idx, 1] = rl * m.L / 3
        Lm[idx, 0, idx, 1] = Lm[idx, 1, idx, 0] = rl * m.L / 6
        Z = Z + m.Pm.T @ Lm.reshape(2 * N, 2 * N) @ m.Pm
    # feed: a basis index, or a vector e (delta gap on one wire at a junction:
    # e_m = sign of that wire's half in basis m; feed current = e . I)
    if np.ndim(feed) == 0:
        e = np.zeros(Z.shape[0])
        e[feed] = 1.0
    else:
        e = np.asarray(feed, float)
    I = np.linalg.solve(Z, e.astype(complex))
    If = e @ I
    Zin = 1 / If
    out = dict(Zin=Zin, I=I, Pin=0.5 * np.real(np.conj(If)), Z=Z, e=e)
    if need_rad:
        R = cache["R"]
        sk = np.where(R > 0, np.sin(k * R) / np.where(R > 0, R, 1), k)
        W = wq[:, None] * wq[None, :]
        skw = (sk * W).reshape(N, ng, N, ng)
        RA = np.zeros((N, 2, N, 2))
        for a in range(2):
            for b in range(2):
                RA[:, a, :, b] = uu * np.einsum("pi,piqj,qj->pq", np.broadcast_to(Sa[a], (N, ng)),
                                                skw, np.broadcast_to(Sa[b], (N, ng)))
        RP = skw.sum(axis=(1, 3))
        Zr = w0 * MU0 / (4 * np.pi) * (m.Pm.T @ RA.reshape(2 * N, 2 * N) @ m.Pm) \
            - 1 / (4 * np.pi * w0 * EPS0) * (m.Qm.T @ RP @ m.Qm)
        out["Prad"] = 0.5 * np.real(np.conj(I) @ Zr @ I)
        out["Zr"] = Zr
        out["eta"] = out["Prad"] / out["Pin"]
    return out
