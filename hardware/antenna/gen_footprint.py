"""Writes a helix footprint for EasyEDA Std (a PCB document holding the footprint and the
copper-pour cutouts) and KiCad (.kicad_mod), plus a PNG preview.

    python3 gen_footprint.py                   the 16-turn helix, LightInk_Helix_32x6
    python3 gen_footprint.py <name> [title]    a helix named as in dualmode.parse()

The helix goes left (-x) from the feed, the outer via row towards the board edge (-y),
the ground below (+y).
16-turn helix: origin = pad 1 = the feed via (inner row, right end); the match sits at
the ground edge.
Named helix: origin = pad 1 = the feed at the ground edge, where the 50 ohm trace from
the module arrives; the copper loop ends in pad 2 (GND), a net tie with pad 1. With a part
(_L<turn>): its 0603 land in that turn's top trace (pads 1 = ANT and 3 = ANT_TIP, the helix
past it), and with no loop a land for the shunt inductor right of the feed, across the
ground edge (pads 1 and 2 = GND).
"""
import json
import sys
import uuid
import numpy as np
from study import geometry as sim_geometry

TURNS = 16
_g = sim_geometry(TURNS)          # the simulated geometry, so footprint and model match
P = dict(turns=TURNS, length=_g["length"], width=_g["width"], trace=_g["trace"],
         drill=_g["via_drill"], via_pad=0.6, gap=_g["gap"], feed_pad=0.8)
LOOP_W, FEED_PAD = 0.3, 1.0       # fdtd.py: shunt loop trace; pad 1 of a named helix
LAND_GAP, LAND = 0.7, 0.7         # Murata LQW18A land: 0.7 mm between 0.7 x 0.7 mm pads


def uniform(p=P):
    n, pitch, W = p["turns"], p["length"] / p["turns"], p["width"]
    segs, vias = [], []
    x = 0.0
    for k in range(n):
        segs.append(((x, 0.0), (x - pitch / 2, -W), "top", p["trace"], "ANT"))
        vias.append((x - pitch / 2, -W, "ANT"))
        segs.append(((x - pitch / 2, -W), (x - pitch, 0.0), "bot", p["trace"], "ANT"))
        vias.append((x - pitch, 0.0, "ANT"))
        x -= pitch
    r = p["via_pad"] / 2
    keep = (-p["length"] - r - 0.3, -W - r - 0.3, r + 0.3, p["gap"])
    fp = p["feed_pad"]
    return dict(name="LightInk_Helix_32x6", segs=segs, vias=vias, via_pad=p["via_pad"], drill=p["drill"],
                pads=[("1", 0.0, 0.0, fp, fp, "ANT")], keep=keep, silk_y=keep[1] + W + p["via_pad"] + 0.6,
                descr=f"PCB helix 433/868 MHz, {n} turns, {p['length']:.1f} x {W:.1f} mm, 0.6 mm FR4. "
                      f"Keep ground {p['gap']:.1f} mm below the inner via row. See hardware/antenna",
                title=f"{n} turns, pitch {pitch:.3f} mm, trace {p['trace']} mm, via {p['drill']}/{p['via_pad']} mm",
                feed="feed (pad 1) -> pi match at the ground edge", tie=False)


