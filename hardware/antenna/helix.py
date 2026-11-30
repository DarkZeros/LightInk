"""PCB helix (top + bottom traces joined by vias) at the top edge of the watch board.

Axes (mm in the parameters, metres in the model): x along the board's top edge,
y down into the board (the helix strip first, then the ground pour), z normal to
the board, slab |z| <= h/2. The feed is a wire on the top layer from the helix's
first via (inner row) straight to the ground edge; the source sits at the ground.
"""
import numpy as np
import mom

MM = 1e-3
FR4 = 4.4 * (1 - 0.02j)
# 0.4 x muscle (Gabriel) at 433 MHz: eps 56.9, sigma 0.805 S/m
MUSCLE = (56.9, 0.805)


def tissue_eps(f, eps=MUSCLE[0], sigma=MUSCLE[1]):
    return eps - 1j * sigma / (2 * np.pi * f * mom.EPS0)


DEFAULT = dict(
    length=32.0,      # helix length along x (via centre to via centre plus one pitch)
    width=5.0,        # via row spacing
    turns=16,
    trace=0.8,        # trace width
    via_drill=0.4,
    h=0.6,            # board thickness
    gap=8.0,          # inner via row to ground edge
    gnd_w=34.0, gnd_h=36.0,
    x0=1.0,           # helix start x (feed end is at x0 + length)
    grid=3.0,
    seg=1.8,
    loss=True,
    open_end="via",   # helix ends after a via ("via") or a trace ("trace")
    style="angled",   # "angled": both layers slanted; "straight": top straight across, bottom slanted
    branches=None,    # angled only: [(direction -1 left / +1 right, [pitch or (pitch, width) of each
                      # turn from the feed])], all from the feed at x0 + length; None = one uniform
                      # helix to the left. width: the turn's inner row (default the helix width)
    taper=False,      # branches: each turn's trace half its pitch (at most 1 mm), a 1 mm feed trace
    shunt=None,       # (dx, dy): a 0.3 mm copper loop from the feed dy above the ground edge, dx
                      # along x, down into the ground (fdtd.py: shunt)
    fins=(),          # [(turn, bar, gap)]: a trace from the turn's last inner via (branch 0) towards
                      # the ground, ending in a 1 mm wide bar `bar` long, `gap` from the ground edge
)


