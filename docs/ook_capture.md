# Capturing 433 MHz OOK remotes

*Radio > Capture* listens for a remote, finds its bit rate, decodes it, and can replay it.

> Tested with simulated signals only (`firmware/tests/ook_test.cpp`), not yet on a watch.

## How it works

The SX1262 has no OOK demodulator. In FSK reception it does report the instantaneous power in
the channel (`GetRssiInst`, in 0.5 dB steps), and reading it over and over gives the envelope of
the signal, which is all an OOK telegram is. Semtech's own spectral scan samples the same value
every 8 µs.

1. `Radio::capture()` (`main/radio.cpp`) receives with a 234 kHz filter and reads the RSSI in a
   tight loop. An SPI read takes 24 bits at 10 MHz plus overhead: ~10 µs is expected, the log
   prints the real figure. The decoder copes with 40 µs for a 350 µs remote.
2. `Ook::Slicer` (`main/ook.cpp`) tracks the noise floor and the peak, and turns the samples into
   on/off lengths. A burst ends after 50 ms of silence.
3. `Ook::analyze()` finds the unit of time all the lengths are multiples of (or checks the known
   one ±15 %), corrects on and off pulses that look longer or shorter than sent, splits the
   frames at pauses over 5.5 units, and keeps the frame received most times.
4. `Ook::decode()` reads the bits: PWM (PT2262, EV1527, ...), PPM, Manchester, or the raw cells.

The replay sends the received cells through `Signal::BasicOOK`, whatever the coding is. The last
capture stays in RTC memory and in flash. The serial log has the line to paste in `secrets.cpp`.
A capture that matches an entry of `kSignals` shows its name, so a remote that is already there
is the first thing to test with.

Limits:

- Rolling codes (KeeLoq: most car keys and newer gates) are received but a replay opens nothing.
- A header followed by a pause over 5.5 units is taken as a frame of its own and isn't replayed.
- Frames of up to 512 units, 80 µs per unit and slower. FSK remotes aren't decoded.
- The signal has to be ~14 dB over the noise.

While it listens the CPU never sleeps, for 30 s at most. BACK cancels.

## Why not the ESP32's own radio

[ESP-SDR](https://github.com/ESPARGOS/esp-sdr) and [eSpDR](https://github.com/h0m3us3r/eSpDR) read
raw I/Q samples from the Wi-Fi receiver, the original ESP32 included. For 433 MHz:

- **Directly: no.** The PLL locks near 2.4 GHz, down to ~1.85 GHz with another divider. A mixer
  also answers to harmonics of its oscillator, but those are above it, never below. The antenna
  and its matching are for 2.4 GHz as well.
- **Through the remote's harmonics: maybe, very close.** The 5th (2169.6 MHz) and the 6th
  (2603.5 MHz) of 433.92 MHz are in that range. The EU allows a remote up to −30 dBm of them. At
  that limit, 1 m away (39 dB of path loss) about −69 dBm would arrive, over a noise of about
  −94 dBm in 20 MHz. Real remotes should be well under the limit, so think of centimetres to
  tens of centimetres. These are estimates, nobody seems to have published a measurement.
- **The memory is short.** 16 380 samples at the lowest rate, 16 MS/s, are 1 ms. A 24 bit
  telegram takes ~35 ms, so it would need a short capture every ~50 µs, only for its power.
  Whether the capture can restart that fast is unknown.

The SX1262 is made for this band, is already on the board with a 433 MHz antenna, and draws ~5 mA
in reception instead of the ~100 mA of the Wi-Fi radio. The harmonic is only interesting for the
boards without it (v1, v2). `ook.cpp` takes any level over time, so it would work with it too.