def named(name, title=None, drill=0.2):
    """The helix as fdtd.py builds it: same turns, trace widths, via pads, feed and loop."""
    import dualmode
    g = dualmode.parse(name)
    t = g["branches"][0][1]                   # [(pitch, inner row)] from the feed
    W, w0 = g["width"], t[0][1]
    gnd = W + g["gap"]
    pmin = min(q for q, _ in t)
    cap = min(1.0, 0.6 * pmin)

    def Y(y):                                 # fdtd y (outer row 0) -> footprint y
        return y - gnd + FEED_PAD / 2

    segs, vias, inner, land = [], [], [], []
    x, y0, net = 0.0, None, "ANT"
    for k, (q, y1) in enumerate(t):
        y0 = y1 if y0 is None else y0
        wt = min(1.0, q / 2) if g["taper"] else g["trace"]
        if g["part"] == k + 1:            # the part, along y in the middle of the top trace
            ym = y0 / 2
            xm = x - q / 4
            y3, y4 = ym + (LAND_GAP + LAND) / 2, ym - (LAND_GAP + LAND) / 2
            segs.append(((x, Y(y0)), (xm, Y(y3)), "top", wt, net))
            land = [("4", xm, Y(y3), LAND, LAND, net)]
            net = "ANT_TIP"
            land.append(("3", xm, Y(y4), LAND, LAND, net))
            segs.append(((xm, Y(y4)), (x - q / 2, Y(0.0)), "top", wt, net))
        else:
            segs.append(((x, Y(y0)), (x - q / 2, Y(0.0)), "top", wt, net))
        segs.append(((x - q / 2, Y(0.0)), (x - q, Y(y1)), "bot", wt, net))
        vias += [(x - q / 2, Y(0.0), net), (x - q, Y(y1), net)]
        x, y0 = x - q, y1
        inner.append((x, y1))
    wf = 1.0 if g["taper"] else g["trace"]
    segs.append(((0.0, Y(w0)), (0.0, 0.0), "top", wf, "ANT"))
    for k, bar, gap in g["fins"]:
        xk, yk = inner[k]
        yb = gnd - gap - 0.5
        segs.append(((xk, Y(yk)), (xk, Y(yb)), "top", 0.4, "ANT"))
        segs.append(((xk - bar / 2 + 0.5, Y(yb)), (xk + bar / 2 - 0.5, Y(yb)), "top", 1.0, "ANT"))
    pads = [("1", 0.0, 0.0, FEED_PAD, FEED_PAD, "ANT")] + land
    xr = FEED_PAD / 2
    if g["shunt"]:
        dx, dy = g["shunt"]
        segs.append(((0.0, Y(gnd - dy)), (dx, Y(gnd - dy)), "top", LOOP_W, "ANT"))
        segs.append(((dx, Y(gnd - dy)), (dx, Y(gnd)), "top", LOOP_W, "ANT"))
        pads.append(("2", dx, Y(gnd) + 0.3, LOOP_W, 0.6, "GND"))      # half in the ground pour
        xr = max(xr, dx + LOOP_W / 2)
    elif land:                                # the shunt part, along y across the ground edge
        xs = FEED_PAD / 2 + 0.3 + LAND / 2
        yg2 = Y(gnd) + 0.3 + LAND / 2         # the ground pad 0.3 mm inside the pour
        ya = yg2 - LAND_GAP - LAND
        pads += [("5", xs, ya, LAND, LAND, "ANT"), ("2", xs, yg2, LAND, LAND, "GND")]
        segs.append(((0.0, 0.0), (xs, ya), "top", 0.4, "ANT"))
        xr = max(xr, xs + LAND / 2)
    r = cap / 2
    keep = (x - r - 0.3, Y(0.0) - r - 0.3, xr + 0.3, Y(gnd))
    ymax = max(y for _, y in t)
    length = sum(q for q, _ in t)
    part = ("0603 inductors: in the helix (pads 4-3), shunt at the feed (pads 5-2)" if land and not g["shunt"]
            else "an 0603 inductor in the helix (pads 4-3)" if land else "no match parts") + f" ({name})"
    return dict(name=f"LightInk_{title or name}", segs=segs, vias=vias, via_pad=cap, drill=drill, pads=pads,
                keep=keep, silk_y=Y(ymax) + r + 0.3,
                descr=f"PCB helix 433+868 MHz, {part}, {length:.1f} x {ymax:.1f} mm, 0.6 mm FR4. "
                      f"Pad 1: 50 ohm from the SX1262, pad 2: ground pour{', pad 3: ANT_TIP, pads 4/5: the inductors ANT side (joined to 1)' if land else ''}. "
                      f"See hardware/antenna",
                title=f"{name}: {len(t)} turns, via {drill}/{cap:.2f} mm",
                feed="pad 1: 50 ohm trace from the module" + (", shunt inductor on its right" if land and not g["shunt"]
                                                              else ", no parts" if not land else ""),
                tie=bool(g["shunt"]))


