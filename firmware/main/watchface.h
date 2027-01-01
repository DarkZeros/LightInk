#pragma once

#include "display.h"
#include "battery.h"
#include "time.h"
#include <TimeLib.h>
#include "ui.h"

static constexpr auto kMaxWatchfaceStorage = 320u;

// Battery % text (default 6x8 font) and its byte aligned area
static constexpr uint8_t kBatteryX = 85, kBatteryY = 105;
static constexpr Rect kBatteryRect{72, 102, 48, 14};

struct WatchfaceSettings {
    uint8_t mType {0}; // Watchface type selected from the presets
    bool mDebug {false};

    // Minute digits, drawn once per watchface and written by the app and the deep sleep
    // wake stub. Only the units glyphs 0-9 are kept: the tens digit is the same glyph in
    // another place (updateCache() checks it), so its bytes are the units ones shifted
    // to the tens' byte alignment, see decimal()
    struct {
        // Watchface, invalidates cache if changes (the flip is done by the controller)
        bool mDone : 1 {false};
        uint8_t mType : 2 {0};

        Rect mUnits {};   // Byte aligned areas of the two digits
        Rect mDecimal {};
        uint8_t mDecimalBit {0}; // Where a tens row starts in a units glyph row, in bits
        uint8_t mGlyphs[kMaxWatchfaceStorage * 10]{};

        const uint8_t* units(uint8_t d) const { return mGlyphs + mUnits.size() * d; }

        // Tens digit d into out (mDecimal.size() bytes). Inlined: the wake stub runs it
        [[gnu::always_inline]] inline void decimal(uint8_t d, uint8_t* out) const {
            const uint8_t uw = mUnits.w / 8, dw = mDecimal.w / 8;
            const uint8_t skip = mDecimalBit / 8, bit = mDecimalBit % 8;
            const uint8_t* row = mGlyphs + uw * mUnits.h * d;
            for (uint8_t y = 0; y < mDecimal.h; y++, row += uw) {
                for (uint8_t k = 0, i = skip; k < dw; k++, i++) {
                    const uint8_t next = i + 1 < uw ? row[i + 1] : 0;
                    *out++ = (row[i] << bit) | (next >> (8 - bit));
                }
            }
        }
    } mCache;

    static constexpr uint16_t kNoBattery = 0xFFFF;

    // Store information about the last draw, the most important one is
    // if the draw was valid or not, there is 128 bytes for extra data for the watchfaces
    struct {
        bool mValid{false}; // If the last draw was a watchface
        uint8_t mMinuteU[2]{}, mMinuteD{}; // Front and back buffers for Units
        uint16_t mBattery{kNoBattery}; // Percent shown in kBatteryRect, the wake stub updates it
        uint8_t mStore[128]{}; // Scratch data the Watchfaces want to store
    } mLastDraw;

    // The options of each watchface, its menu() shows them. Here because they live in RTC
    // memory with the rest: one not in use keeps its options
    struct {
        bool mBattery {true};
        bool mMoon {true};
        bool mSun {true};
        bool mTides {false};
    } mDefault;
    struct {
        bool mBattery {false}; // Icon
    } mPapier;
};

class Core;
class Settings;

/* This class handles the Draw of the display watchface
 * in an optimal way, caching elements to avoid redrawing
 */
class Watchface {
protected:
    // The watchface can access anything const
    struct {
        const Settings& mConst;
        WatchfaceSettings& mWatchface;
    } mSettings;
    const Core& mCore;
    Display& mDisplay;

    // Needs to implement minute uni/dec draw & return Rect coordinates. drawD(d) must
    // draw what drawU(d) does, moved by rectD() - rectU() (same size): one set of glyphs
    // serves both
    virtual void drawU(uint8_t d) {};
    virtual void drawD(uint8_t d) {};
    virtual Rect rectU() {return {0,0,0,0};};
    virtual Rect rectD() {return {0,0,0,0};};

    // Can optionally implement Other element drawing based & return vect of rect
    virtual std::vector<Rect> render() { return {}; }

    constexpr static uint8_t mainColor = 0xFF;
    constexpr static uint8_t backColor = 0x0;

public:
    explicit Watchface(
        const Settings& settings,
        WatchfaceSettings& watchSet,
        const Core& core,
        Display& display)
    : mSettings{settings, watchSet}
    , mCore(core)
    , mDisplay(display)
    {}

    // The Watchface menu: the common entries, then the ones of the style in use
    static UI::Any menu(WatchfaceSettings& settings);

    void draw();
    void updateCache();
};