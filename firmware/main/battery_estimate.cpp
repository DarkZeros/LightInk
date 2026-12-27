#include "battery.h"

#include <utility>

// Resting voltage of a 4.2 V LiPo: the watch draws microamps, the cell never sags
RTC_RODATA_ATTR constexpr std::array<std::pair<uint8_t, uint16_t>, 16> kLipoVolt2Perc = {{
    {0, 0},
    {0, 3300},
    {3, 3500},
    {5, 3600},
    {10, 3685},
    {15, 3710},
    {20, 3735},
    {30, 3770},
    {40, 3785},
    {50, 3812},
    {60, 3875},
    {70, 3935},
    {80, 3997},
    {90, 4076},
    {100, 4170},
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
