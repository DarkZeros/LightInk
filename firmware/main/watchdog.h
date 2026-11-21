#pragma once

#include <cstdint>

#include "esp_attr.h"
#include "hal/rwdt_ll.h"
#include "hal/wdt_hal.h"
#include "soc/rtc.h"

// The RTC WDT is the only watchdog, the bootloader's (kept by
// CONFIG_BOOTLOADER_WDT_DISABLE_IN_USER_CODE). It resets the watch when a wake stays awake
// for kWakeMs without a feed, it pauses in sleep. A job that runs longer feeds it on each
// check of its own loop, and that loop times out by itself
namespace Watchdog {

constexpr uint32_t kWakeMs = 10'000;

// Each full wake, from app_main()
inline void start(uint32_t ms = kWakeMs) {
  const uint32_t ticks = uint64_t(ms) * rtc_clk_slow_freq_get_hz() / 1000;
  wdt_hal_context_t ctx = RWDT_HAL_CONTEXT_DEFAULT();
  wdt_hal_write_protect_disable(&ctx);
  wdt_hal_config_stage(&ctx, WDT_STAGE0, ticks, WDT_STAGE_ACTION_RESET_RTC);
  wdt_hal_feed(&ctx);
  wdt_hal_enable(&ctx);
  wdt_hal_write_protect_enable(&ctx);
}

// The limit counts again from now. Also used by the wake stub
FORCE_INLINE_ATTR void feed() {
  rwdt_ll_write_protect_disable(&RTCCNTL);
  rwdt_ll_feed(&RTCCNTL);
  rwdt_ll_write_protect_enable(&RTCCNTL);
}

} // namespace Watchdog
