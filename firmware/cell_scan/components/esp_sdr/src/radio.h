#pragma once
#include <stdbool.h>
#include <stdint.h>

#include <esp_sdr/esp_sdr.h>

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The radio below esp_sdr.c: radio.c, or a recorded cell in the emulator (sim_radio.c). One task uses it. */

/* The capture memory, 64 KB. The dump engine can't write anywhere else */
#define CAPTURE_START 0x3ffe8000U
#define CAPTURE_END   0x3fff8000U
#define capture_words ((uint32_t *)CAPTURE_START)

int radio_up(void);

/* Receive at mhz MHz + offset_khz with a crystal ppb off. False when the PLL can't reach it */
bool radio_tune(uint32_t mhz, int32_t offset_khz, int32_t ppb);

/* Both apply right away and stay over a tune. index -1: the Wi-Fi AGC. mhz 0: as calibrated by the PHY */
void radio_set_gain(int index);
int radio_gain_max(void);
void radio_set_bandwidth(unsigned mhz);

/* count samples into capture_words, triggered when the cycle counter gets to at_cycle; *t0: its value then.
 * Interrupts off from the wait to the end. 0 or -ETIMEDOUT */
int radio_capture(enum esp_sdr_rate rate, uint32_t count, uint64_t at_cycle, uint64_t *t0);
