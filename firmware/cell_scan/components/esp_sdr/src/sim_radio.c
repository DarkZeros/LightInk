/* SPDX-License-Identifier: GPL-3.0-or-later */
/* For the emulator, instead of radio.c: one cell at 2140 MHz, 20 ms recorded at 16 MS/s (tests/) and repeated for ever,
 * and noise. The crystal is SIM_PPB fast, in the frequency only: the captures' timing is exact. */
#include <errno.h>
#include <math.h>
#include <string.h>

#include <esp_sdr/esp_sdr_rx.h>

#include "radio.h"
#include "sdr_os.h"

enum { cell_khz = 2140000, sim_ppb = 4000, frames2 = 320000, /* Samples in 20 ms */ cell_cycles = 15 };

extern const int8_t cell[] asm("_binary_cell_iq_start");
static double offset_hz;	/* Of the cell from the LO */

int radio_up(void) { return 0; }
int radio_gain_max(void) { return 60; }
void radio_set_gain(int index) {}
void radio_set_bandwidth(unsigned mhz) {}

bool radio_tune(uint32_t mhz, int32_t offset_khz, int32_t ppb)
{
	/* Asked for f with a correction of ppb, the LO gets to f * (1 + (sim_ppb - ppb) / 1e9) */
	const double f = mhz * 1e6 + offset_khz * 1e3;
	offset_hz = cell_khz * 1e3 - f * (1.0 + (sim_ppb - ppb) * 1e-9);
	return true;
}

int radio_capture(enum esp_sdr_rate rate, uint32_t count, uint64_t at_cycle, uint64_t *t0)
{
	static uint32_t seed = 1;
	while ((*t0 = sdr_cycles64()) < at_cycle) {
	}
	const bool heard = fabs(offset_hz) < 3e6;
	const uint32_t cycles = 240000000U / esp_sdr_rx_rate_hz(rate);
	uint32_t at = (uint32_t)(*t0 % (frames2 * cell_cycles));
	const float step = (float)(6.283185307 * offset_hz * cycles / 240e6), sr = cosf(step), si = sinf(step);
	float cr = 1.0f, ci = 0.0f;
	for (uint32_t n = 0; n < count; n++) {
		const uint32_t k = at / cell_cycles;
		at = (at + cycles) % (frames2 * cell_cycles);
		seed = seed * 1664525U + 1013904223U;
		float i = (float)(seed >> 26) - 31.5f, q = (float)(seed >> 20 & 63U) - 31.5f;
		if (heard) {
			const float x = cell[2 * k], y = cell[2 * k + 1], r = cr * sr - ci * si;
			i += x * cr - y * ci;
			q += x * ci + y * cr;
			ci = cr * si + ci * sr;
			cr = r;
		}
		capture_words[n] = (((uint32_t)(int32_t)lrintf(i) & 1023U) << 10) | ((uint32_t)(int32_t)lrintf(q) & 1023U);
	}
	return 0;
}
