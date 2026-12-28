#include "battery.h"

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
