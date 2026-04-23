#include "battery.h"
#include "battery_log.h"
#include "power.h"

#include <array>
#include <span>
#include <utility>

#if CONFIG_IDF_TARGET_ESP32
#include "esp_adc/adc_cali_scheme.h"
#include "hal/adc_ll.h"
#include "hal/dac_ll.h"
#include "hal/sar_ctrl_ll.h"
#include "soc/sens_struct.h"
#else
#include "Arduino.h"
#endif

namespace {
#if CONFIG_IDF_TARGET_ESP32
constexpr auto kChannel = HW::kAdcPin == 34 ? ADC_CHANNEL_6 : ADC_CHANNEL_5;
static_assert(HW::kAdcPin == 34 || HW::kAdcPin == 33, "ADC1 channels 6 and 5");

// Battery mV for every kStep of the raw reading, at the low and the high rail: linear in
// between, for the wake stub
constexpr uint32_t kStep = 64;
RTC_DATA_ATTR uint16_t kRawToMv[2][4096 / kStep + 1]{};

// mV at the pin, as IDF calibrates them (eFuse line + LUT), to mV of the battery at rest.
// Measured on a v4, with the charger's 4.2 V as reference. At 1.9 V the ADC isn't linear
// (the pin is around the rail's voltage), and the CPU of a full wake loads the battery
using Point = std::pair<uint16_t, uint16_t>;
constexpr std::array<Point, 11> kLowRail = {{
    {0, 0}, {1303, 2575}, {1714, 3115}, {1930, 3352}, {2090, 3523},
    {2240, 3634}, {2320, 3701}, {2460, 3799}, {2560, 3872}, {2680, 3979},
    {2780, 4144}}};
constexpr std::array<Point, 2> kHighRail = {{{0, 0}, {2114, 4200}}};

// Past the last point the line goes on
int along(std::span<const Point> points, int pin) {
    auto p = points.begin() + 1;
    while (p != points.end() - 1 && p->first < pin)
        p++;
    const auto [x, y] = p[-1];
    return y + (pin - x) * (p->second - y) / (p->first - x);
}

void loadCalibration() {
    if (kRawToMv[0][1])
        return; // Kept since the cold boot
    adc_cali_line_fitting_config_t config{};
    config.unit_id = ADC_UNIT_1;
    config.atten = ADC_ATTEN_DB_12;
    config.bitwidth = ADC_BITWIDTH_12;
    config.default_vref = 1100;
    adc_cali_handle_t handle;
    ESP_ERROR_CHECK(adc_cali_create_scheme_line_fitting(&config, &handle));
    for (uint32_t i = 0; i < std::size(kRawToMv[0]); i++) {
        int mv = 0;
        adc_cali_raw_to_voltage(handle, i * kStep, &mv);
        kRawToMv[0][i] = along(kLowRail, mv);
        kRawToMv[1][i] = along(kHighRail, mv);
    }
    adc_cali_delete_scheme_line_fitting(handle);
}

[[gnu::always_inline]] inline int batteryMv(uint32_t raw) {
    const uint16_t* mv = kRawToMv[Power::current()] + raw / kStep;
    return mv[0] + (mv[1] - mv[0]) * int(raw % kStep) / int(kStep);
}
#else
void loadCalibration() {}
int batteryMv(uint32_t raw) { return raw * 129 / 64; }
#endif
} // namespace

#if CONFIG_IDF_TARGET_ESP32
// What adc_oneshot_read() does, for the wake stub: flatten inlines the HAL calls
[[gnu::flatten]] uint32_t RTC_IRAM_ATTR Battery::raw() {
    sar_ctrl_ll_set_power_mode(SAR_CTRL_LL_POWER_ON);
    adc_ll_hall_disable();
    adc_ll_amp_disable();
    dac_ll_sync_by_adc(false); // Or the conversion drives the DAC pins, one is the light
    // Longest sample time, ~0.15 ms: the ADC charges through the 10M/10M divider, with the
    // default one it reads 11% low at 3.3 V after a pause
    adc_ll_set_sar_clk_div(ADC_UNIT_1, 4);
    SENS.sar_read_ctrl.sar1_sample_cycle = 255;
    adc_oneshot_ll_output_invert(ADC_UNIT_1, ADC_LL_DATA_INVERT_DEFAULT(ADC_UNIT_1));
    adc_oneshot_ll_set_atten(ADC_UNIT_1, kChannel, ADC_ATTEN_DB_12);
    adc_oneshot_ll_set_output_bits(ADC_UNIT_1, ADC_BITWIDTH_12);
    adc_oneshot_ll_set_channel(ADC_UNIT_1, kChannel);
    adc_ll_set_controller(ADC_UNIT_1, ADC_LL_CTRL_RTC);

    adc_oneshot_ll_start(ADC_UNIT_1, true);
    while (!adc_oneshot_ll_get_event(ADC_LL_EVENT_ADC1_ONESHOT_DONE));
    const uint32_t raw = adc_oneshot_ll_get_raw_result(ADC_UNIT_1);
    sar_ctrl_ll_set_power_mode(SAR_CTRL_LL_POWER_OFF); // As IDF leaves it for deep sleep
    return raw;
}
#else
uint32_t Battery::raw() { return analogReadMilliVolts(HW::kAdcPin); }
#endif

// With the stub, full wakes only give the first value: their CPU load takes the voltage of
// the small cell 50 to 90 mV down, by a different amount each time
Battery::Battery(BatterySettings& settings)
: mCurVoltage{(loadCalibration(), !kInStub || !settings.mCount ? measure(settings) : void(), settings.voltage())}
, mCurPercent{percent(mCurVoltage)}
{
}

void RTC_IRAM_ATTR Battery::measure(BatterySettings& settings) {
    constexpr int kFar = 60 * settings.kScale;
    auto& [average, count, far] = settings;
    const uint32_t reading = raw();
    if constexpr (BatteryLog::kEnabled)
        BatteryLog::add(reading, Power::current());
    const int diff = batteryMv(reading) * settings.kScale - average;
    if (count && (diff > kFar || diff < -kFar)) {
        // After a load it recovers in a minute or two. On or off the charger it stays
        if (++far < 3)
            return;
        count = 0;
    }
    far = 0;
    if (count < kReadings)
        count++;
    average += diff / count;
}
