"""Multiport MoM screen of small helices: one solve per frequency, parts as circuits.

Ports (delta gaps): 0 = the feed (ground end of the feed wire), then one in the middle of
every turn's top trace ("ser", closed = the plain helix), then pins (a top trace from the
inner via after turn k straight down to the ground edge, gap at the ground end).

    python3 momports.py run <name> <xe> [pins k,k,..] [--tissue]   -> momports_<tag>.npz here
    python3 momports.py scan <npz> ...     per turn, the series inductor that sets f2 = RATIO f1

<name> as in dualmode.parse(), <xe> the feed's x on the 34 mm ground (mm). The V5 strip
helix came from this screen (README).
"""
import os
import sys
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mom      # noqa: E402
import helix    # noqa: E402
import dualmode  # noqa: E402

MM = 1e-3
RATIO = 2.06       # f2/f1 in the MoM for 2.0 on the wrist (openEMS: 0.833 / 0.810)
FREQS = np.concatenate([np.arange(380e6, 620e6 + 1, 10e6), np.arange(820e6, 1180e6 + 1, 20e6)])


def build(name, xe, pins=(), h=0.6, gnd_w=34.0, gnd_h=36.0, grid=3.0, seg=1.8):
    g = dualmode.parse(name)
    W, gap, taper, trace = g["width"], g["gap"], g["taper"], g["trace"]
    m = mom.Model()
    rs = mom.skin_rs
    hh = h * MM
    zt, zb = hh / 2, -hh / 2
    a_via = 0.4 * MM / 2
    via_loss = lambda f: 1.2 * rs(f) / (2 * np.pi * a_via)
    seg = seg * MM
    xe_ = xe * MM
    sers, inner = [], []
    (d, pitches), = g["branches"]
    x, y0, yf = xe_, None, None
    for k, t in enumerate(pitches):
        pk, wk = (t, W) if np.isscalar(t) else t
        wt = min(1.0, pk / 2) * MM if taper else trace * MM
        a_t = wt / 4
        t_loss = (lambda f, wt=wt: 1.5 * rs(f) / (2 * wt))
        q, y1 = pk * d * MM, wk * MM
        y0 = y1 if y0 is None else y0
        yf = y0 if k == 0 else yf
        A, B = np.array([x, y0, zt]), np.array([x + q / 2, 0.0, zt])
        mid = (A + B) / 2
        m.wire(A, mid, a_t, maxlen=seg, rloss=t_loss, tag="top")
        m.wire(mid, B, a_t, maxlen=seg, rloss=t_loss, tag="top")
        sers.append(mid)
        m.wire([x + q / 2, 0.0, zt], [x + q / 2, 0.0, zb], a_via, nseg=1, rloss=via_loss, tag="via")
        m.wire([x + q / 2, 0.0, zb], [x + q, y1, zb], a_t, maxlen=seg, rloss=t_loss, tag="bot")
        m.wire([x + q, y1, zb], [x + q, y1, zt], a_via, nseg=1, rloss=via_loss, tag="via")
        x, y0 = x + q, y1
        inner.append((x, y1))
    yg = (W + gap) * MM
    a_g = grid * MM / (2 * np.pi)
    g_loss = lambda f: 1.2 * rs(f) / (2 * np.pi * a_g)
    gw, gh = gnd_w * MM, gnd_h * MM
    nx, ny = int(round(gw / (grid * MM))), int(round(gh / (grid * MM)))
    xs = np.linspace(0, gw, nx + 1)
    ys = np.linspace(yg, yg + gh, ny + 1)
    j = int(np.argmin(np.abs(xs - xe_)))
    xs[j] = xe_
    pin_x = [inner[k - 1][0] for k in pins]
    top = np.unique(np.concatenate([xs, pin_x]))
    for i in range(len(top) - 1):
        m.wire([top[i], yg, zt], [top[i + 1], yg, zt], a_g, nseg=1, rloss=g_loss, tag="gnd")
    for yv in ys[1:]:
        for i in range(nx):
            m.wire([xs[i], yv, zt], [xs[i + 1], yv, zt], a_g, nseg=1, rloss=g_loss, tag="gnd")
    for xv in xs:
        for i in range(ny):
            m.wire([xv, ys[i], zt], [xv, ys[i + 1], zt], a_g, nseg=1, rloss=g_loss, tag="gnd")
    wf = 1.0 * MM if taper else trace * MM
    f_loss = lambda f: 1.5 * rs(f) / (2 * wf)
    fe = m.wire([xe_, yf, zt], [xe_, yg, zt], wf / 4, maxlen=seg, rloss=f_loss, tag="feed")
    wp = 0.4 * MM
    p_loss = lambda f: 1.5 * rs(f) / (2 * wp)
    pe = []
    for k in pins:
        xk, yk = inner[k - 1]
        pe.append(m.wire([xk, yk, zt], [xk, yg, zt], wp / 4, maxlen=seg, rloss=p_loss, tag="pin"))
    m.build()
    E = [helix._feed_basis(m, [xe_, yg, zt], fe[-2])]
    for s in sers:
        e = np.zeros(m.Pm.shape[1])
        e[m.basis_at(s)] = 1.0
        E.append(e)
    for k, w in zip(pins, pe):
        E.append(helix._feed_basis(m, m.pts[w[-1]], w[-2]))
    return m, np.array(E).T, dict(W=W, gap=gap, inner=[(a / MM, b / MM) for a, b in inner],
                                  n=len(pitches), pins=list(pins))


