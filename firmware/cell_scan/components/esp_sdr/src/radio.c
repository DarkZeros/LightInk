/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Raw I/Q out of the original ESP32's Wi-Fi receiver: the MAC's dump engine writes the ADC to SRAM1. After ESPARGOS
 * ESP-SDR's backend for this chip (github.com/ESPARGOS/esp-sdr, targets/esp32/receiver.c), with a timed trigger. */
#include "radio.h"

#include <errno.h>

#include "esp_event.h"
#include "esp_wifi.h"
#include "soc/dport_access.h"
#include "soc/dport_reg.h"
#include "soc/soc.h"

#include "sdr_os.h"
#include "tuning.h"

#define DUMP_CTRL    0x60033d90U
#define DUMP_STATUS  0x60033d94U
#define DUMP_BYTES   0x60033dc4U
#define DUMP_RUN     BIT(31)
#define DUMP_TRIGGER BIT(19)
#define DUMP_DONE    BIT(18)
#define DUMP_16MSPS  BIT(16)
#define DUMP_40MSPS  BIT(15)

/* Forced index 24.., force 23, largest calibrated index 8..14 */
#define RX_GAIN       0x3ff5c02cU
#define RX_GAIN_FORCE BIT(23)

#define ADC_CTRL 0x3ff460a0U
#define ADC_ON   (BIT(9) | BIT(8)) /* Forced, on: otherwise the PHY gates it at times */

#define SENTINEL 0xa55aa55aU	/* No sample has bits over 20 */

extern void rom_pbus_workmode(void);
extern void rom_pbus_xpd_rx_on(int on);
extern void rom_pbus_xpd_tx_off(void);
extern void rom_set_rxclk_en(int on);
extern unsigned rom_chip_i2c_readReg(unsigned block, unsigned host, unsigned reg);
extern void rom_chip_i2c_writeReg(unsigned block, unsigned host, unsigned reg, unsigned value);

static int gain = ESP_SDR_RX_GAIN_AUTO;
static int filter = -1;			/* Capacitor code, -1: the PHY's */
static unsigned filter_phy[2];		/* The PHY's while ours is in */
static bool filter_in;
static struct { uint32_t mhz; int32_t khz, ppb; } tuned;

static void filter_restore(void)
{
	if (filter_in)
		for (int k = 0; k < 2; k++) rom_chip_i2c_writeReg(0x67, 1, 1 + k, filter_phy[k]);
	filter_in = false;
}

static void filter_apply(void)
{
	filter_restore();
	if (filter < 0) return;
	for (int k = 0; k < 2; k++) {
		filter_phy[k] = rom_chip_i2c_readReg(0x67, 1, 1 + k);
		rom_chip_i2c_writeReg(0x67, 1, 1 + k, (filter_phy[k] & ~127U) | (unsigned)filter);
	}
	filter_in = true;
	esp_rom_delay_us(10);
}

/* Forced gain is dropped by the PHY's own setup: checked before each capture */
static void gain_apply(void)
{
	const uint32_t now = REG_READ(RX_GAIN);
	const uint32_t want = gain < 0 ? now & ~RX_GAIN_FORCE : (now & 0x7fffffU) | ((uint32_t)gain << 24) | RX_GAIN_FORCE;
	if (now == want) return;
	REG_WRITE(RX_GAIN, want);
	esp_rom_delay_us(5);
}

int radio_gain_max(void) { return (int)(REG_READ(RX_GAIN) >> 8 & 127U); }

void radio_set_gain(int index)
{
	gain = index;
	gain_apply();
}

void radio_set_bandwidth(unsigned mhz)
{
	/* ESP-SDR's measured noise widths (common/rx_bandwidth.h) */
	static const struct { uint8_t code, mhz; } curve[] = {
		{8, 67}, {12, 55}, {16, 48}, {24, 38}, {32, 32}, {48, 25}, {64, 20}, {80, 17}, {96, 15}, {112, 14}, {127, 12},
	};
	filter = -1;
	for (size_t k = 0; mhz && k < ARRAY_SIZE(curve); k++)
		if (filter < 0 || curve[k].mhz >= mhz) filter = curve[k].code; /* The narrowest that holds it */
	if (tuned.mhz) filter_apply();
}