def build(**kw):
    p = dict(DEFAULT, **kw)
    h = p["h"] * MM
    m = mom.Model()
    rs = mom.skin_rs
    w = p["trace"] * MM
    a_tr = w / 4
    a_via = p["via_drill"] * MM / 2
    a_g = p["grid"] * MM / (2 * np.pi)
    # loss per metre: strip edge crowding + roughness ~1.5 on traces, 1.2 elsewhere
    tr_loss = (lambda f: 1.5 * rs(f) / (2 * w)) if p["loss"] else 0.0
    via_loss = (lambda f: 1.2 * rs(f) / (2 * np.pi * a_via)) if p["loss"] else 0.0
    g_loss = (lambda f: 1.2 * rs(f) / (2 * np.pi * a_g)) if p["loss"] else 0.0
    seg = p["seg"] * MM
    N, L = p["turns"], p["length"] * MM
    pitch = L / N
    yo = 0.0
    yi = p["width"] * MM
    zt, zb = h / 2, -h / 2
    xe = (p["x0"] + p["length"]) * MM     # feed end
    x = xe
    straight = p["style"] == "straight"
    yf, inner = yi, []
    for d, pitches in (p["branches"] or []):
        x, y0 = xe, None
        for k, t in enumerate(pitches):
            pk, wk = (t, p["width"]) if np.isscalar(t) else t
            wt = min(1.0, pk / 2) * MM if p["taper"] else w
            a_t = wt / 4
            t_loss = (lambda f, wt=wt: 1.5 * rs(f) / (2 * wt)) if p["loss"] else 0.0
            pk, y1 = pk * d * MM, wk * MM
            y0 = y1 if y0 is None else y0
            yf = y0 if k == 0 else yf
            m.wire([x, y0, zt], [x + pk / 2, yo, zt], a_t, maxlen=seg, rloss=t_loss, tag="top")
            m.wire([x + pk / 2, yo, zt], [x + pk / 2, yo, zb], a_via, nseg=1, rloss=via_loss, tag="via")
            m.wire([x + pk / 2, yo, zb], [x + pk, y1, zb], a_t, maxlen=seg, rloss=t_loss, tag="bot")
            if k < len(pitches) - 1 or p["open_end"] == "via":
                m.wire([x + pk, y1, zb], [x + pk, y1, zt], a_via, nseg=1, rloss=via_loss, tag="via")
            x, y0 = x + pk, y1
            inner.append((x, y1))
    yg = yi + p["gap"] * MM
    for k, bar, gap in p["fins"]:
        xk, yk = inner[k]
        yb = yg - (gap + 0.5) * MM
        a_bar = 1.0 * MM / 4
        m.wire([xk, yk, zt], [xk, yb, zt], a_tr, maxlen=seg, rloss=tr_loss, tag="fin")
        for s in (-1, 1):
            m.wire([xk, yb, zt], [xk + s * bar / 2 * MM, yb, zt], a_bar, maxlen=seg, rloss=tr_loss, tag="fin")
    for k in range(N if not p["branches"] else 0):
        if straight:
            # feed via on the outer row, bottom slanted to the next inner via, top straight back out
            m.wire([x, yo, zt], [x, yo, zb], a_via, nseg=1, rloss=via_loss, tag="via")
            m.wire([x, yo, zb], [x - pitch, yi, zb], a_tr, maxlen=seg, rloss=tr_loss, tag="bot")
            m.wire([x - pitch, yi, zb], [x - pitch, yi, zt], a_via, nseg=1, rloss=via_loss, tag="via")
            m.wire([x - pitch, yi, zt], [x - pitch, yo, zt], a_tr, maxlen=seg, rloss=tr_loss, tag="top")
            if k == N - 1 and p["open_end"] == "via":
                m.wire([x - pitch, yo, zt], [x - pitch, yo, zb], a_via, nseg=1, rloss=via_loss, tag="via")
            x -= pitch
            continue
        m.wire([x, yi, zt], [x - pitch / 2, yo, zt], a_tr, maxlen=seg, rloss=tr_loss, tag="top")
        m.wire([x - pitch / 2, yo, zt], [x - pitch / 2, yo, zb], a_via, nseg=1, rloss=via_loss, tag="via")
        m.wire([x - pitch / 2, yo, zb], [x - pitch, yi, zb], a_tr, maxlen=seg, rloss=tr_loss, tag="bot")
        if k < N - 1 or p["open_end"] == "via":
            m.wire([x - pitch, yi, zb], [x - pitch, yi, zt], a_via, nseg=1, rloss=via_loss, tag="via")
        x -= pitch
    # ground grid on the top layer
    yg = yi + p["gap"] * MM
    gw, gh = p["gnd_w"] * MM, p["gnd_h"] * MM
    nx = max(1, int(round(gw / (p["grid"] * MM))))
    ny = max(1, int(round(gh / (p["grid"] * MM))))
    xs = np.linspace(0, gw, nx + 1)
    ys = np.linspace(yg, yg + gh, ny + 1)
    # the feed x must be a grid node: snap the nearest grid column to it
    j = int(np.argmin(np.abs(xs - xe)))
    xs[j] = xe
    if p["shunt"]:
        # and the loop's end
        xl = xe + p["shunt"][0] * MM
        k = min((i for i in range(len(xs)) if i != j), key=lambda i: abs(xs[i] - xl))
        xs[k] = xl
    for yv in ys:
        for i in range(nx):
            m.wire([xs[i], yv, zt], [xs[i + 1], yv, zt], a_g, nseg=1, rloss=g_loss, tag="gnd")
    for xv in xs:
        for i in range(ny):
            m.wire([xv, ys[i], zt], [xv, ys[i + 1], zt], a_g, nseg=1, rloss=g_loss, tag="gnd")
    # feed wire from the first via (outer row for "straight"), source at the ground end
    wf = 1.0 * MM if p["taper"] else w
    f_loss = (lambda f: 1.5 * rs(f) / (2 * wf)) if p["loss"] else 0.0
    ys = yg - p["shunt"][1] * MM if p["shunt"] else None
    fe = m.wire([xe, yo if straight else yf, zt], [xe, ys or yg, zt], wf / 4, maxlen=seg, rloss=f_loss, tag="feed")
    if p["shunt"]:
        fe = m.wire([xe, ys, zt], [xe, yg, zt], wf / 4, maxlen=seg, rloss=f_loss, tag="feed")
        ws = 0.3 * MM
        s_loss = (lambda f: 1.5 * rs(f) / (2 * ws)) if p["loss"] else 0.0
        m.wire([xe, ys, zt], [xl, ys, zt], ws / 4, maxlen=seg, rloss=s_loss, tag="shunt")
        m.wire([xl, ys, zt], [xl, yg, zt], ws / 4, maxlen=seg, rloss=s_loss, tag="shunt")
    m.build()
    # basis across the last feed segment and the ground: the node at yg
    feed = m.basis_feed = _feed_basis(m, [xe, yg, zt], fe[-2])
    return m, feed, p


def _feed_basis(m, node_pt, prev_node):
    """Feed vector for a delta gap on the feed wire's last segment, at the ground node."""
    n = m.node(node_pt)
    q = [q for q, (i, j) in enumerate(m.segs) if {i, j} == {n, prev_node}][0]
    sh = 1 if m.segs[q][1] == n else 0
    e = m.Pm[2 * q + sh, :].copy()
    e[m.bnode != n] = 0
    assert np.any(e), "no feed basis"
    return e


def sweep(freqs, slab=True, tissue_mm=None, **kw):
    m, feed, p = build(**kw)
    h = p["h"] * MM
    out = []
    for f in freqs:
        t = (tissue_eps(f), -h / 2 - tissue_mm * MM) if tissue_mm is not None else None
        r = mom.solve(m, f, slab=(FR4, h) if slab else None, tissue=t, feed=feed)
        out.append((f, r["Zin"], r["eta"]))
    return out


def resonance(freqs, Z):
    """Frequencies where X crosses zero going up (series resonances)."""
    X = np.imag(Z)
    res = []
    for i in range(len(freqs) - 1):
        if X[i] < 0 <= X[i + 1]:
            res.append(freqs[i] - X[i] * (freqs[i + 1] - freqs[i]) / (X[i + 1] - X[i]))
    return res