def solve_f(job):
    name, xe, pins, tissue, f = job
    m, E, info = build(name, xe, pins)
    t = (helix.tissue_eps(f), -0.3 * MM - 8.0 * MM) if tissue else None
    r = mom.solve(m, f, slab=(helix.FR4, 0.6 * MM), tissue=t, feed=E[:, 0], need_rad=True)
    X = np.linalg.solve(r["Z"], E.astype(complex))
    Y = E.T @ X
    G = X.conj().T @ r["Zr"] @ X
    return Y, G


def run(name, xe, pins=(), tissue=False, jobs=7):
    from concurrent.futures import ProcessPoolExecutor
    tag = f"{name}_x{xe:g}" + (f"_p{'-'.join(map(str, pins))}" if pins else "") + ("_wrist" if tissue else "")
    with ProcessPoolExecutor(jobs) as ex:
        r = list(ex.map(solve_f, [(name, xe, tuple(pins), tissue, f) for f in FREQS]))
    _, _, info = build(name, xe, pins)
    path = f"momports_{tag}.npz"
    np.savez(path, f=FREQS, Y=np.array([a for a, _ in r]), G=np.array([b for _, b in r]),
             n=info["n"], pins=np.array(info["pins"]), inner=np.array(info["inner"]))
    return path


# ---- circuits on the port matrices ----

def zpart(kind, v, f, q=None):
    w = 2 * np.pi * f
    if kind == "L":
        return w * v * (1j + 1 / (q or 50.0))
    if kind == "C":
        return 1 / (1j * w * v) + 1 / (w * v * (q or 300.0))
    if kind == "short":
        return 0.0
    raise ValueError(kind)


def network(Y, G, src, loads):
    """loads: {port: Z (complex) or None = open}; ports not named are shorted (closed gaps).
    Returns Zin at src and the radiation efficiency."""
    P = Y.shape[0]
    opens = [p for p, z in loads.items() if z is None]
    fin = [p for p, z in loads.items() if z is not None and z != 0]
    U = fin + opens
    if not U:
        Is = Y[src, src]
        V = np.zeros(P, complex)
        V[src] = 1
    else:
        nL = len(fin)
        D = np.diag([loads[p] for p in fin]) if nL else np.zeros((0, 0))
        A = np.zeros((len(U), len(U)), complex)
        b = np.zeros(len(U), complex)
        YUU = Y[np.ix_(U, U)]
        YUs = Y[U, src]
        # rows for finite loads: V_L + D (Y_LU V_U + Y_Ls) = 0
        A[:nL, :] = D @ YUU[:nL, :]
        A[:nL, :nL] += np.eye(nL)
        b[:nL] = -D @ YUs[:nL]
        # rows for opens: Y_OU V_U + Y_Os = 0
        A[nL:, :] = YUU[nL:, :]
        b[nL:] = -YUs[nL:]
        VU = np.linalg.solve(A, b)
        V = np.zeros(P, complex)
        V[src] = 1
        V[U] = VU
        Is = Y[src, :] @ V
    Zin = 1 / Is
    prad = 0.5 * np.real(V.conj() @ G @ V)
    pin = 0.5 * np.real(np.conj(Is))
    return Zin, prad / pin


# ---- analysis ----

def load(path):
    d = np.load(path)
    return dict(f=d["f"], Y=d["Y"], G=d["G"], n=int(d["n"]), pins=list(d["pins"]), inner=d["inner"])


def curve(d, loads=None, src=0):
    """loads: {port: callable f -> Z, or None (open)}; returns Zin(f), eta(f)."""
    loads = loads or {}
    Z, E = [], []
    for i, f in enumerate(d["f"]):
        lf = {p: (None if z is None else z(f)) for p, z in loads.items()}
        z, e = network(d["Y"][i], d["G"][i], src, lf)
        Z.append(z)
        E.append(e)
    return np.array(Z), np.array(E)


