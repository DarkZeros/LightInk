# LTE cell scanner for the watch

[NoModem](https://github.com/jonathanmuller/NoModem)'s `cell_scan`, which finds LTE cells with nothing but the Wi-Fi
radio of an ESP32-S3, on the watch's original ESP32 (PICO-D4, board v4). It only receives.

It is a firmware of its own. The search needs 64 KB of fixed RAM for the captures and most of the rest, so it takes the
place of the watch's firmware until that is flashed again. The settings in the watch's `nvs` are kept: it reads the
clock's calibration there and adds one value of its own.

**Not run on a watch yet.** The search, the decoders and the console are tested in an emulator against a cell made on
the PC (`tests/run.sh`). The radio driver (`components/esp_sdr/src/radio.c`, `tuning.c`) has only been compiled.

## Use

```bash
git submodule update --init firmware/cell_scan/nomodem
cd firmware && . esp-idf/export.sh
cd cell_scan
idf.py -p PORT flash monitor        # 115200 baud
```

Other boards: `idf.py menuconfig`, *LightInk cell scanner*. To get the watch back: `idf.py -p PORT flash` in `firmware/`.

| Command | |
|---|---|
| `selftest` | The search on made-up cells, without the radio: 0 wrong, 0 phantoms |
| `level <MHz>` | The level at each gain: it has to rise with the gain, or nothing is received |
| `scan [band \| from to]` | The cells of a band (1, 2, 3 from 1840 MHz, 4, 7, 25, 30, 66, 70), of a range in MHz, or all |
| `diag <MHz>` | One frequency with every step printed |
| `lock <MHz> [PCI]` | A signal meter |
| `nr [band \| MHz]` | 5G cells |
| `xtal [clear]` | The crystal's error in use, and against the 32 kHz clock |
| `gain <n \| auto>`, `heap` | |

A band takes some minutes and about 100 mA. A key stops it. For a first test, `level 2140` and `scan 1`, `scan 3` and
`scan 7` in Europe; without a cell, the output of `diag` at the frequency of a cell that a phone shows.

## What it finds

Frequency, cell number (PCI), level, and with a readable MIB the width and the antenna ports. The operator, area and cell
identity only of **10 MHz** cells with 2 or 4 ports: for 15 and 20 MHz, which most cells in these bands are, NoModem
needs PSRAM and the S3's vector unit. The bands at 700, 800 and 900 MHz are out of the radio's reach, and TDD cells show
without details.

## The crystal

LTE cells are on a 100 kHz raster and the search takes offsets up to about 50 kHz, so the radio has to be right within
some ppm at 2 GHz. The radio's PLL runs from the 40 MHz crystal inside the PICO-D4 and can't take another clock. The
watch's external 32 kHz oscillator helps in another way: the watch knows its true rate from its NTP and GPS syncs, so
timing it with the 40 MHz crystal gives the crystal's error (`main/clock.c`). The scan then starts corrected and searches
a narrower range. Without it, it searches the full range. The first cell that is read measures the crystal better than
either, and that is stored.

## Parts

- `nomodem/`: NoModem, a submodule, unchanged. The scan, the cell search and the LTE decoders come from there.
- `components/esp_sdr`: the radio, with NoModem's interface. NoModem's driver is for the S3; this one follows the ESP32
  receiver of [ESP-SDR](https://github.com/ESPARGOS/esp-sdr) with a timed trigger. It calls private functions of
  Espressif's `libphy`, checked for ESP-IDF v6.1.1 only: **after an ESP-IDF update check them again**.
- `components/lte_phy`: NoModem's decoders, with the FFTs in C.
- `main`: the board, the crystal and the console.
- `tests/run.sh`: `host` (FFT, PLL arithmetic) and `sim` (the emulator).

NoModem is AGPL-3.0, so a built scanner is too. The watch's firmware has none of it.
