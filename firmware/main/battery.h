#pragma once

#include "hardware.h"

#include "esp_attr.h"

#include <array>
#include <cstdint>
#include <optional>

struct BatterySettings {
    constexpr static int kScale = 32;
    int32_t mAverage{0}; // Running average in mV * kScale
    uint8_t mCount{0};   // Readings in it, up to Battery::kReadings. 0: start again
    uint8_t mFar{0};     // Readings in a row far from it

    // Inline: the wake stub uses it
    [[gnu::always_inline]] uint16_t voltage() const { return mAverage / kScale; }
};

// The battery % once a day since the cold boot (battery_estimate.cpp)
struct BatteryHistory {
    constexpr static int kDays = 180;
    std::array<uint16_t, kDays> mPercent{}; // In fixed point 0.0% units, oldest first
    uint8_t mCount{0};
    uint32_t mNext{0}; // RTC clock seconds, setting the time doesn't move it

    // Each full wake, adds a day when it is due
    void update(const BatterySettings& battery);
    // Average change in a day in 0.0% units, negative while it discharges. Without the
    // days it was charged, and nothing before the first full day
    std::optional<float> perDay() const;
    // Seconds since the newest one was due, they are a day apart
    uint32_t age() const;
};

/* This class handles the reading and estimating battery capacity
** It can also guess the power usage and the reminaing battery time
*/
class Battery {
public:
    // The wake stub can measure too. ESP32 only, the S3 reads through Arduino
    constexpr static bool kInStub = HW::kChipType == HW_chips::ESP_32;

    explicit Battery(BatterySettings& settings);

    constexpr static int kReadings = 32; // In the average: about one a minute

    // One reading into the running average. The conversion is the one of the current rail:
    // not while it ramps, nor right after deep sleep, where it takes long to fall
    static void measure(BatterySettings& settings);
    static uint32_t raw(); // One conversion
    static uint16_t percent(uint16_t voltage); // battery_estimate.cpp, in fixed point 0.0% units

    const uint16_t mCurVoltage; // In mV
    const uint16_t mCurPercent; // In fixed point 0.0% units
};