# ---------------------------------------------------------------- KiCad
def kicad(G):
    o = [f'(footprint "{G["name"]}" (version 20221018) (generator lightink_gen) (layer "F.Cu")',
         f'  (descr "{G["descr"]}")',
         '  (attr smd)']
    ties = (["1,2"] if G["tie"] else []) + ([",".join(["1"] + [p[0] for p in G["pads"] if p[0] in "45"])]
                                             if any(p[0] in "45" for p in G["pads"]) else [])
    if ties:
        o.append('  (net_tie_pad_groups ' + " ".join(f'"{t}"' for t in ties) + ')')
    x0, y0, x1, y1 = G["keep"]
    o += [f'  (fp_text reference "ANT1" (at {x0 / 2:.3f} {y0 - 1.2:.3f}) (layer "F.SilkS") '
          '(effects (font (size 0.8 0.8) (thickness 0.12))))',
          f'  (fp_text value "{G["name"]}" (at {x0 / 2:.3f} {y1 + 1:.3f}) (layer "F.Fab") '
          '(effects (font (size 0.8 0.8) (thickness 0.12))))']
    lay = {"top": "F.Cu", "bot": "B.Cu"}
    for a, b, l, w, _ in sorted(G["segs"], key=lambda s: s[2] != "top"):
        o.append(f'  (fp_line (start {a[0]:.4f} {a[1]:.4f}) (end {b[0]:.4f} {b[1]:.4f}) '
                 f'(stroke (width {w}) (type solid)) (layer "{lay[l]}"))')
    vp = G["via_pad"]
    num = {"ANT": "1", "ANT_TIP": "3"}
    for x, y, net in G["vias"]:
        o.append(f'  (pad "{num[net]}" thru_hole circle (at {x:.4f} {y:.4f}) (size {vp:g} {vp:g}) '
                 f'(drill {G["drill"]}) (layers "*.Cu") (remove_unused_layers no))')
    for n, x, y, w, h, _ in G["pads"]:
        o.append(f'  (pad "{n}" smd rect (at {x:g} {y:g}) (size {w:g} {h:g}) (layers "F.Cu" "F.Mask"))')
    pts = f"(xy {x0:.3f} {y0:.3f}) (xy {x1:.3f} {y0:.3f}) (xy {x1:.3f} {y1:.3f}) (xy {x0:.3f} {y1:.3f})"
    o.append('  (fp_rect (start {:.3f} {:.3f}) (end {:.3f} {:.3f}) (stroke (width 0.12) (type solid)) '
             '(fill none) (layer "F.SilkS"))'.format(x0, y0, x1, G["silk_y"]))
    o.append('  (fp_rect (start {:.3f} {:.3f}) (end {:.3f} {:.3f}) (stroke (width 0.05) (type solid)) '
             '(fill none) (layer "F.CrtYd"))'.format(x0, y0, x1, y1))
    o.append('  (zone (net 0) (net_name "") (layers "F&B.Cu") (hatch edge 0.5) (connect_pads (clearance 0)) '
             '(min_thickness 0.25) (keepout (tracks allowed) (vias allowed) (pads allowed) '
             '(copperpour not_allowed) (footprints allowed)) (fill (thermal_gap 0.5) '
             f'(thermal_bridge_width 0.5)) (polygon (pts {pts})))')
    o.append(")")
    return "\n".join(o) + "\n"


# ---------------------------------------------------------------- EasyEDA Std
U = 1 / 0.254          # EasyEDA unit = 10 mil
OX, OY = 4000.0, 3000.0


