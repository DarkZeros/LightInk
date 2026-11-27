#include "alarm.h"

#include <cstring>
#include <future>

#include <TimeLib.h>

#include "Arduino.h"

#include "peripherals.h"
#include "power.h"
#include "settings.h"
#include "watchdog.h"

#include <magic_enum.hpp>

namespace {
constexpr uint32_t kDay = 24 * 60;
// Before 2024 the clock isn't set yet, there is no time of day to ring at
constexpr uint32_t kClockSet = 1704067200 / 60;

constexpr uint32_t ringMs(Alarm::Ring ring) {
    switch (ring) {
    case Alarm::Ring::_10s: return 10'000;
    case Alarm::Ring::_30s: return 30'000;
    case Alarm::Ring::_5min: return 300'000;
    default: return 60'000;
    }
}
} // namespace

std::optional<uint32_t> Alarm::next(uint32_t after, int minutesWest) const {
    if (!mEnabled)
        return std::nullopt;

    const uint32_t minutes = mHour * 60 + mMinute;
    if (isTimer()) {
        if (!minutes)
            return std::nullopt;
        if (after < mStart)
            return mStart + minutes;
        const uint32_t count = (after - mStart) / minutes + 1;
        if (mMode == Mode::Timer && count > 1)
            return std::nullopt;
        return mStart + count * minutes;
    }

    if (after < kClockSet)
        return std::nullopt;
    const uint32_t local = after + minutesWest;
    if (mMode == Mode::Single) {
        tmElements_t tm{};
        tm.Day = mDay, tm.Month = mMonth, tm.Year = mYear;
        const uint32_t at = makeTime(tm) / 60 + minutes;
        if (at <= local)
            return std::nullopt;
        return at - minutesWest;
    }
    // Today up to the same day of the next week
    const uint32_t today = local / kDay;
    for (uint32_t day = today; day <= today + 7; day++) {
        const uint32_t at = day * kDay + minutes;
        // 1970 started on a Thursday
        if (at > local && ((mDays >> ((day + 4) % 7)) & 1))
            return at - minutesWest;
    }
    return std::nullopt;
}

void Alarm::enable(time_t now) {
    mEnabled = true;
    mStart = (now + 30) / 60;
}

void Alarm::fired() {
    if (mMode == Mode::Single || mMode == Mode::Timer)
        mEnabled = false;
}

void Alarm::accept(uint32_t now) {
    if (!mEnabled || !isTimer())
        return;
    // The watch's clock is behind, or not set
    if (mStart > now + 1)
        mStart = now;
    if (mMode == Mode::Timer && !next(now, 0))
        mEnabled = false;
}

void Alarm::reset(uint32_t now) {
    if (mMode == Mode::Timer)
        mEnabled = false;
    mStart = now;
}

void Alarm::ring(const Cancel& cancel) const {
    // Also between the sounds and the motor pulses, which hold their own
    Power::RcClock rcClock;
    const uint32_t start = millis();
    const Cancel stop{[&]{ return bool(cancel) || millis() - start >= ringMs(mRing); }};

    std::future<void> vibration;
    if (mVib) {
        vibration = std::async(std::launch::async, [&]{
            while (!stop) {
                Peripherals::vibrator(std::vector<int>{200, 150, 200});
                delay(650);
            }
        });
    }
    while (!stop) {
        Watchdog::feed(); // No sound lasts as long as the wake limit, Tetris feeds it too
        Beep::alarm(mSound, stop);
        delay(500);
    }
    if (mVib)
        vibration.get();
}

bool Alarm::valid(std::span<const uint8_t> data) {
    for (size_t i = 0; i + sizeof(Alarm) <= data.size(); i += sizeof(Alarm)) {
        Alarm a;
        std::memcpy(&a, data.data() + i, sizeof(a));
        if (data[i + offsetof(Alarm, mEnabled)] > 1 || data[i + offsetof(Alarm, mVib)] > 1
            || !magic_enum::enum_contains(a.mMode) || !magic_enum::enum_contains(a.mSound)
            || !magic_enum::enum_contains(a.mRing)
            || a.mHour > 23 || a.mMinute > 59 || a.mDays > 0x7F
            || a.mDay < 1 || a.mDay > 31 || a.mMonth < 1 || a.mMonth > 12)
            return false;
    }
    return true;
}

void Alarm::clockMoved(time_t seconds) {
    const auto minutes = (int32_t)((seconds + (seconds < 0 ? -30 : 30)) / 60);
    kSettings.mAlarmsChecked += minutes;
    for (auto& a : kSettings.mAlarms) {
        if (a.mEnabled && a.isTimer())
            a.mStart += minutes;
    }
}
