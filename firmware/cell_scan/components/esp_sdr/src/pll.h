#pragma once
#include <stdint.h>
#include <stdlib.h>

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The LO as plain arithmetic, tested on the PC (tests/pll_test.c). */

/* The PLL doesn't get down to these: it runs at 6/5 of the frequency and a divider takes 5/6 of it */
#define LO_DIVIDED_BELOW_MHZ 2210U

/* What the PHY asks of its PLL: the vendor call takes whole MHz and an offset in 1/1024 MHz */
struct pll_request {
	uint32_t mhz;
	int32_t offset;
	int32_t error_hz;	/* Left at the antenna */
};

/* The divider word of a request, 24 bits in steps of 30 MHz / 65536 = 458 Hz, truncated: libphy's ram_rfpll_set_freq()
 * for a 40 MHz crystal, with its rounding to single precision */
static inline uint32_t pll_word(uint32_t mhz, int32_t offset)
{
	const float n = (float)((double)(4U * (mhz * 1024U + (uint32_t)offset)) / 3.0) / 40960.0f;
	float rest = n - 32.0f;
	uint32_t word = 0;
	for (int i = 0; i < 3; i++) {
		const uint8_t byte = (uint8_t)(uint32_t)rest;
		word = word << 8 | byte;
		rest = (rest - (float)byte) * 256.0f;
	}
	return word;
}

static inline int64_t pll_word_hz(uint32_t word) { return ((int64_t)(32 * 65536 + word) * 234375 + 256) / 512; }

/* The request that puts the LO nearest to mhz + offset_khz when the crystal is ppb fast */
static inline struct pll_request pll_plan(uint32_t mhz, int32_t offset_khz, int32_t ppb)
{
	const int num = mhz < LO_DIVIDED_BELOW_MHZ ? 6 : 5;
	const int64_t want = ((int64_t)mhz * 1000 + offset_khz) * 1000 * num / 5;
	const int64_t nominal = want - want * ppb / (1000000000LL + ppb); /* A fast crystal: ask for less */
	const uint32_t whole = (uint32_t)(nominal / 1000000);
	const int32_t near = (int32_t)((nominal - (int64_t)whole * 1000000) * 1024 / 1000000);
	struct pll_request best = {.mhz = whole, .error_hz = INT32_MAX};
	for (int32_t offset = near - 1; offset <= near + 2; offset++) {
		const int32_t error = (int32_t)(pll_word_hz(pll_word(whole, offset)) - nominal);
		if (abs(error) >= abs(best.error_hz)) continue;
		best.offset = offset;
		best.error_hz = error;
	}
	best.error_hz = best.error_hz * 5 / num;
	return best;
}