def e(v):
    return f"{v:.4f}".rstrip("0").rstrip(".")


def ex(x):
    return e(OX + x * U)


def ey(y):
    return e(OY + y * U)


def gid(c=[0]):
    c[0] += 1
    return f"gge_ant{c[0]}"


def easyeda(G):
    parts = []
    lay = {"top": 1, "bot": 2}
    for a, b, l, w, net in sorted(G["segs"], key=lambda s: s[2] != "top"):
        parts.append(f"TRACK~{e(w * U)}~{lay[l]}~{net}~{ex(a[0])} {ey(a[1])} {ex(b[0])} {ey(b[1])}~{gid()}~0")
    for x, y, net in G["vias"]:
        parts.append(f"VIA~{ex(x)}~{ey(y)}~{e(G['via_pad'] * U)}~{net}~{e(G['drill'] / 2 * U)}~{gid()}~0")
    for n, x, y, w, h, pn in G["pads"]:
        c = [(x - w / 2, y - h / 2), (x + w / 2, y - h / 2), (x + w / 2, y + h / 2), (x - w / 2, y + h / 2)]
        parts.append(f"PAD~RECT~{ex(x)}~{ey(y)}~{e(w * U)}~{e(h * U)}~1~{pn}~{n}~0~"
                     + " ".join(f"{ex(a)} {ey(b)}" for a, b in c) + f"~0~{gid()}~0~~Y~0~0~0.2~{ex(x)},{ey(y)}")
    x0, y0, x1, y1 = G["keep"]
    ys = G["silk_y"]
    parts.append(f"TRACK~0.6~3~~{ex(x0)} {ey(y0)} {ex(x1)} {ey(y0)} {ex(x1)} {ey(ys)} {ex(x0)} {ey(ys)} "
                 f"{ex(x0)} {ey(y0)}~{gid()}~0")
    parts.append(f"TEXT~P~{ex(x0 / 2)}~{ey(y0 - 1.2)}~0.6~0~0~3~~4.5~ANT1~~~{gid()}~~0~")
    parts.append(f"TEXT~N~{ex(x0 / 2)}~{ey(y1 + 1)}~0.6~0~0~3~~4.5~{G['name']}~~none~{gid()}~~0~")
    head = (f"LIB~{ex(0)}~{ey(0)}~package`{G['name']}`Contributor`LightInk`link``spicePre`ANT`"
            f"spiceSymbolName`{G['name']}`~0~~{gid()}~1~{uuid.uuid4().hex}~0~0~~yes~~")
    lib = "#@$".join([head] + parts)
    path = f"M {ex(x0)} {ey(y0)} L {ex(x1)} {ey(y0)} L {ex(x1)} {ey(y1)} L {ex(x0)} {ey(y1)} Z"
    shapes = [lib] + [f"SOLIDREGION~{lay}~~{path}~cutout~{gid()}~~~~0" for lay in (1, 2)]
    doc = {
        "head": {"docType": "3", "editorVersion": "6.5.57", "newgId": True, "c_para": [],
                 "x": e(OX), "y": e(OY), "hasIdFlag": True, "importFlag": 0, "transformList": ""},
        "canvas": f"CA~1000~1000~#000000~yes~#FFFFFF~10~1000~1000~line~0.5~mm~1~45~visible~0.5~{e(OX)}~{e(OY)}~1~yes",
        "shape": shapes,
        "layers": ["1~TopLayer~#FF0000~true~true~true~", "2~BottomLayer~#0000FF~true~false~true~",
                   "3~TopSilkLayer~#FFCC00~true~false~true~", "4~BottomSilkLayer~#66CC33~true~false~true~",
                   "5~TopPasteMaskLayer~#808080~true~false~true~", "6~BottomPasteMaskLayer~#800000~true~false~true~",
                   "7~TopSolderMaskLayer~#800080~true~false~true~0.3", "8~BottomSolderMaskLayer~#AA00FF~true~false~true~0.3",
                   "9~Ratlines~#6464FF~true~false~true~", "10~BoardOutLine~#FF00FF~true~false~true~",
                   "11~Multi-Layer~#C0C0C0~true~false~true~", "12~Document~#FFFFFF~true~false~true~",
                   "13~TopAssembly~#33CC99~false~false~false~", "14~BottomAssembly~#5555FF~false~false~false~",
                   "15~Mechanical~#F022F0~false~false~false~", "19~3DModel~#66CCFF~false~false~false~",
                   "Hole~Hole~#222222~false~false~true~", "DRCError~DRCError~#FAD609~false~false~true~"],
        "objects": ["All~true~false", "Component~true~true", "Prefix~true~true"],
        "BBox": {"x": float(ex(x0)) - 10, "y": float(ey(y0)) - 10,
                 "width": (x1 - x0) * U + 20, "height": (y1 - y0) * U + 20},
        "preference": {"hideFootprints": "", "hideNets": ""},
        "DRCRULE": {"Default": {"trackWidth": 0.9843, "clearance": 0.5984, "viaHoleDiameter": 2.4016,
                                "viaHoleD": 1.2008}, "isRealtime": True, "isDrcOnRoutingOrPlaceVia": False,
                    "checkObjectToCopperarea": True, "showDRCRangeLine": True},
        "netColors": {},
    }
    return json.dumps(doc, indent=1)


