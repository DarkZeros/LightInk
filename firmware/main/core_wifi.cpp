#include "core.h"
#include "power.h"
#include "secrets.h"
#include "settings.h"
#include "trace.h"
#include "watchdog.h"

#include <atomic>

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiManager.h>
#include "esp_sntp.h"

// The network that answered last time is tried first: a missing entry before it costs
// its whole timeout with the radio on (2.1 s, ~176 mC of every sync, measured
// 2026-11-17 with the first entry out of range)
static RTC_DATA_ATTR int8_t sLastWifi = -1;

static bool connectWifi(uint32_t timeoutMs = 2000)
{
    constexpr uint32_t kAddressMs = 3000; // DHCP after joining, ~1 s seen
    WiFi.mode(WIFI_STA);
    Trace::wifiStarted();
    const int count = int(kWifiNetworks.size());
    const int first = sLastWifi >= 0 && sLastWifi < count ? sLastWifi : 0;
    for (int i = 0; i < count; i++) {
        const int index = (first + i) % count;
        const auto& net = kWifiNetworks[index];
        ESP_LOGI("WiFi", "Connecting to %s", net.mSsid);
        WiFi.begin(net.mSsid, net.mPswd);
        // timeoutMs to find and join the network, then more for the address: joined at
        // 1.4 s and still without one at 2 s, every network failed (seen 2026-11-19)
        const uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED
               && millis() - start < timeoutMs + (WiFi.STA.connected() ? kAddressMs : 0)) {
            Watchdog::feed();
            delay(100);
        }
        if (WiFi.status() == WL_CONNECTED) {
            ESP_LOGE("WiFi", "Connected: %s", net.mSsid);
            sLastWifi = int8_t(index);
            return true;
        }
        WiFi.disconnect(true);
        delay(100);
    }
    return false;
}

static std::atomic<bool> sntpSynced = false;
static Time* sntpTime = nullptr;

// Weak in lwip, which sets the clock itself: here it goes through setTime() like the rest
extern "C" void sntp_sync_time(struct timeval* tv)
{
    sntpTime->setTime(*tv);
    sntpSynced = true;
    Trace::ntpSynced();
}

static bool syncTime(Time& time, uint32_t timeoutMs = 5000)
{
    sntpSynced = false;
    sntpTime = &time;

    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();

    const uint32_t start = millis();

    while (!sntpSynced && (millis() - start < timeoutMs)) {
        Watchdog::feed();
        delay(100);
    }

    esp_sntp_stop();

    return sntpSynced;
}

// Every wait is bounded and only a complete reply changes anything: on most cold boots
// the body never came, getString() waited 121 s with WiFi on (3.35 C, ~0.93 mAh,
// measured 2026-11-17) and the empty parse set the timezone to UTC+0
static bool fetchLocationTz(int16_t& minutesWest, std::optional<Gps::Data::Location>& loc)
{
    constexpr uint32_t kTimeoutMs = 3000;
    HTTPClient http;
    http.setConnectTimeout(kTimeoutMs);
    http.setTimeout(kTimeoutMs);
    http.begin("http://ip-api.com/json/?fields=lat,lon,offset");

    // One call without a feed, longer than a wake's limit at worst: DNS (7 s per server),
    // connect and headers
    Watchdog::start(30'000);
    const int code = http.GET();
    Watchdog::start();
    if (code != 200) {
        ESP_LOGE("Geo", "HTTP %d", code);
        http.end();
        return false;
    }

    // The reply is ~40 bytes: read it with our own deadline, not the stream's
    const int size = http.getSize(); // -1 without Content-Length
    auto* const stream = http.getStreamPtr();
    std::string body;
    for (const uint32_t end = millis() + kTimeoutMs; millis() < end && body.size() < 512;) {
        while (stream && stream->available() && body.size() < 512)
            body += char(stream->read());
        if ((size >= 0 && int(body.size()) >= size) || !http.connected())
            break;
        Watchdog::feed();
        delay(10);
    }
    http.end();

    JsonDocument doc;
    const auto err = deserializeJson(doc, body);
    if (err || !doc["lat"].is<float>() || !doc["lon"].is<float>() || !doc["offset"].is<int>()) {
        ESP_LOGE("Geo", "bad reply (%u of %d bytes): %s", unsigned(body.size()), size, err.c_str());
        return false;
    }

    loc.emplace();
    loc->mLat = doc["lat"].as<float>();
    loc->mLon = doc["lon"].as<float>();
    ESP_LOGE("Geo", "Loc %f / %f", loc->mLat, loc->mLon);

    minutesWest = doc["offset"].as<int>() / 60;
    ESP_LOGE("Geo", "minutesWest: %d", minutesWest);

    return true;
}

bool Core::NTPSync()
{
    // Refresh before the radio is on, it is the expensive part
    progress("WiFi\nConnecting...");

    const auto powerLock = Power::Lock(Power::Flag::Wifi);
    initArduino();
    // Turn the radio off on every exit path, before powerLock drops to low voltage
    struct WifiOff { ~WifiOff() { WiFi.disconnect(true); WiFi.mode(WIFI_OFF); } } wifiOff;

    if (!connectWifi()) {
        ESP_LOGE("NTP", "WiFi failed");
        kSettings.mUi.popup("WiFi\nFailed");
        return false;
    }

    progress("WiFi connected\nNTP syncing...");

    if (!syncTime(mTime)) {
        ESP_LOGE("NTP", "NTP sync failed");
        kSettings.mUi.popup("NTP\nFailed");
        return false;
    }

    // Fetch and update GPS / Location and Timezone
    fetchLocationTz(mTime.getMinutesWest(), mGps.mData.mLocation);

    // Update time
    mTime.readTime();

    ESP_LOGI("NTP", "Sync done");
    const int west = kSettings.mTime.mMinutesWest;
    char msg[48];
    std::snprintf(msg, sizeof(msg), "NTP synced\n%02d:%02d:%02d\nUTC%+d:%02d", mNow.Hour, mNow.Minute, mNow.Second,
                  west / 60, std::abs(west % 60));
    kSettings.mUi.popup(msg);
    return true;
}
