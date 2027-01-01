#include "core.h"
#include "power.h"
#include "secrets.h"
#include "settings.h"
#include "trace.h"
#include "watchdog.h"

#include <atomic>

#include <Arduino.h>
#include <ArduinoJson.h>
#include <NetworkClientSecure.h>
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
            ESP_LOGI("WiFi", "Connected: %s", net.mSsid);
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

// httpGet() over HTTPS: links TLS in, ~73 KB of flash. ip-api.com needs a paid key for it
constexpr bool kHttps = false;

// The body of the reply, empty if it failed. Every wait is bounded: on most cold boots the
// body never came, and WiFi stayed on for 121 s (3.35 C, ~0.93 mAh, measured 2026-11-17)
template <bool Https>
static std::string httpGet(const char* host, const char* path)
{
    constexpr uint32_t kTimeoutMs = 3000;
    std::conditional_t<Https, NetworkClientSecure, NetworkClient> client;
    if constexpr (Https)
        client.setInsecure(); // Doesn't check the certificate

    // One call without a feed, longer than a wake's limit at worst: DNS (7 s per server)
    // and connect
    Watchdog::start(30'000);
    const bool connected = client.connect(host, Https ? 443 : 80, kTimeoutMs);
    Watchdog::start();
    if (!connected)
        return {};

    // With HTTP/1.0 the reply isn't chunked, and ends when the server closes
    client.printf("GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", path, host);
    std::string reply;
    for (const uint32_t start = millis(); millis() - start < kTimeoutMs && reply.size() < 1024;) {
        while (client.available() && reply.size() < 1024)
            reply += char(client.read());
        if (!client.connected())
            break;
        Watchdog::feed();
        delay(10);
    }

    const auto headers = reply.find("\r\n\r\n");
    if (headers == reply.npos || reply.find(" 200 ") > reply.find("\r\n")) {
        ESP_LOGE("HTTP", "bad reply: %s", reply.substr(0, reply.find('\r')).c_str());
        return {};
    }
    return reply.substr(headers + 4);
}

// Only a complete reply changes anything
static bool fetchLocationTz(int16_t& minutesWest, std::optional<Gps::Data::Location>& loc)
{
    const auto body = httpGet<kHttps>("ip-api.com", "/json/?fields=lat,lon,offset");

    JsonDocument doc;
    const auto err = deserializeJson(doc, body);
    if (err || !doc["lat"].is<float>() || !doc["lon"].is<float>() || !doc["offset"].is<int>()) {
        ESP_LOGE("Geo", "bad reply (%u bytes): %s", unsigned(body.size()), err.c_str());
        return false;
    }

    loc.emplace();
    loc->mLat = doc["lat"].as<float>();
    loc->mLon = doc["lon"].as<float>();
    ESP_LOGI("Geo", "Loc %f / %f", loc->mLat, loc->mLon);

    minutesWest = doc["offset"].as<int>() / 60;
    ESP_LOGI("Geo", "minutesWest: %d", minutesWest);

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
    auto& loc = mGps.mData.mLocation;
    if (fetchLocationTz(mTime.getMinutesWest(), loc) && kSettings.mLocation.mSource != Location::Source::App)
        kSettings.mLocation.set(Location::Source::Wifi, loc->mLat, loc->mLon);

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