def preview(fname, G):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(figsize=(10, 4.2))
    x0, y0, x1, y1 = G["keep"]
    ax.add_patch(plt.Rectangle((x0, y0), x1 - x0, y1 - y0, fc="#f3f3f3", ec="#999", ls="--", lw=0.8))
    ax.add_patch(plt.Rectangle((x0 - 1, y1), x1 - x0 + 2, 3, fc="#c9d9c9", ec="none"))
    ax.text(x0 + 0.5, y1 + 1.5, "ground pour", fontsize=8, va="center", color="#355")
    col = {"top": ("#d03030", 0.8), "bot": ("#3060d0", 0.7)}
    for a, b, l, w, _ in sorted(G["segs"], key=lambda s: s[2] == "top"):
        ax.plot([a[0], b[0]], [a[1], b[1]], color=col[l][0], lw=w * 4.2, solid_capstyle="round", alpha=col[l][1])
    for x, y, _ in G["vias"]:
        ax.add_patch(plt.Circle((x, y), G["via_pad"] / 2, fc="#c0a040", ec="k", lw=0.3))
        ax.add_patch(plt.Circle((x, y), G["drill"] / 2, fc="w", ec="none"))
    for n, x, y, w, h, _ in G["pads"]:
        ax.add_patch(plt.Rectangle((x - w / 2, y - h / 2), w, h, fc="#d03030"))
    if not G["tie"]:
        ax.plot([0, 0], [0, y1], color="#d03030", lw=2)
    ax.annotate(G["feed"], (0, y1 - 0.3), (x0 / 2, y1 - (3.0 if G["tie"] else 1.6)), fontsize=8,
                arrowprops=dict(arrowstyle="->", lw=0.6))
    ax.set_aspect("equal")
    ax.invert_yaxis()
    ax.set_xlabel("mm (red = top layer, blue = bottom layer)")
    ax.set_title(f"{G['name']}: {G['title']}", fontsize=9)
    fig.tight_layout()
    fig.savefig(fname, dpi=130)


if __name__ == "__main__":
    G = named(*sys.argv[1:3]) if len(sys.argv) > 1 else uniform()
    open(f"{G['name']}.kicad_mod", "w").write(kicad(G))
    open(f"{G['name']}_easyeda.json", "w").write(easyeda(G))
    preview(f"{G['name']}.png", G)
    print("written", G["name"])
