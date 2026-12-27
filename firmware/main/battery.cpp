#include "battery.h"
#include "power.h"

#include <utility>

#if CONFIG_IDF_TARGET_ESP32
#include "esp_adc/adc_cali_scheme.h"
#include "hal/adc_ll.h"
#include "hal/dac_ll.h"
#include "hal/sar_ctrl_ll.h"
#else
#include "Arduino.h"
#endif

namespace {
#if CONFIG_IDF_TARGET_ESP32
constexpr auto kChannel = ADC_CHANNEL_6;
static_assert(HW::kAdcPin == 34, "GPIO34 is ADC1 channel 6");

// IDF's calibration (eFuse line + LUT) every kStep, for the wake stub: linear in between
constexpr uint32_t kStep = 64;
RTC_DATA_ATTR uint16_t kRawToMv[2][4096 / kStep + 1]{}; // Low rail, high rail

// The ADC isn't linear at the 1.9 V rail: the mV it reads there and the right ones.
// Measured on a v4, battery from 2.6 to 4.2 V
constexpr std::pair<uint16_t, uint16_t> kLowRail[] = {
    {0, 0}, {1303, 1707}, {1714, 2077}, {1930, 2223}, {2193, 2378},
    {2551, 2564}, {2655, 2628}, {2753, 2741}, {2795, 2838}, {3300, 3400}};

void loadCalibration() {
    if (kRawToMv[0][0])
        return; // Kept since the cold boot
    adc_cali_line_fitting_config_t config{};
    config.unit_id = ADC_UNIT_1;
    config.atten = ADC_ATTEN_DB_12;
    config.bitwidth = ADC_BITWIDTH_12;
    config.default_vref = 1100;
    adc_cali_handle_t handle;
    ESP_ERROR_CHECK(adc_cali_create_scheme_line_fitting(&config, &handle));
    auto low = std::begin(kLowRail) + 1;
    for (uint32_t i = 0; i < std::size(kRawToMv[0]); i++) {
        int mv = 0;
        adc_cali_raw_to_voltage(handle, i * kStep, &mv);
        kRawToMv[1][i] = mv;
        while (low != std::end(kLowRail) - 1 && low->first < mv)
            low++;
        const auto [read, right] = low[-1];
        kRawToMv[0][i] = right + (mv - read) * (low->second - right) / (low->first - read);
    }
    adc_cali_delete_scheme_line_fitting(handle);
}

// What adc_oneshot_read() does, for the wake stub: flatten inlines the HAL calls
[[gnu::flatten]] uint32_t RTC_IRAM_ATTR readMilliVolts() {
    sar_ctrl_ll_set_power_mode(SAR_CTRL_LL_POWER_ON);
    adc_ll_hall_disable();
    adc_ll_amp_disable();
    dac_ll_sync_by_adc(false); // Or the conversion drives the DAC pins, one is the light
    adc_ll_set_sar_clk_div(ADC_UNIT_1, ADC_LL_SAR_CLK_DIV_DEFAULT(ADC_UNIT_1));
    adc_oneshot_ll_output_invert(ADC_UNIT_1, ADC_LL_DATA_INVERT_DEFAULT(ADC_UNIT_1));
    adc_oneshot_ll_set_atten(ADC_UNIT_1, kChannel, ADC_ATTEN_DB_12);
    adc_oneshot_ll_set_output_bits(ADC_UNIT_1, ADC_BITWIDTH_12);
    adc_oneshot_ll_set_channel(ADC_UNIT_1, kChannel);
    adc_ll_set_controller(ADC_UNIT_1, ADC_LL_CTRL_RTC);

    adc_oneshot_ll_start(ADC_UNIT_1, true);
    while (!adc_oneshot_ll_get_event(ADC_LL_EVENT_ADC1_ONESHOT_DONE));
    const uint32_t raw = adc_oneshot_ll_get_raw_result(ADC_UNIT_1);
    sar_ctrl_ll_set_power_mode(SAR_CTRL_LL_POWER_OFF); // As IDF leaves it for deep sleep

    const uint16_t* mv = kRawToMv[Power::current()] + raw / kStep;
    return mv[0] + (mv[1] - mv[0]) * (raw % kStep) / kStep;
}
#else
void loadCalibration() {}
uint32_t readMilliVolts() { return analogReadMilliVolts(HW::kAdcPin); }
#endif
} // namespace

Battery::Battery(BatterySettings& settings)
: mCurVoltage{(loadCalibration(), measure(settings))}
, mCurPercent{percent(mCurVoltage)}
{
}

[[gnu::flatten]] uint16_t RTC_IRAM_ATTR Battery::measure(BatterySettings& settings) {
    // Perform N reads and average them. The battery voltage goes through a 1/2 divider,
    // the scale takes care of it
    uint32_t total{};
    for(auto i=0; i<settings.mSamples; i++) {
        total += readMilliVolts() * settings.mScales[Power::current()] / 64;
    }
    total /= settings.mSamples;
    // The merge that data with the running average
    auto& av = settings.mVoltage;
    if (av == 0xFFFF) {
        // Still no average, use this value as starting point
        av = total;
    } else {
        // Signed and rounded: the average must not settle below the readings
        const int diff = int(total) - av, n = settings.mAverages;
        av += (diff + (diff < 0 ? -n : n) / 2) / n;
    }
    return av;
}

[[gnu::flatten]] uint16_t RTC_IRAM_ATTR Battery::percent(uint16_t voltage) {
    // Between two entries always, also for a reading outside the table
    auto it = kLipoVolt2Perc.begin() + 1;
    while (it != kLipoVolt2Perc.end() - 1 && it->second < voltage)
        it++;
    return (
        (voltage - (it-1)->second) * it->first + (it->second - voltage) * (it-1)->first) * 10
         / (it->second - (it-1)->second);
}
