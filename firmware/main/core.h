#pragma once

#include <atomic>
#include <functional>
#include <future>
#include <string_view>
#include <vector>

#include "spi.h"
#include "gps.h"
#include "radio.h"
#include "display.h"
#include "watchface.h"
#include "battery.h"
#include "secrets.h"
#include "touch.h"
#include "ui.h"
#include "secrets.h"
#include "time.h"
#include "task.h"

/* This is the primary class of the project.
 * It has the entry point from deepsleep as well as all
 * the code that handles the setup/menus/misc.
 */
class Core {
    std::vector<std::future<void>> mTasks;

public:
    Core();

    void handleTouch();
    void draw();
    // Popup for blocking work, drawn right away. The final message goes through
    // kSettings.mUi.popup() instead: the draw at the end of the wake shows it
    void progress(std::string_view msg);
    // Shows msg while job runs in the background, BACK sets its Cancel (seen the next
    // time the job checks it), or any of `buttons`. Returns with the popup removed once
    // the job has ended, true if it was cancelled
    bool runCancellable(std::string_view msg, std::function<void(const Cancel&)> job,
                        int buttons = Touch::BACK);
    const UI::Any& findUi();
    UI::Any generateMenus();
    void regenerateMenus() { mUi.emplace(generateMenus()); };
    void setNextUpdate(uint32_t seconds); // The soonest one counts, any task can call it
    void finishTasks();
    void ringAlarms();

    bool NTPSync();
    void bootSync();
    // Bluetooth menu flows, blocking, BACK cancels
    void pairPhone();
    void syncPhone();
    // Radio menu: listens for a remote on this frequency (MHz) and rate (us per bit, 0 if
    // it isn't known), blocking, BACK cancels
    void captureSignal(float freq, uint16_t unit);
    Ble::Watch bleWatch() const;

    Time mTime;
    Battery mBattery;
    const bool mFirstTimeBoot;
    Spi mSpi;
    Radio mRadio;
    Display mDisplay;
    Gps mGps;
    Touch mTouch;

    const tmElements_t& mNow;
    std::optional<UI::Any> mUi; // Built when a menu is open, findUi(): not on the watchface

    static constexpr uint32_t kNoUpdate = UINT32_MAX;
    std::atomic<uint32_t> mNextUpdate {kNoUpdate}; // Seconds until the next full wake
};
