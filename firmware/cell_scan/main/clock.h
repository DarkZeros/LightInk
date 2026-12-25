#pragma once
#include <stdint.h>

/* The error of the 40 MHz crystal, which the radio is tuned with, against the watch's 32 kHz clock (the RTC's CLKOUT),
 * whose true rate the watch has learnt from its NTP and GPS syncs. In ppb, positive: the crystal runs fast.
 * 0, or -1: no 32 kHz, or the watch has not calibrated it yet. Prints what it finds. */
int clock_xtal_ppb(int32_t *ppb);
