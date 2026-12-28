/*
 * SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#include <inttypes.h>
#include "esp_sleep.h"
#include "esp_cpu.h"
#include "rom/ets_sys.h"
#include "rom/gpio.h"
#include "esp_rom_sys.h"
#include "esp_wake_stub.h"
#include "sdkconfig.h"

// For touch detection and Light on/off
#include "touch.h"
#include "hal/mwdt_ll.h"
#include "watchdog.h"

#include "hardware.h"
#include "power.h"
#include "light.h"
#include "uspi.h"
#include "deep_sleep.h"
#include "trace.h"

#include "esp_attr.h"
#include "soc/rtc_io_reg.h"
#include "soc/rtc_periph.h"
#include "soc/rtc.h"
#include "hal/rtc_cntl_ll.h"
#include "hal/rtc_io_periph.h"

RTC_DATA_ATTR DeepSleepState kDSState;

static void RTC_IRAM_ATTR turnOffGpio() {
  using B = HW::Spi;
  using D = HW::Display;
  for (const auto pin : std::array{D::Cs, D::Dc, D::Res, B::Mosi, B::Sck}) {
    GPIO_DIS_OUTPUT(pin);
  }
  gpio_mode_input<HW::Display::Busy>();
}

#if (HW_VERSION >= 10)
const RTC_DATA_ATTR rtc_io_desc_t descRes __attribute__((init_priority(101))) = rtc_io_desc[rtc_io_num_map[HW::Display::Res]];
#endif

// The wake stub sleeps with the wakeup sources of the last deep sleep, so route ext1 manually.
// It has one level for all its pins: BUSY (low) takes it during a refresh, then it goes back
// to DIO1 (high) if the radio is listening. DIO1 stays high, so a packet in between isn't lost
FORCE_INLINE_ATTR void setBusyWakeup(bool enable) {
  constexpr uint32_t trigger = RTC_EXT1_TRIG_EN << RTC_CNTL_WAKEUP_ENA_S;
  rtc_cntl_ll_ext1_clear_wakeup_status();
  if (enable) {
    rtc_cntl_ll_ext1_set_wakeup_pins(kDSState.busyWakePin, 0);
    SET_PERI_REG_MASK(RTC_CNTL_WAKEUP_STATE_REG, trigger);
  } else if (kDSState.radioWakePin) {
    rtc_cntl_ll_ext1_set_wakeup_pins(kDSState.radioWakePin, kDSState.radioWakePin);
  } else {
    CLEAR_PERI_REG_MASK(RTC_CNTL_WAKEUP_STATE_REG, trigger);
  }
}

static void RTC_IRAM_ATTR advanceMinutes(uint32_t minus) {
  // Guess the amount to sleep until next one and advance counters
  kDSState.currentMinutes += kDSState.stepSize;
  kDSState.minutes -= kDSState.stepSize;
  const auto minutes = kDSState.stepSize + (kDSState.minutes < 0 ? kDSState.minutes : 0);
  esp_wake_stub_set_wakeup_time(minutes * 60'000'000 - minus);
}

// Tens digit d, its bytes made from the units glyphs (one copy of that loop in RTC)
static void RTC_IRAM_ATTR __attribute__((noinline)) writeDecimal(uint8_t d) {
  const auto& cache = kSettings.mWatchface.mCache;
  const auto& r = cache.mDecimal;
  alignas(4) uint8_t decimal[kMaxWatchfaceStorage];
  cache.decimal(d, decimal);
  uSpi::writeArea(decimal, r.x, r.y, r.w, r.h);
}

// Battery % area, kept for its second write after the refresh
alignas(4) static RTC_DATA_ATTR uint8_t kBatteryArea[kBatteryRect.size()];

// Draws the text of DefaultWatchface ("%.1f%%") into kBatteryArea
static void RTC_IRAM_ATTR __attribute__((noinline)) drawBattery(uint16_t percent) {
  // Columns of the default font: 0-9, '.', '%'
  static constexpr RTC_RODATA_ATTR uint8_t kFont[][5] = {
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00}, {0x72, 0x49, 0x49, 0x49, 0x46},
    {0x21, 0x41, 0x49, 0x4D, 0x33}, {0x18, 0x14, 0x12, 0x7F, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
    {0x3C, 0x4A, 0x49, 0x49, 0x31}, {0x41, 0x21, 0x11, 0x09, 0x07}, {0x36, 0x49, 0x49, 0x49, 0x36},
    {0x46, 0x49, 0x49, 0x29, 0x1E}, {0x00, 0x00, 0x60, 0x60, 0x00}, {0x23, 0x13, 0x08, 0x64, 0x62},
  };
  uint8_t text[6], n = 0;
  if (percent >= 1000) text[n++] = percent / 1000;
  if (percent >= 100) text[n++] = percent / 100 % 10;
  text[n++] = percent / 10 % 10;
  text[n++] = 10;
  text[n++] = percent % 10;
  text[n++] = 11;

  constexpr auto r = kBatteryRect;
  memset(kBatteryArea, 0, sizeof(kBatteryArea));
  for (uint8_t i = 0; i < n; i++) {
    for (uint8_t col = 0; col < 5; col++) {
      const uint8_t x = kBatteryX - r.x + i * 6 + col;
      uint8_t* out = kBatteryArea + (kBatteryY - r.y) * r.w / 8 + x / 8;
      for (uint8_t bits = kFont[text[i]][col]; bits; bits >>= 1, out += r.w / 8)
        if (bits & 1)
          *out |= 0x80 >> (x % 8);
    }
  }
}

static void RTC_IRAM_ATTR __attribute__((noinline)) writeBattery() {
  constexpr auto r = kBatteryRect;
  uSpi::writeArea(kBatteryArea, r.x, r.y, r.w, r.h);
}

// wake up stub function stored in RTC memory
void RTC_IRAM_ATTR wake_stub_deepsleep(void)
{
  // Each wake gets the whole watchdog limit. The wake turned MWDT0's flash boot mode
  // back on: off, as the bootloader does, so the RTC WDT stays the only watchdog
  Watchdog::feed();
  mwdt_ll_write_protect_disable(&TIMERG0);
  mwdt_ll_set_flashboot_en(&TIMERG0, false);
  mwdt_ll_write_protect_enable(&TIMERG0);

  // This sets up the delay to work properly
  const auto& busyWait = kDSState.busyWait[getSetDisplayMode()];
#if (HW_VERSION < 10)
  ets_update_cpu_frequency_rom(ets_get_detected_xtal_freq() / 1'000'000);
#endif

  const auto wakeupCause = esp_wake_stub_get_wakeup_cause();
  Trace::stubWake(wakeupCause);
  
  // If we were waiting for a display finish, we need to complete it first
  if (kDSState.displayBusy) {
    if constexpr (HW::kHasDisplayBusyWake) {
      // A touch came before the refresh ended: the panel still needs its rail. Back to
      // sleep, BUSY is still armed and the touch wakes us again after it
      const uint32_t rtcPins = REG_READ(RTC_GPIO_IN_REG) >> RTC_GPIO_IN_NEXT_S;
      if (wakeupCause == 256 && (rtcPins & kDSState.busyWakePin))
        esp_wake_stub_sleep(&wake_stub_deepsleep);
      // Only listen to BUSY during the refresh
      setBusyWakeup(false);
    }
    kDSState.displayBusy = false;

    // Measure the battery for the next update while the rail is still at 3.3 V, steady
    // since the refresh started
    if constexpr (Battery::kInStub)
      Battery::measure(kSettings.mBattery);

    // Go back to low power mode, since to update the RAM low power is enough
    Power::unlock(Power::Flag::Display);
    uSpi::init();

    // Wait until display busy goes off (this will not be needed in next HW versions)
    if constexpr (!HW::kHasDisplayBusyWake) {
      auto& busyWait = kDSState.busyWait[getSetDisplayMode()];
      gpio_mode_input<HW::Display::Busy>();
      while(GPIO_INPUT_GET(HW::Display::Busy) != 0) {
        esp_rom_delay_us(busyWait.kWaitStep);
        busyWait.currentWait += busyWait.kWaitStep;
        busyWait.missedTimes = 0; // Reset it
      }
      busyWait.missedTimes = std::min(busyWait.missedTimes, uint8_t(16));
      const uint32_t reduceAmount = busyWait.kReduce << ++busyWait.missedTimes;
      busyWait.currentWait -= std::min(busyWait.currentWait / 2, reduceAmount);
    }

    if (kDSState.redrawDec) {
      kDSState.redrawDec = false;
      writeDecimal(kSettings.mWatchface.mLastDraw.mMinuteD);
    }
    if (kDSState.redrawBattery) {
      kDSState.redrawBattery = false;
      writeBattery();
    }

    // Set display to sleep and then we turn off the GPIOs / advance minutes and go to sleep as well
    uSpi::hibernate();
    turnOffGpio();

    if constexpr (!HW::kHasDisplayBusyWake) {
      advanceMinutes(busyWait.currentWait);
    }

    // Set stub entry, then going to deep sleep again.
    esp_wake_stub_sleep(&wake_stub_deepsleep);
  }

  // Light on press button?
  // 8 for timer // 256 for touch
  if (wakeupCause == 256) {
    const uint32_t mask = touchTriggerMask();

    // If it is the current set light pad button
    if ((mask >> kDSState.lightPad) & 1){
      // LED is powered from VDD, and we need to rise it to 3.3V,
      // because 1.9V is too low for the LED to light up
      Light::toggle();

      // esp_rom_delay_us(1000); // Small delay to avoid the evet to be too quick for the HW
      touch_ll_clear_trigger_status_mask(); // This will consume the touch

      // Go back to sleep, don´t touch the timer, if the user enters menu, then light will stay on
      esp_wake_stub_sleep(&wake_stub_deepsleep);
    }
    // Wake up, touch needs to handle by the Main code
    esp_default_wake_deep_sleep();
    return;
  }

  // Check if we should just do normal wakeup
  // If it is not a timer wakeup, return to handle on the Main code
  // 8 for timer // 256 for touch
  if (wakeupCause != 8 || kDSState.minutes <= 0) {
    esp_default_wake_deep_sleep();
    return;
  }

  auto& last = kSettings.mWatchface.mLastDraw;

  uint16_t battery = last.mBattery;
  if (battery != WatchfaceSettings::kNoBattery)
    battery = Battery::percent(kSettings.mBattery.voltage());

  // Turn on high power mode since it makes display use less power
  // Display boost uses -/+ 15 V, it is better 4V -> 3V -> 15V than 4V -> 1.9V -> 15V
  // It will take around 125us * 0.1V, for 1.4V ramp = 1.7ms, use 1ms of the reset
  Power::lock(Power::Flag::Display);

  // Turn off the light if it is on when we do a normal update
  Light::off();

  // Reset display to wake it up
#if (HW_VERSION >= 10)
  CLEAR_PERI_REG_MASK(RTC_CNTL_PAD_HOLD_REG, descRes.hold_force);
#endif
  gpio_mode_output<HW::Display::Res>();
  GPIO_OUTPUT_SET(HW::Display::Res, 0);
  // Draw the battery inside the reset time, the rail is ramping
  constexpr uint32_t kResetUs = 1'000;
  const auto resetStart = esp_cpu_get_cycle_count();
  if (battery != last.mBattery) {
    last.mBattery = battery;
    drawBattery(battery);
    kDSState.redrawBattery = true;
  }
  const uint32_t drawUs = (esp_cpu_get_cycle_count() - resetStart) / esp_rom_get_cpu_ticks_per_us();
  if (drawUs < kResetUs)
    esp_rom_delay_us(kResetUs - drawUs);
  GPIO_OUTPUT_SET(HW::Display::Res, 1);
#if (HW_VERSION >= 10)
  SET_PERI_REG_MASK(RTC_CNTL_PAD_HOLD_REG, descRes.hold_force);
#endif

  // Calculate the areas to update based on time and watchface states
  const auto u = kDSState.currentMinutes % 10;
  const auto d = kDSState.currentMinutes / 10;

  uSpi::init();
  if (u != last.mMinuteU[0]) {
    // Write minute U
    const auto& r = kSettings.mWatchface.mCache.mUnits;
    uSpi::writeArea(kSettings.mWatchface.mCache.mGlyphs + r.size() * u, r.x, r.y, r.w, r.h);
    last.mMinuteU[0] = last.mMinuteU[1];
    last.mMinuteU[1] = u;
  }
  if (d != last.mMinuteD) {
    // Write minute D + repeat it in the display hibernate: the refresh swaps the RAM
    // buffers, so the front buffer must get it again or the next partial would revert it (T04-T09)
    writeDecimal(d);
    last.mMinuteD = d;
    kDSState.redrawDec = true;
  }
  if (kDSState.redrawBattery)
    writeBattery(); // Also repeated in the display hibernate
  uSpi::refresh();
  if (getSetDisplayMode() == FULL) {
    // A full refresh doesn't swap (T80): the front buffer already holds it all
    last.mMinuteU[0] = last.mMinuteU[1];
    kDSState.redrawDec = kDSState.redrawBattery = false;
  }
  turnOffGpio();
  kDSState.displayBusy = true;

  if constexpr (HW::kHasDisplayBusyWake) {
    // Just need to go back to sleep the correct amount
    // The display hibernation will happen without affecting the timer
    setBusyWakeup(true);
    advanceMinutes(0);
  } else {
    // Set wakeup timer when we guess display will finish refreshing, to put display to hibernation
    esp_wake_stub_set_wakeup_time(busyWait.currentWait);
  }

  // Set stub entry, then going to deep sleep again.
  esp_wake_stub_sleep(&wake_stub_deepsleep);
}