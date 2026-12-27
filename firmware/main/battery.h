#pragma once

#include "hardware.h"

#include "esp_attr.h"

#include <array>
#include <time.h>
#include <utility>

struct BatterySettings {
    // Scaler is later divided by "64", calibrate for each HW
    std::array<uint8_t, 2> mScales{96, 129};
    uint8_t mSamples{1};

    // Runing average battery indicator
    uint16_t mVoltage{4200};
    uint8_t mAverages{16}; // How much to perform the running average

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
};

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

/* This class handles the reading and estimating battery capacity
** It can also guess the power usage and the reminaing battery time
*/
class Battery {
public:
    // The wake stub can measure too. ESP32 only, the S3 reads through Arduino
    constexpr static bool kInStub = HW::kChipType == HW_chips::ESP_32;

    explicit Battery(BatterySettings& settings);

    // Measures into the running average and returns it, in mV. The scale is the one of
    // the current rail, so not while it ramps
    static uint16_t measure(BatterySettings& settings);
    static uint16_t percent(uint16_t voltage); // In fixed point 0.0% units

    const uint16_t mCurVoltage; // In mV
    const uint16_t mCurPercent; // In fixed point 0.0% units
};