#include "battery.h"

#include "esp_rtc_time.h"

#include <algorithm>
#include <utility>

// Resting voltage of the 1.2 mm 50 mAh LiPo at each %, measured in 20 steps of 45 s of load
// and 8 min of rest. At 0% that load takes it under 3.1 V
RTC_RODATA_ATTR constexpr std::array<std::pair<uint8_t, uint16_t>, 16> kLipoVolt2Perc = {{
    {0, 0},
    {0, 3517},
    {5, 3642},
    {10, 3687},
    {20, 3721},
    {30, 3759},
    {40, 3793},
    {50, 3828},
    {60, 3872},
    {70, 3918},
    {75, 3936},
    {80, 3960},
    {85, 4009},
    {90, 4053},
    {100, 4126},
    {100, 6000}
}};

[[gnu::flatten]] uint16_t RTC_IRAM_ATTR Battery::percent(uint16_t voltage) {
    // Between two entries always, also for a reading outside the table
    auto it = kLipoVolt2Perc.begin() + 1;
    while (it != kLipoVolt2Perc.end() - 1 && it->second < voltage)
        it++;
    return (
        (voltage - (it-1)->second) * it->first + (it->second - voltage) * (it-1)->first) * 10
         / (it->second - (it-1)->second);
}

namespace {
constexpr uint32_t kDay = 24 * 3600;
}

void BatteryHistory::update(const BatterySettings& battery) {
    const uint32_t now = esp_rtc_get_time_us() / 1'000'000;
    // The hourly wake may land a bit short of the hour: a minute of slack. The average
    // takes half an hour to fill after a cold boot or a charge
    if (now + 60 < mNext || battery.mCount < Battery::kReadings)
        return;
    mNext = (mNext ? mNext : now) + kDay;
    if (mCount == kDays) { // Full, the oldest one goes
        std::copy(mPercent.begin() + 1, mPercent.end(), mPercent.begin());
        mCount--;
    }
    mPercent[mCount++] = Battery::percent(battery.voltage());
}

uint32_t BatteryHistory::age() const {
    const uint32_t now = esp_rtc_get_time_us() / 1'000'000;
    const uint32_t newest = mNext - kDay;
    return now > newest ? now - newest : 0; // Taken up to a minute early
}

std::optional<float> BatteryHistory::perDay() const {
    constexpr int kCharged = 50; // 5% up in a day is the charger, less may be the sun
    int change = 0, days = 0;
    for (int i = 1; i < mCount; i++) {
        const int diff = mPercent[i] - mPercent[i - 1];
        if (diff > kCharged)
            continue;
        change += diff;
        days++;
    }
    if (!days)
        return std::nullopt;
    return float(change) / days;
}