bool radio_tune(uint32_t mhz, int32_t offset_khz, int32_t ppb)
{
	if (mhz < 1800 || mhz > 2900) return false;	/* Nothing was received beyond (ESP-SDR, docs/rx-controls.md) */
	filter_restore();
	tuning_set(mhz, offset_khz, ppb);
	rom_pbus_workmode();
	rom_pbus_xpd_tx_off();
	rom_pbus_xpd_rx_on(1);
	rom_set_rxclk_en(1);
	gain_apply();
	tuning_divide(mhz);
	filter_apply();
	tuned.mhz = mhz, tuned.khz = offset_khz, tuned.ppb = ppb;
	return true;
}

int radio_up(void)
{
	/* The driver brings the MAC and the PHY up and stays idle: no mode, so it never sends a frame */
	wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
	config.nvs_enable = 0;
	esp_err_t err = esp_event_loop_create_default();
	if (err == ESP_OK) err = esp_wifi_init(&config);
	if (err == ESP_OK) err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
	if (err == ESP_OK) err = esp_wifi_set_mode(WIFI_MODE_NULL);
	if (err == ESP_OK) err = esp_wifi_start();
	if (err == ESP_OK) err = esp_wifi_set_ps(WIFI_PS_NONE);
	if (err == ESP_OK) err = esp_wifi_set_promiscuous(true);
	if (err == ESP_OK) err = esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE);
	if (err != ESP_OK) {
		sdr_console_printf("radio: %s\n", esp_err_to_name(err));
		return err == ESP_ERR_NO_MEM ? -ENOMEM : -EIO;
	}
	return 0;
}

static IRAM_ATTR __attribute__((noinline)) int dump(uint32_t ctrl, uint32_t count, uint64_t at_cycle, uint64_t *t0)
{
	enum { timeout_us = 3000 };
	uint32_t done;
	const sdr_irq_state_t irq = sdr_irq_mask();
	while ((*t0 = sdr_cycles64()) < at_cycle) {
	}
	const uint32_t start = (uint32_t)*t0;
	REG_WRITE(DUMP_CTRL, ctrl | DUMP_TRIGGER);
	REG_WRITE(DUMP_CTRL, ctrl);
	do {
		done = REG_READ(DUMP_CTRL) & DUMP_DONE;
	} while (!done && sdr_cycles32() - start < timeout_us * SDR_CYCLES_PER_US);
	const uint32_t written = REG_READ(DUMP_STATUS) & 0x7fffU;
	REG_WRITE(DUMP_CTRL, 0);
	esp_rom_delay_us(10);
	sdr_irq_restore(irq);
	return done && written == count ? 0 : -ETIMEDOUT;
}

int radio_capture(enum esp_sdr_rate rate, uint32_t count, uint64_t at_cycle, uint64_t *t0)
{
	const uint32_t ctrl = DUMP_RUN | count | (rate == ESP_SDR_RATE_16MSPS ? DUMP_16MSPS :
						  rate == ESP_SDR_RATE_40MSPS ? DUMP_40MSPS : 0U);
	if (tuning_stale()) radio_tune(tuned.mhz, tuned.khz, tuned.ppb);
	gain_apply();
	capture_words[0] = capture_words[count - 1] = capture_words[count] = SENTINEL;

	REG_WRITE(DUMP_CTRL, 0);
	const uint32_t adc = DPORT_REG_READ(ADC_CTRL);
	DPORT_REG_WRITE(ADC_CTRL, adc | ADC_ON);
	esp_rom_delay_us(2);
	/* Mode 3 gives the engine all 64 KB, 2 half of it */
	const uint32_t owner = DPORT_REG_READ(DPORT_IRAM_DRAM_AHB_SEL_REG), bytes = REG_READ(DUMP_BYTES);
	DPORT_REG_WRITE(DPORT_IRAM_DRAM_AHB_SEL_REG, (owner & ~DPORT_MAC_DUMP_MODE_M) | (3U << DPORT_MAC_DUMP_MODE_S));
	REG_WRITE(DUMP_BYTES, 0x03020100U);
	REG_WRITE(DUMP_CTRL, ctrl);

	const int ret = dump(ctrl, count, at_cycle, t0);

	DPORT_REG_WRITE(DPORT_IRAM_DRAM_AHB_SEL_REG, owner);
	REG_WRITE(DUMP_BYTES, bytes);
	DPORT_REG_WRITE(ADC_CTRL, (DPORT_REG_READ(ADC_CTRL) & ~ADC_ON) | (adc & ADC_ON));
	if (ret != 0) return ret;
	return capture_words[0] != SENTINEL && capture_words[count - 1] != SENTINEL && capture_words[count] == SENTINEL ? 0 :
	       -ETIMEDOUT;
}
