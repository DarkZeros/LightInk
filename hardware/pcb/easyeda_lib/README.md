# EasyEDA wire pads

Wire pads for EasyEDA Standard: a plated 0.61 mm hole with the pad on the top
only. The bottom keeps just a 0.9 mm ring around the hole (0.145 mm, JLC's
minimum is 0.13 mm), so the back stays free for traces and the display.

| File | Content |
|---|---|
| `WIREPAD_OVAL_0.9x1.8_H0.6.json` | Footprint, 0.9 x 1.8 mm top pad. Same outline, origin and silk as `1PINHOLE`, so it swaps in without moving the pad. |
| `WIREPAD_ROUND_1.5_H0.6.json` | Footprint, 1.5 mm round top pad, same pad position. |
| `WIREPAD_symbol.json` | One-pin symbol, prefix `P?`, footprint `WIREPAD_OVAL_0.9x1.8_H0.6`, no supplier part. |

The top pads have no paste opening (paste expansion -100 mm), so a JLC
stencil leaves the hole open.

## Import

1. *File > Open > EasyEDA...*, pick a footprint `.json`, then *File > Save*:
   it goes to *Library > Footprint > Personal*. Do it for both footprints and
   keep their names, the symbol refers to the oval one by name.
2. Open `WIREPAD_symbol.json` the same way. If the *Package* field in the
   right panel is not found, click it and pick `WIREPAD_OVAL_0.9x1.8_H0.6` in
   the Footprint Manager. Save.
3. Place it from *Library (Shift+F) > Personal > WIREPAD*. Change *Package* on
   a part to use the round pad.

The existing `1PINHOLE` parts (`+BAT`, `PGPSRX`, `PGPSTX`, ...) can keep their
symbol: set their *Package* to `WIREPAD_OVAL_0.9x1.8_H0.6` and run *Design >
Update PCB*. They still carry the vibration motor's supplier part (C2759984),
clear it or the JLC BOM lists a motor for every pad.
