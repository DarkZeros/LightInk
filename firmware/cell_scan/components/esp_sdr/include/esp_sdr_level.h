#pragma once
#include <stdint.h>

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What the ESP32's driver has on top of NoModem's esp_sdr interface. */

/* The largest gain index the PHY calibrated, 0 before esp_sdr_init(). Steps are about 1 dB */
int esp_sdr_rx_gain_max(void);

/* The analog filter's full width, 12 to 67 MHz. 0 or -EINVAL */
int esp_sdr_rx_set_bandwidth(unsigned mhz);

/* The level at the tuned frequency: rms of I and Q without their DC (full scale 512), and the clipped samples in
 * 1000. 0 or as esp_sdr_rx_capture_at() */
int esp_sdr_rx_level(float *rms, unsigned *clipped);
