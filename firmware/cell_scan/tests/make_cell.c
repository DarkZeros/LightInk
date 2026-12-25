/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* 20 ms of a 10 MHz cell for the emulator, as 8-bit I/Q at 16 MS/s: NoModem's tower code makes the subframes on the PC
 * (PCI 418, 2 ports, the test network 001-01). Nothing here is built for a chip. The two frames repeat, so they are SFN
 * 0 and 1 for ever. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "enb_beacon.h"
#include "enb_fill.h"
#include "enb_frame.h"
#include "esp_sdr/dl_decode.h"
#include "lte_phy_internal.h"

enum { in_n = 20 * ENB_SF_OUT, out_n = 320000, half = 40 };

static int16_t air[2 * in_n];
static float narrow[2 * out_n];

static int subframe(int sfn, int sf, float gain, float *peak, int16_t *out)
{
	static float gf[2 * ENB_FFT];
	static const struct enb_cell cell = {.pci = ENB_PCI, .peak = 300};
	if (sf != 0 && sf != 5) {
		struct enb_fill fill;
		return enb_fill_ctx(&fill, &cell, sf) ||
		       enb_build_window_cb(&cell, sf, 0, ENB_SF_OUT, enb_fill_provider, &fill, gain, peak, out);
	}
	static struct enb_dl1a sib1;
	if (sf == 5 && enb_beacon_sib1(&sib1, &cell) != 0) return -1;
	struct enb_beacon beacon = enb_beacon_ctx(&cell, sf, sf == 5 ? &sib1 : NULL, gf);
	beacon.sfn = sfn;
	return enb_build_window_cb(&cell, sf, 0, ENB_SF_OUT, enb_beacon_provider, &beacon, gain, peak, out);
}

int main(int argc, char **argv)
{
	if (pusch_arena_init() || esp_sdr_cell_regs_build(ENB_PCI, ENB_PHICH_RES, ENB_PHICH_EXT != 0)) return 1;
	float top = 0.0f;
	for (int k = 0; k < 40; k++) {	/* One gain for all of them, from the largest peak */
		float peak;
		if (k < 20 ? subframe(k / 10, k % 10, 0.0f, &peak, NULL) :
			     subframe((k - 20) / 10, k % 10, 8000.0f / top, NULL, air + 2 * ENB_SF_OUT * (k - 20))) return 1;
		if (k < 20 && peak > top) top = peak;
	}
	/* 40 to 16 MS/s, low pass 7 MHz, round the end */
	float max = 0.0f;
	for (int n = 0; n < out_n; n++) {
		const double at = n * 2.5;
		for (int i = (int)ceil(at) - half; i <= (int)at + half; i++) {
			const double t = at - i, x = 2.0 * M_PI * 7.0 / 40.0 * t, w = 0.5 + 0.5 * cos(M_PI * t / (half + 1));
			const float h = (float)(w * (t == 0.0 ? 1.0 : sin(x) / x));
			const int from = (i + in_n) % in_n;
			narrow[2 * n] += h * air[2 * from];
			narrow[2 * n + 1] += h * air[2 * from + 1];
		}
		max = fmaxf(max, fmaxf(fabsf(narrow[2 * n]), fabsf(narrow[2 * n + 1])));
	}
	FILE *f = argc == 2 ? fopen(argv[1], "wb") : NULL;
	if (!f) return 1;
	for (int n = 0; n < 2 * out_n; n++) fputc((int)lrintf(narrow[n] * 127.0f / max) & 255, f);
	return fclose(f);
}