def series_res(f, Z, E):
    """Series resonances (X crossing up) on each sub-grid: [(f, R, eta)]."""
    out = []
    X = Z.imag
    for i in range(len(f) - 1):
        if f[i + 1] - f[i] > 50e6:
            continue
        if X[i] < 0 <= X[i + 1]:
            t = -X[i] / (X[i + 1] - X[i])
            out.append((f[i] + t * (f[i + 1] - f[i]), Z[i].real + t * (Z[i + 1].real - Z[i].real),
                        E[i] + t * (E[i + 1] - E[i])))
    return out


def ser_port(k):
    return k            # top trace of turn k (1 = the turn at the feed)


def pin_port(d, k):
    return d["n"] + 1 + d["pins"].index(k)


def modes(d, loads, src=0):
    """(f1, R1, eta1), (f2, R2, eta2) or None: the first series resonance on each sub-grid."""
    Z, E = curve(d, loads, src)
    r = series_res(d["f"], Z, E)
    lo = [x for x in r if x[0] < 700e6]
    hi = [x for x in r if x[0] > 700e6]
    return (lo[0] if lo else None), (hi[0] if hi else None)


def scan_series(d, q=50.0, Ls=None):
    """A series inductor in turn k's top trace: for each k, the L where f2 = 2 f1."""
    Ls = np.geomspace(0.5e-9, 120e-9, 48) if Ls is None else Ls
    out = []
    for k in range(1, d["n"] + 1):
        rows = []
        for L in Ls:
            m1, m2 = modes(d, {k: (lambda f, L=L: zpart("L", L, f, q))})
            if m1 and m2:
                rows.append((L, m1, m2, m2[0] / m1[0]))
        for a, b in zip(rows[:-1], rows[1:]):
            if (a[3] - RATIO) * (b[3] - RATIO) <= 0 and a[3] != b[3]:
                t = (RATIO - a[3]) / (b[3] - a[3])
                lerp = lambda u, v: u + t * (v - u)
                out.append(dict(k=k, L=lerp(a[0], b[0]), f1=lerp(a[1][0], b[1][0]), R1=lerp(a[1][1], b[1][1]),
                                eta1=lerp(a[1][2], b[1][2]), f2=lerp(a[2][0], b[2][0]),
                                R2=lerp(a[2][1], b[2][1]), eta2=lerp(a[2][2], b[2][2])))
                break
    return out


def scan_pins(d, Cs=None):
    """A capacitor from the inner via after turn k to the ground (the pins of the run; the
    other pins open): for each pin, the C where f2 = 2 f1."""
    Cs = np.geomspace(0.05e-12, 10e-12, 48) if Cs is None else Cs
    out = []
    for k in d["pins"]:
        others = {pin_port(d, j): None for j in d["pins"] if j != k}
        rows = []
        for C in Cs:
            m1, m2 = modes(d, dict(others, **{pin_port(d, k): (lambda f, C=C: zpart("C", C, f))}))
            if m1 and m2:
                rows.append((C, m1, m2, m2[0] / m1[0]))
        for a, b in zip(rows[:-1], rows[1:]):
            if (a[3] - RATIO) * (b[3] - RATIO) <= 0 and a[3] != b[3]:
                t = (RATIO - a[3]) / (b[3] - a[3])
                lerp = lambda u, v: u + t * (v - u)
                out.append(dict(k=k, C=lerp(a[0], b[0]), f1=lerp(a[1][0], b[1][0]), R1=lerp(a[1][1], b[1][1]),
                                eta1=lerp(a[1][2], b[1][2]), f2=lerp(a[2][0], b[2][0]),
                                R2=lerp(a[2][1], b[2][1]), eta2=lerp(a[2][2], b[2][2])))
                break
    return out


def show_scan(path, q=50.0):
    d = load(path)
    m1, m2 = modes(d, {})
    print(os.path.basename(path), "plain:", m1 and f"{m1[0] / 1e6:.0f} MHz R {m1[1]:.1f} eta {m1[2] * 100:.2f}%",
          "|", m2 and f"{m2[0] / 1e6:.0f} MHz R {m2[1]:.1f} eta {m2[2] * 100:.2f}%")
    for r in scan_series(d, q):
        print(f"  turn {r['k']:2d} L {r['L'] * 1e9:6.1f} nH: {r['f1'] / 1e6:4.0f} MHz R {r['R1']:5.1f} eta "
              f"{r['eta1'] * 100:5.2f}% | {r['f2'] / 1e6:5.0f} MHz R {r['R2']:5.1f} eta {r['eta2'] * 100:5.2f}%")


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[0] == "run":
        tissue = "--tissue" in a
        a = [x for x in a if x != "--tissue"]
        pins = [int(v) for v in a[3].split(",")] if len(a) > 3 else []
        print(run(a[1], float(a[2]), pins, tissue), flush=True)
    elif a[0] == "scan":
        for p in a[1:]:
            show_scan(p)
