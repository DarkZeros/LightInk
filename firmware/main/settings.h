
#pragma once

#include "alarm.h"
#include "battery.h"
#include "beep.h"
#include "ble.h"
#include "location.h"
#include "time.h"
#include "touch.h"
#include "watchface.h"
#include "display.h"

struct Settings {
    bool mTouchWatchDog {false};

    struct Hourly {
        bool mBeep {false};
        Beep::Sound mSound {Beep::Sound::Casio};
        bool mVib {false};
        int8_t mFirst {8};
        int8_t mLast {22};
    } mHourly;

    std::array<Alarm, 8> mAlarms;
    uint32_t mAlarmsChecked {0}; // UTC minute: the ones due up to it have fired

    UiSettings mUi;
    TimeSettings mTime;
    Location mLocation;
    TouchSettings mTouch;
    BatterySettings mBattery;
    BatteryHistory mBatteryHistory;
    DisplaySettings mDisplay;
    WatchfaceSettings mWatchface;
    BleSettings mBle;

    // Flash copy of the settings (settings_table.cpp): when save() last looked, and the
    // hash of what flash holds
    struct Store {
        time_t mLastCheck {0};
        uint32_t mSavedHash {0};
    } mStore;

    struct Power {
        bool mNight {false};
        bool mAuto {true};
        bool mLowVoltage {true};
    } mPower;
};
extern struct Settings kSettings;