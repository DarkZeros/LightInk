#pragma once
#include "radio.h"

/* SPDX-License-Identifier: GPL-3.0-or-later */

/* The LO at mhz + offset_khz, the receiver's DC measured there when the whole MHz changed or the PHY replaced it.
 * Receiver stopped, its filter as calibrated. Leaves the divider off: tuning_divide() last, once it receives again */
void tuning_set(uint32_t mhz, int32_t offset_khz, int32_t ppb);
void tuning_divide(uint32_t mhz);

/* The PHY replaced its DC tables since tuning_set() (it follows the temperature) */
bool tuning_stale(void);
