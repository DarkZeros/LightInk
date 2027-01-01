#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>

// Where the watch is, for the sunrise and sunset. Kept in flash, and a record of these
// bytes for the app (docs/ble_protocol.md)
struct Location {
    // Who set it. What the app sends stays until a GPS fix: WiFi only guesses the city
    enum class Source : uint8_t { None, Default, Wifi, Gps, App };

    int32_t mLat {0}, mLon {0}; // In 0.0001 degrees (11 m)
    Source mSource {Source::None};
    uint8_t mPad[3] {};

    void set(Source source, double lat, double lon) {
        mLat = std::lround(lat * 10'000);
        mLon = std::lround(lon * 10'000);
        mSource = source;
    }
    // A fixed one to start with, while nothing else gives one
    void setDefault() {
        if (mSource == Source::None)
            set(Source::Default, 51.438412, -0.511787);
    }
    double lat() const { return mLat / 10'000.0; }
    double lon() const { return mLon / 10'000.0; }

    static bool valid(std::span<const uint8_t> data) {
        Location l;
        std::memcpy(&l, data.data(), sizeof(l));
        return l.mSource <= Source::App && std::abs(l.mLat) <= 90 * 10'000
            && std::abs(l.mLon) <= 180 * 10'000;
    }
};
static_assert(sizeof(Location) == 12);
