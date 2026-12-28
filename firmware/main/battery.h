#pragma once

#include "hardware.h"

#include "esp_attr.h"

#include <cstdint>

struct BatterySettings {
    constexpr static int kScale = 32;
    int32_t mAverage{0}; // Running average in mV * kScale
    uint8_t mCount{0};   // Readings in it, up to Battery::kReadings. 0: start again
    uint8_t mFar{0};     // Readings in a row far from it

    // Historic data ? TODO
    //time_t mFirstMeasure{0}; // When we started the bat stats
    //time_t mLastMeasure{0}; // When we did last measurement
    // The diff of both give us where we store/aggregate
    // ..
    /*uint16_t mDays[7]{}; // Last 7 days measures
    uint16_t mHours[24]{}; // Last 24h measures
    uint16_t mMinutes[60]; // Last 60m measures
    uint8_t mDayTick : 3;
    uint8_t mHourTick : 5;
    uint8_t mMinuteTick : 6;*/

    // Inline: the wake stub uses it
    [[gnu::always_inline]] uint16_t voltage() const { return mAverage / kScale; }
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
