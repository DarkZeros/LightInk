/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The LO and the receiver's DC calibration on the original ESP32, away from the Wi-Fi channels. After ESPARGOS ESP-SDR
 * (github.com/ESPARGOS/esp-sdr: targets/esp32/receiver.c, common/rx_lo.h, rx_recalibration.c, rx_calibration_state.c).
 * The PHY calls are private to libphy: checked against the one of ESP-IDF v6.1.1, the same that ESP-SDR is pinned to. */
#include "tuning.h"

#include <string.h>
#include <sys/lock.h>

#include "esp_private/phy.h"
#include "esp_rom_sys.h"
#include "soc/soc.h"

#include "pll.h"

#define RX_GAIN_REG   0x3ff5c02cU
#define RX_GAIN_FORCE BIT(23)

enum { any_channel_mhz = 2412, host = 1, lo_host = 4 };

extern unsigned char phy_rxbb_dc[16], phy_rxrf_dc[136];
extern uint32_t chip7_sleep_params[];
extern void set_chanfreq(unsigned mhz, unsigned mode);
extern void set_rx_gain_table(unsigned mhz, unsigned mode);
extern void rom_set_rf_freq_offset(unsigned crystal, unsigned mhz, int offset);
extern unsigned ram_chip_i2c_readReg(unsigned block, unsigned host, unsigned reg);
extern void ram_chip_i2c_writeReg(unsigned block, unsigned host, unsigned reg, unsigned value);
extern void __real_chip_v7_set_chan_ana(unsigned channel);

static uint32_t calibrated_mhz;
static unsigned char rxbb_dc[sizeof(phy_rxbb_dc)], rxrf_dc[sizeof(phy_rxrf_dc)];
static const struct pll_request *measuring;	/* While the DC is measured: where, and through the divider or not */
static bool measuring_divided;

static bool divide(bool on)
{
	const unsigned old = ram_chip_i2c_readReg(0x65, lo_host, 0), value = (old & ~0x10U) | (on ? 0x10U : 0U);
	if (value != old) ram_chip_i2c_writeReg(0x65, lo_host, 0, value);
	return value != old;
}

static void pll_set(const struct pll_request *r)
{
	/* The channel setup pins the VCO's capacitor code: released, or the PLL stays unlocked elsewhere */
	ram_chip_i2c_writeReg(0x62, host, 0, ram_chip_i2c_readReg(0x62, host, 0) & ~0x80U);
	rom_set_rf_freq_offset(0, r->mhz, r->offset); /* 0: 40 MHz crystal */
}

/* The DC measurement tunes to its own reference channels: to ours instead */
void __wrap_chip_v7_set_chan_ana(unsigned channel);
void __wrap_chip_v7_set_chan_ana(unsigned channel)
{
	__real_chip_v7_set_chan_ana(channel);
	if (!measuring) return;
	pll_set(measuring);
	divide(measuring_divided);
}

static void measure_dc(uint32_t mhz)
{
	const struct pll_request whole = pll_plan(mhz, 0, 0);
	_lock_t lock = phy_get_lock();
	_lock_acquire(&lock);
	measuring = &whole;
	measuring_divided = mhz < LO_DIVIDED_BELOW_MHZ;
	REG_CLR_BIT(RX_GAIN_REG, RX_GAIN_FORCE);
	pll_set(&whole);
	divide(measuring_divided);
	/* DC and gain table done again. The I/Q balance stays: its bit 0x400 would send a tone out */
	chip7_sleep_params[0] &= ~0x20320U;
	set_rx_gain_table(whole.mhz, 0);
	measuring = NULL;
	memcpy(rxbb_dc, phy_rxbb_dc, sizeof(rxbb_dc));
	memcpy(rxrf_dc, phy_rxrf_dc, sizeof(rxrf_dc));
	calibrated_mhz = mhz;
	_lock_release(&lock);
}

bool tuning_stale(void)
{
	return memcmp(rxbb_dc, phy_rxbb_dc, sizeof(rxbb_dc)) != 0 || memcmp(rxrf_dc, phy_rxrf_dc, sizeof(rxrf_dc)) != 0;
}

void tuning_set(uint32_t mhz, int32_t offset_khz, int32_t ppb)
{
	const struct pll_request r = pll_plan(mhz, offset_khz, ppb);
	if (calibrated_mhz != mhz || tuning_stale()) measure_dc(mhz);
	divide(false);
	set_chanfreq(any_channel_mhz, 0);
	pll_set(&r);
}

void tuning_divide(uint32_t mhz)
{
	if (divide(mhz < LO_DIVIDED_BELOW_MHZ)) esp_rom_delay_us(3000);
}
