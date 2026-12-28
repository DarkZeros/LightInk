#pragma once

#include <cstdint>
#include <time.h>

#include "sdkconfig.h"

/* Raw battery readings for the calibration: in RTC memory, saved every hour to the unused
 * ota_1 slot, 512 bytes each time. Enabled with CONFIG_LIGHTINK_BATTERY_LOG (idf.py
 * menuconfig -> LightInk battery log), nothing is compiled otherwise. Read them with
 *   esptool read-flash 0x190000 0x40000 battery.bin && tools/battery_log.py battery.bin
 */
namespace BatteryLog {
#if CONFIG_LIGHTINK_BATTERY_LOG
constexpr bool kEnabled = true;
#else
constexpr bool kEnabled = false;
#endif

constexpr int kMax = 160;
constexpr uint16_t kHighRail = 0x8000; // Flag of the readings at 3.3 V
extern uint16_t sEntries[kMax];
extern uint8_t sCount;

// Inline: the wake stub uses it
[[gnu::always_inline]] inline void add(uint32_t raw, bool highRail) {
    if (sCount < kMax)
        sEntries[sCount++] = raw | (highRail ? kHighRail : 0);
}

void save(time_t now);

} // namespace BatteryLog
