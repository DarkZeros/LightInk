#pragma once

#include <cstdint>
#include <ctime>
#include <optional>
#include <span>
#include <type_traits>

#include "beep.h"

class Cancel;

/* An alarm. Times are whole minutes: UTC minutes since 1970 unless said otherwise.
 * The slots are kSettings.mAlarms, the core wakes for the earliest next() of them.
 * Flash and the phone app use these bytes (docs/ble_protocol.md), keep the layout.
 */
struct Alarm {
    enum class Mode : uint8_t {
        Single, // Once, on a date
        Weekly, // On some days of the week
        Timer,  // Once, a duration after it is switched on
        Repeat, // The same, over and over
    };
    // How long it rings if no button stops it
    enum class Ring : uint8_t { _10s, _30s, _1min, _5min };

    bool mEnabled {false};
    Mode mMode {Mode::Weekly};
    Beep::AlarmSound mSound {Beep::AlarmSound::Casio};
    bool mVib {true};
    Ring mRing {Ring::_1min};
    uint8_t mHour {7}, mMinute {0}; // Local time, or the duration of a Timer/Repeat
    uint8_t mDays {0b0111110};      // Weekly: one bit per day, bit 0 is Sunday
    uint8_t mDay {1}, mMonth {1}, mYear {56}; // Single: local date, the year from 1970
    uint8_t mPad {0};
    uint32_t mStart {0};            // Timer/Repeat: when it was switched on

    bool isTimer() const { return mMode == Mode::Timer || mMode == Mode::Repeat; }

    // First time it fires later than `after`, if it ever does
    std::optional<uint32_t> next(uint32_t after, int minutesWest) const;

    // A timer counts from now, its start rounded to the minute
    void enable(time_t now);
    // It went off: Single and Timer are done
    void fired();
    // From the app: its timers started on the phone, some time before this sync
    void accept(uint32_t now);
    // Cold boot: the clock stopped, a Timer is lost and a Repeat starts again
    void reset(uint32_t now);

    // Sound and vibration until cancelled or for mRing. Blocks
    void ring(const Cancel& cancel) const;
    bool silent() const { return mSound == Beep::AlarmSound::Off && !mVib; }

    // Bytes from flash or the app hold valid alarms
    static bool valid(std::span<const uint8_t> data);
    // The clock was set: what counts from it moves along
    static void clockMoved(time_t seconds);
};

static_assert(sizeof(Alarm) == 16 && std::has_unique_object_representations_v<Alarm>);
