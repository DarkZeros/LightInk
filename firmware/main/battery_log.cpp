#include "battery_log.h"

#if CONFIG_LIGHTINK_BATTERY_LOG

#include "battery.h"
#include "power.h"
#include "settings.h"

#include "esp_partition.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"

#include <algorithm>
#include <utility>

namespace BatteryLog {

RTC_DATA_ATTR uint16_t sEntries[kMax]{};
RTC_DATA_ATTR uint8_t sCount{0};

void save(time_t now) {
    static RTC_DATA_ATTR time_t sSaved{0};
    static RTC_DATA_ATTR uint32_t sAwakeMs{0};
    sAwakeMs += esp_timer_get_time() / 1000;
    if (now >= sSaved && now - sSaved < 3500 && sCount < kMax - 10)
        return;
    sSaved = now;

    struct Record {
        uint32_t mMagic{0xBA77'2001};
        uint32_t mTime{};
        uint16_t mAverage{};   // Battery mV shown
        uint16_t mAwake[2]{};  // Raw in this full wake, at each rail
        uint16_t mCount{};
        uint16_t mEntries[kMax]{};
        uint32_t mAwakeMs{};   // In full wakes since the last record
    } record;
    constexpr size_t kSlot = 512;
    static_assert(sizeof(Record) <= kSlot);
    record.mTime = now;
    record.mAverage = kSettings.mBattery.voltage();
    record.mCount = sCount;
    std::copy_n(sEntries, sCount, record.mEntries);
    record.mAwakeMs = std::exchange(sAwakeMs, 0);
    sCount = 0;

    esp_rom_delay_us(5000); // The rail falls after the refresh of this wake
    record.mAwake[0] = Battery::raw();
    const Power::Lock lock{Power::Flag::Flash}; // Flash writes need the high rail
    esp_rom_delay_us(3000);
    record.mAwake[1] = Battery::raw();

    const auto* part = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr);
    for (size_t at = 0; at < part->size; at += kSlot) {
        uint32_t magic;
        esp_partition_read(part, at, &magic, sizeof(magic));
        if (magic == 0xFFFF'FFFF) { // Erased
            esp_partition_write(part, at, &record, sizeof(record));
            break;
        }
    }
}

} // namespace BatteryLog

#endif
