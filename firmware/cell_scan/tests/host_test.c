/* SPDX-License-Identifier: GPL-3.0-or-later */
/* On the PC: the FFTs against a plain DFT, the PLL request against the frequency asked for. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "pll.h"

void fft1024_fwd(float *d);
void fft1024_fwd_sc16(int16_t *d);

static double fft_error(void)
{
	enum { n = 1024 };
	static float x[2 * n];
	static int16_t s[2 * n];
	static double want[2 * n];
	for (int i = 0; i < 2 * n; i++) x[i] = s[i] = (int16_t)(rand() % 32000 - 16000);
	for (int k = 0; k < n; k++)
		for (int i = 0; i < n; i++) {
			const double a = -2.0 * M_PI * (k * i % n) / n;
			want[2 * k] += x[2 * i] * cos(a) - x[2 * i + 1] * sin(a);
			want[2 * k + 1] += x[2 * i] * sin(a) + x[2 * i + 1] * cos(a);
		}
	fft1024_fwd(x);
	fft1024_fwd_sc16(s);
	double worst = 0.0;	/* In steps of the 16-bit one */
	for (int i = 0; i < 2 * n; i++) {
		worst = fmax(worst, fabs(x[i] - want[i]) / 1024.0 * 100.0); /* The float one: 100 times better */
		worst = fmax(worst, fabs(s[i] - want[i] / 1024.0));
	}
	return worst;
}

int main(void)
{
	const double fft = fft_error();
	int worst = 0, over = 0;
	for (int khz = 1840000; khz <= 2690000; khz += 700)
		for (int ppb = -25000; ppb <= 25000; ppb += 12500) {
			const int mhz = (khz + 500) / 1000;
			const struct pll_request r = pll_plan(mhz, khz - mhz * 1000, ppb);
			/* What the PLL then makes of a crystal that is ppb fast, after the divider */
			const double pll = (32.0 + pll_word(r.mhz, r.offset) / 65536.0) * 30e6 * (1.0 + ppb * 1e-9);
			const double error = pll * (mhz < (int)LO_DIVIDED_BELOW_MHZ ? 5.0 / 6.0 : 1.0) - khz * 1e3;
			if (fabs(error) > worst) worst = (int)fabs(error);
			over += abs(r.offset) > 1025;
		}
	printf("fft: worst error %.3f steps\npll: worst error %d Hz\n", fft, worst);
	return fft > 0.6 || worst > 800 || over;
}
