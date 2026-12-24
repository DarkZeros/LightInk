// IDF functions replaced with -Wl,--wrap, see CMakeLists.txt. ESP32 only.
// The slow clock calibration belongs to Power (power.cpp), which calls the real ones.

#include "esp_attr.h"
#include "esp32/rom/rtc.h"
#include "soc/rtc.h"
#include "soc/rtc_cntl_reg.h"

extern "C" {

uint32_t __real_rtc_clk_cal(soc_clk_freq_calculation_src_t sel, uint32_t cycles);
void __real_esp_clk_slowclk_cal_set(uint32_t cal);
void __real_rtc_sleep_low_init(uint32_t period, bool deepSleep);

// IDF measures the slow clock before every sleep (10 cycles, ~300 us): give it the stored value.
// In IRAM like the real one
uint32_t IRAM_ATTR __wrap_rtc_clk_cal(soc_clk_freq_calculation_src_t sel, uint32_t cycles) {
  if (sel == CLK_CAL_RTC_SLOW)
    return REG_READ(RTC_SLOW_CLK_CAL_REG);
  return __real_rtc_clk_cal(sel, cycles);
}

// IDF sets the nominal value on every boot: only take it on power-on, when there is none
void __wrap_esp_clk_slowclk_cal_set(uint32_t cal) {
  if (REG_READ(RTC_SLOW_CLK_CAL_REG) == 0)
    __real_esp_clk_slowclk_cal_set(cal);
}

// IDF keeps the long RC_FAST wait for deep sleep, the short one of light sleep is enough
void __wrap_rtc_sleep_low_init(uint32_t period, bool deepSleep) {
  __real_rtc_sleep_low_init(period, deepSleep);
  REG_SET_FIELD(RTC_CNTL_TIMER1_REG, RTC_CNTL_CK8M_WAIT, RTC_CNTL_CK8M_WAIT_SLP_CYCLES);
  // With the bias asleep, light sleep on the 32 kHz while touch measures flips bits in RAM.
  // Awake it takes ~0.5 mA more in light sleep. IDF clears it for deep sleep
  if (!deepSleep)
    REG_SET_BIT(RTC_CNTL_OPTIONS0_REG, RTC_CNTL_BIAS_FORCE_NOSLEEP);
}

}
