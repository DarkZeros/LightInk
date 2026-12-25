/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* The two FFTs of NoModem's dft_pruned.c, which uses the S3's vector unit, in C: 1024 points, radix 4, forward
 * (e^-j), in place, natural order in and out. Not reentrant. */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#else
#define IRAM_ATTR
#endif

enum { points = 1024 };

void fft1024_fwd(float *d);
void fft1024_fwd_sc16(int16_t *d);

static float twiddle[2 * 3 * points / 4];	/* e^{-j 2 pi k / 1024} */
static uint16_t reversed[points];		/* Base 4 digits in reverse */

static void tables(void)
{
	for (int k = 0; k < 3 * points / 4; k++) {
		const float a = 6.28318530718f * (float)k / points;
		twiddle[2 * k] = cosf(a);
		twiddle[2 * k + 1] = -sinf(a);
	}
	for (int i = 0; i < points; i++)
		reversed[i] = (uint16_t)((i & 3) << 8 | (i & 12) << 4 | (i & 48) | (i & 192) >> 4 | i >> 8);
}

static inline void turn(float *d, float re, float im, const float *w)
{
	d[0] = re * w[0] - im * w[1];
	d[1] = re * w[1] + im * w[0];
}

IRAM_ATTR void fft1024_fwd(float *d)
{
	if (reversed[1] == 0) tables();
	for (int quarter = points / 4, step = 1; quarter; quarter /= 4, step *= 4) {
		for (int k = 0; k < quarter; k++) {
			const float *w1 = twiddle + 2 * k * step, *w2 = twiddle + 4 * k * step, *w3 = twiddle + 6 * k * step;
			for (int i = k; i < points; i += 4 * quarter) {
				float *a = d + 2 * i, *b = a + 2 * quarter, *c = b + 2 * quarter, *e = c + 2 * quarter;
				const float sr = a[0] + c[0], si = a[1] + c[1], tr = a[0] - c[0], ti = a[1] - c[1];
				const float ur = b[0] + e[0], ui = b[1] + e[1], vr = b[0] - e[0], vi = b[1] - e[1];
				a[0] = sr + ur;
				a[1] = si + ui;
				turn(b, tr + vi, ti - vr, w1);
				turn(c, sr - ur, si - ui, w2);
				turn(e, tr - vi, ti + vr, w3);
			}
		}
	}
	for (int i = 0; i < points; i++) {
		const int j = reversed[i];
		if (i >= j) continue;
		const float re = d[2 * i], im = d[2 * i + 1];
		d[2 * i] = d[2 * j], d[2 * i + 1] = d[2 * j + 1];
		d[2 * j] = re, d[2 * j + 1] = im;
	}
}

/* Out: the DFT / 1024, which always fits. The S3's kernel gets there by halving at each stage */
void fft1024_fwd_sc16(int16_t *d)
{
	static float work[2 * points];
	for (int i = 0; i < 2 * points; i++) work[i] = d[i];
	fft1024_fwd(work);
	for (int i = 0; i < 2 * points; i++) d[i] = (int16_t)lrintf(work[i] * (1.0f / points));
}
