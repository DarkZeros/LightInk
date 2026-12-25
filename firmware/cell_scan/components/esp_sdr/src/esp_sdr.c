/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NoModem's esp_sdr interface, the receive part that the scanner uses. */
#include <errno.h>
#include <math.h>
#include <string.h>

#include "heap_memory_layout.h"

#include <esp_sdr/esp_sdr.h>
#include <esp_sdr/esp_sdr_rx.h>

#include "esp_sdr_level.h"
#include "radio.h"
#include "sdr_os.h"

SOC_RESERVE_MEMORY_REGION(CAPTURE_START, CAPTURE_END, esp_sdr_capture);

bool esp_sdr_ready;
int32_t esp_sdr_fofs_khz;	/* scan.c sets it before esp_sdr_set_freq(): kHz on top of the whole MHz */
static uint32_t freq_mhz = 2140;
static int32_t corr_ppb;

static int retune(void)
{
	return !esp_sdr_ready || radio_tune(freq_mhz, esp_sdr_fofs_khz, corr_ppb) ? 0 : -ERANGE;
}

int esp_sdr_init(void)
{
	if (esp_sdr_ready) return 0;
	const int ret = radio_up();
	if (ret != 0) return ret;
	esp_sdr_ready = true;
	return retune();
}

int esp_sdr_set_freq(uint32_t mhz)
{
	freq_mhz = mhz;
	return esp_sdr_ready ? retune() : -EAGAIN;
}

uint32_t esp_sdr_get_freq(void) { return freq_mhz; }

int esp_sdr_set_freq_corr_ppb(int32_t ppb)
{
	if (ppb < -ESP_SDR_FREQ_CORR_MAX_PPB || ppb > ESP_SDR_FREQ_CORR_MAX_PPB) return -EINVAL;
	corr_ppb = ppb;
	return retune();
}

int32_t esp_sdr_get_freq_corr_ppb(void) { return corr_ppb; }

int esp_sdr_rx_gain_max(void) { return esp_sdr_ready ? radio_gain_max() : 0; }

int esp_sdr_rx_set_gain(int index)
{
	if (!esp_sdr_ready) return -EAGAIN;
	if (index < ESP_SDR_RX_GAIN_AUTO || index > radio_gain_max()) return -EINVAL;
	radio_set_gain(index);
	return 0;
}

int esp_sdr_rx_set_bandwidth(unsigned mhz)
{
	if (mhz < 12 || mhz > 67) return -EINVAL;
	radio_set_bandwidth(mhz);
	return 0;
}

uint32_t esp_sdr_rx_rate_hz(enum esp_sdr_rate rate)
{
	return rate == ESP_SDR_RATE_80MSPS ? 80000000U : rate == ESP_SDR_RATE_40MSPS ? 40000000U :
	       rate == ESP_SDR_RATE_16MSPS ? 16000000U : 0U;
}

uint32_t *esp_sdr_rx_burst_words(void) { return capture_words; }

int esp_sdr_rx_capture_at(enum esp_sdr_rate rate, size_t count, struct esp_sdr_rx_burst *burst, uint64_t at_cycle,
			  uint32_t max_wait_us, uint64_t *t0_out)
{
	const uint64_t now = sdr_cycles64();
	uint64_t t0 = 0;
	if (esp_sdr_rx_rate_hz(rate) == 0U || count < ESP_SDR_SAMPLES_MIN || count > ESP_SDR_SAMPLES_MAX ||
	    (at_cycle > now && at_cycle - now > (uint64_t)max_wait_us * SDR_CYCLES_PER_US)) return -EINVAL;
	if (!esp_sdr_ready) return -EAGAIN;
	const int ret = radio_capture(rate, count, at_cycle, &t0);
	if (ret != 0) return ret;
	*burst = (struct esp_sdr_rx_burst){.words = capture_words, .count = count};
	if (t0_out) *t0_out = t0;
	return 0;
}

int esp_sdr_rx_level(float *rms, unsigned *clipped)
{
	enum { n = 4096, rail = 508 };
	struct esp_sdr_rx_burst b;
	const int ret = esp_sdr_rx_capture_at(ESP_SDR_RATE_16MSPS, n, &b, 0, 0, NULL);
	if (ret != 0) return ret;
	int32_t si = 0, sq = 0, over = 0;
	int64_t power = 0;
	for (int k = 0; k < n; k++) {
		const int32_t i = esp_sdr_rx_i(b.words[k]), q = esp_sdr_rx_q(b.words[k]);
		si += i;
		sq += q;
		power += i * i + q * q;
		over += i > rail || i < -rail || q > rail || q < -rail;
	}
	const float mi = (float)si / n, mq = (float)sq / n;
	*rms = sqrtf(fmaxf(0.0f, ((float)power / n - mi * mi - mq * mq) / 2.0f));
	*clipped = (unsigned)over * 1000U / n;
	return 0;
}
