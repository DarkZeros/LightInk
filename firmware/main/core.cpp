
#include <atomic>
#include <cstring>

#include <fmt/format.h>

#include "driver/rtc_io.h"
#include "soc/gpio_periph.h"
#include "soc/io_mux_reg.h"
#include "esp32-hal.h"

#include "core.h"
#include "deep_sleep.h"
#include "power.h"
#include "light.h"
#include "touch.h"
#include "peripherals.h"
#include "hardware.h"
#include "settings.h"
#include "trace.h"
#include "settings_table.h"
#include "watchdog.h"

#include "watchface_default.h"
#include "watchface_eclipse.h"

RTC_DATA_ATTR Settings kSettings;

// Below 10% the radio's current peaks aren't worth the risk, the phone can wait
constexpr uint16_t kBleMinBattery = 100;

// When the cold boot's sync (bootSync()) starts by itself with enough battery, 0 once it
// started. Dismissing the reset popup starts it before
static RTC_DATA_ATTR time_t sBootSyncAt {0};
constexpr time_t kBootSyncWait = 4 * 60; // Night wakes are 5 minutes apart
constexpr uint16_t kBootSyncMinBattery = 200; // In 0.1%

// IDF reports every pending cause as a mask, we act on one: same priority as the
// esp_sleep_get_wakeup_cause() this replaces, for the sources we arm
static esp_sleep_wakeup_cause_t wakeupCause() {
    const auto causes = esp_sleep_get_wakeup_causes();
    for (const auto cause : {ESP_SLEEP_WAKEUP_TIMER, ESP_SLEEP_WAKEUP_EXT1, ESP_SLEEP_WAKEUP_TOUCHPAD}) {
        if (causes & BIT(cause))
            return cause;
    }
    return ESP_SLEEP_WAKEUP_UNDEFINED;
}

// Where the last crash happened: written by the panic handler, kept over its reset
static RTC_NOINIT_ATTR struct {
    uint32_t mMagic;
    uint32_t mPc;
    char mReason[24];
    uint32_t mDepth;
    uint32_t mBacktrace[8];
} sCrash;
constexpr uint32_t kCrashMagic = 0xC4A5'0001;

// Installed before app_main(), a crash anywhere in the wake is recorded. Arduino calls it
// through the esp_panic_handler wrap (main/CMakeLists.txt), the cache is on again by then
[[maybe_unused]] static const bool sCrashHook = [] {
    set_arduino_panic_handler([](arduino_panic_info_t* info, void*) {
        sCrash.mPc = uint32_t(info->pc);
        std::strncpy(sCrash.mReason, info->reason ? info->reason : "", sizeof(sCrash.mReason) - 1);
        sCrash.mReason[sizeof(sCrash.mReason) - 1] = '\0';
        sCrash.mDepth = std::min<uint32_t>(info->backtrace_len, std::size(sCrash.mBacktrace));
        std::copy_n(info->backtrace, sCrash.mDepth, sCrash.mBacktrace);
        sCrash.mMagic = kCrashMagic;
    }, nullptr);
    return true;
}();

// On a cold boot, says why the watch was reset
static void showResetCause() {
    const bool recorded = sCrash.mMagic == kCrashMagic;
    sCrash.mMagic = 0; // Shown once
    char cause[24];
    switch (const auto reason = esp_reset_reason()) {
    case ESP_RST_PANIC:
        if (!recorded) {
            std::strcpy(cause, "crash");
            break;
        }
        // The PC for the popup, the backtrace for addr2line in the log
        std::snprintf(cause, sizeof(cause), "crash %08lx", (unsigned long)sCrash.mPc);
        char trace[sizeof(sCrash.mBacktrace) / 4 * 11 + 1];
        trace[0] = '\0';
        for (uint32_t i = 0, at = 0; i < sCrash.mDepth; i++)
            at += std::snprintf(trace + at, sizeof(trace) - at, " 0x%08lx", (unsigned long)sCrash.mBacktrace[i]);
        ESP_LOGE("boot", "Crash: %s, backtrace%s", sCrash.mReason, trace);
        break;
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: std::strcpy(cause, "watchdog"); break;
    case ESP_RST_BROWNOUT: std::strcpy(cause, "brownout"); break;
    case ESP_RST_POWERON: std::strcpy(cause, "power on"); break; // A drained battery too
    case ESP_RST_SW: std::strcpy(cause, "restart"); break;
    default: std::snprintf(cause, sizeof(cause), "reason %d", int(reason)); break;
    }
    ESP_LOGE("boot", "Reset due to %s", cause);
    char msg[48];
    std::snprintf(msg, sizeof(msg), "Reset due to\n%s", cause);
    kSettings.mUi.popup(msg);
}

extern const esp_sleep_wakeup_cause_t wakeup_reason = Trace::wakeCause(wakeupCause());

Core::Core()
: mTime{kSettings.mTime}
, mBattery{kSettings.mBattery}
, mFirstTimeBoot{[&]{
    static RTC_DATA_ATTR bool sDone = false;
    if (sDone)
        return false;
    sDone = true;

    // Set all GPIOs to input that we are not using to avoid leaking power
    // This is NEEDED
    for (int i = 0; i < GPIO_NUM_MAX; i++) {
        if ((HW::kKeepGpios >> i) & 0b1)
            continue;
        // ESP_LOGE("", "%d input", i);
        pinMode(i, INPUT);
        PIN_INPUT_DISABLE(GPIO_PIN_MUX_REG[i]); // See app_main()
    }

    // For some reason, seems to be enabled on first boot
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);

    // We can´t select the Power value, just cycle trough it once to set it off
    {
        const auto _ = Power::Lock(Power::Flag::Display);
        Light::off();
    }
    
    // reset calibration to the ESP32
    mTime.calReset();
    mTime.getMinutesWest() = 60; // Default zone +1

    // Settings and the phone pairing saved in flash survive resets and flashing
    SettingsTable::load();
    mTime.calSet(); // The stored calibration, if any
    mTime.readTime();
    kSettings.mAlarmsChecked = mTime.getMinute();
    for (auto& alarm : kSettings.mAlarms)
        alarm.reset(kSettings.mAlarmsChecked);
    Ble::load();

    // This boot's reading used the wrong rail scale, the next wake starts the average
    kSettings.mBattery.mVoltage = 0xFFFF;

    mGps.off();
    sBootSyncAt = mTime.getTimeval().tv_sec + kBootSyncWait;

    return true;
}()}
, mSpi{}
, mDisplay{}
, mTouch{kSettings.mTouch}
, mNow{mTime.getElements()}
, mUi{generateMenus()}
{
    // Location may have been obtained by other means (NTP), GPS is not needed anymore
    if (HW::kHasGps && mGps.isOn() && mGps.mData.mLocation)
        mGps.off();

    // Check GPS on a background task
    if (HW::kHasGps && mGps.isOn() && !mGps.mData.mLocation) {
        mTasks.emplace_back(std::async(std::launch::async, [&]{
            mGps.read();
            if (const auto& datetime = mGps.mData.mDateTime) {
                mTime.setTime(datetime->mElements, true);
                // Roughtly adjust the centiseconds
                mTime.adjustTime(timeval{.tv_sec=0, .tv_usec=datetime->mCentiSeconds * 10'000});
            }
            if (mGps.mData.mLocation || mGps.mData.mTimeOn >= Gps::kMaxTimeGpsOn) {
                mGps.off();
            } else {
                // Check every 10s the GPS. Uses 20mA power.
                // Pprefer to waste a few ms the ESP32 on, to early exit
                // Never have the GPS on more than 1 minute if it does not Adquire
                setNextUpdate(10);
                mGps.mData.mTimeOn = mGps.mData.mTimeOn.value_or(std::chrono::seconds(0)) + Gps::kGpsUpdateRate;
            }
        }));
    }

    const bool bootSyncPending = sBootSyncAt;

    // Wake up reason affects how to proceed
    ESP_LOGE("boot","reason %d", wakeup_reason);
    switch (wakeup_reason) {
    case ESP_SLEEP_WAKEUP_TOUCHPAD: { // Touch!
        handleTouch();
    } break;
    case ESP_SLEEP_WAKEUP_TIMER: // Internal Timer
        // Check watchdog -> reset to watchFace. The menu's popup goes with it, one on
        // the watchface stays until a button dismisses it
        if (kSettings.mTouchWatchDog && kSettings.mUi.mDepth >= 0) {
            kSettings.mUi.mDepth = -1; // Reset to watchFace
            kSettings.mUi.mPopup.reset();
        }
        kSettings.mTouchWatchDog = true;
        if (bootSyncPending && mTime.getTimeval().tv_sec >= sBootSyncAt
            && mBattery.mCurPercent >= kBootSyncMinBattery)
            bootSync();
        break;
    case ESP_SLEEP_WAKEUP_EXT1: // LoRa packet, mRadio has read it
        ESP_LOGE("lora", "ext1 wakeup");
        break;
    default: // First time boot!
        ESP_LOGE("", "boot %lu unkown wakeup reason %d", micros(), wakeup_reason);
        showResetCause();
        break;
    }

    ringAlarms();

    // Bluetooth sync with the phone, on timer wakes only (the hourly full wake, or the
    // wakes nextSyncIn() schedules): a touch answers at once. It runs before the draw
    // (~0.3-0.8 s, 1.8 s at most), so the frame and the hour beep use the app's changes.
    // Not before the boot sync has set the clock, nor in its wake
    const auto now = mTime.getTimeval().tv_sec;
    if (wakeup_reason == ESP_SLEEP_WAKEUP_TIMER && !bootSyncPending && mBattery.mCurPercent >= kBleMinBattery
        && Ble::due(now) && Ble::autoSync(bleWatch()))
        kSettings.mWatchface.mLastDraw.mValid = false; // A full frame with the new settings

    // Re-set up the touch if settings have changed
    mTouch.setUp(kSettings.mUi.mDepth < 0);

    // Beep conditions
    const bool hourUpdate = mNow.Minute == 0 && mNow.Second == 0 && wakeup_reason == ESP_SLEEP_WAKEUP_TIMER;
    if (hourUpdate
        && mNow.Hour >= kSettings.mHourly.mFirst
        && mNow.Hour <= kSettings.mHourly.mLast)
    {
        if (kSettings.mHourly.mBeep) {
            mTasks.emplace_back(std::async(std::launch::async, Beep::hourlyBeep, mNow.Hour));
        }
        if (kSettings.mHourly.mVib) {
            mTasks.emplace_back(std::async(std::launch::async, []{
                Peripherals::vibrator({50, 75, 50});
            }));
        }
    }

    draw();

    // Auto sync under an hour needs full wakes of its own, the wake stub doesn't sync.
    // Not at night or on a low battery, where the sync wouldn't run anyway
    if (mBattery.mCurPercent >= kBleMinBattery && !(kSettings.mPower.mNight && mNow.Hour < 7)) {
        if (const auto in = Ble::nextSyncIn(now))
            setNextUpdate(*in);
    }

    // Finish pending tasks, then setup touch
    finishTasks();
    mTouch.enable();

    // Settings to flash, at most hourly and only if changed: a time compare otherwise
    SettingsTable::save(mTime.getTimeval().tv_sec);

    // The sleep is counted from mNow, but the timer only starts at esp_deep_sleep_start():
    // read the time again so what this wake took (draw, BLE, hour beep, ...) isn't added
    // to every wake after it. From a second late the hourly wake misses XX:00:00 and its beep
    mTime.readTime();

    // An alarm that came due during this wake rings in the next one, right away
    for (const auto& alarm : kSettings.mAlarms) {
        if (const auto at = alarm.next(kSettings.mAlarmsChecked, mTime.getMinutesWest()))
            setNextUpdate(std::max<time_t>(time_t(*at) * 60 - mTime.getTimeval().tv_sec, 1));
    }

    // Calculate stepsize based on battery level or on battery save mode
    const auto stepSize = [&] {
        if (kSettings.mPower.mNight && mNow.Hour < 7)
            return 5;
        if (!kSettings.mPower.mAuto)
            return 1;
        if (mBattery.mCurPercent < 100) {
            return 5;
        } else if (mBattery.mCurPercent < 200) {
            return 4;
        } else if (mBattery.mCurPercent < 250) {
            return 2;
        }
        return 1;
    }();

    // Calc next full wake (alarms/NextUpdates) and how much to sleep
    auto nextFullWake = 60; // Never past the hourly full wake (hour beep, ...)
    auto secondsWait = 60 - mNow.Second;
    if (const uint32_t next = mNextUpdate; next != kNoUpdate) {
        const int seconds = std::clamp<uint32_t>(next, 1, 3600);
        // Within this minute a wake of its own, later at the start of the minute it is in
        nextFullWake = std::min(nextFullWake, mNow.Minute + std::max(1, (mNow.Second + seconds) / 60));
        secondsWait = std::min(secondsWait, seconds);
        ESP_LOGE("Early Wake", "minute %d seconds %d", nextFullWake, secondsWait);
    }
    auto firstMinutesSleep = stepSize - mNow.Minute % stepSize;
    const auto nextPartialWake = firstMinutesSleep + mNow.Minute;
    // In case the step overflows, we need to chop it, and wake up earlier
    // kDSState.minutes will be exactly 0 after this trim
    if (nextPartialWake > nextFullWake)
        firstMinutesSleep -= nextPartialWake - nextFullWake;

    // ESP_LOGE("", "nextFullWake %d firstMinutesSleep %d nextPartialWake %d", nextFullWake, firstMinutesSleep, nextPartialWake);
    if constexpr (HW::kHasRadio) {
        if (Radio::isListening())
            esp_sleep_enable_ext1_wakeup(1ULL << HW::Lora::Dio1, ESP_EXT1_WAKEUP_ANY_HIGH);
        // Hold some pins to some values to avoid leaking current
        Power::hold((gpio_num_t)HW::Lora::Cs, true);
    }

    // We can only run wakeupstub when on watchface mode
    if (kSettings.mUi.mDepth < 0) {
        // The stub would draw the minutes over a popup: full boots until it's dismissed
        const bool stub = !kSettings.mUi.mPopup;
        kDSState.currentMinutes = mNow.Minute + firstMinutesSleep;
        kDSState.minutes = nextFullWake - mNow.Minute - firstMinutesSleep;
        // ESP_LOGE("", "min %d step %d wait %ld", kDSState.minutes, stepSize, kDSState.updateWait);
        kDSState.stepSize = stepSize;
        // With no minute left for it to draw, the stub only handles the light button
        esp_set_deep_sleep_wake_stub(stub ? &wake_stub_deepsleep : NULL);
        if (stub && kDSState.minutes > 0) {
            // BUSY wakes us through ext1, it works with RTC_PERIPH off unlike ext0. Only
            // set up the pin here, the wake stub arms ext1 itself while the display
            // refreshes. RTC_PERIPH is off, so the hold is what keeps the pad configured.
            if constexpr (HW::kHasDisplayBusyWake) {
                constexpr auto busy = (gpio_num_t)HW::Display::Busy;
                rtc_gpio_init(busy);
                rtc_gpio_set_direction(busy, RTC_GPIO_MODE_INPUT_ONLY);
                Power::hold(busy, true);
                kDSState.busyWakePin = BIT(rtc_io_number_get(busy));
                kDSState.radioWakePin = HW::kHasRadio && Radio::isListening()
                    ? BIT(rtc_io_number_get((gpio_num_t)HW::Lora::Dio1)) : 0;
            }
        }
        const auto nextMinute = secondsWait * 1'000'000 - mTime.getTimeval().tv_usec;
        esp_sleep_enable_timer_wakeup(nextMinute + (firstMinutesSleep - 1) * 60'000'000);
    } else {
        // Disable the wake stub and count a fix time, or up to an earlier update
        esp_set_deep_sleep_wake_stub(NULL);
        int32_t wait = 10'000'000;
        if (const uint32_t next = mNextUpdate; next < 10)
            wait = std::max<int>(next, 1) * 1'000'000 - mTime.getTimeval().tv_usec;
        esp_sleep_enable_timer_wakeup(wait);
    }

    // Who is setting this to ON manually ?? Display + LightSleep?
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_AUTO);

    mTouch.clear(); // Clear the mask just before entering the sleep

    Trace::sleep();
    esp_deep_sleep_disable_rom_logging();
    Watchdog::feed(); // The next wake starts from zero, with or without the stub
    esp_deep_sleep_start();
    ESP_LOGE("deepSleep", "never reach!");
}

// The only place that puts a frame on the panel: elements just draw into the buffer.
// Hibernates after the refresh, the analog must not stay on while tasks run. Can run
// more than once per wake, display settings may have changed since the last one
void Core::draw() {
    mDisplay.wake();

    const auto& disp = kSettings.mDisplay;
    mDisplay.setFlip(disp.mFlip);
    mDisplay.setDarkBorder(disp.mDarkBorder ^ disp.mInvert);
    mDisplay.setInverted(!disp.mInvert);
    mDisplay.setTextColor(0xFF);

    // Show watch face or menu ?
    const bool watchface = kSettings.mUi.mDepth < 0;
    auto& last = kSettings.mWatchface.mLastDraw;
    // A popup needs a full frame, and so does the frame after it to remove it
    if (kSettings.mUi.mPopup)
        last.mValid = false;
    const bool full = !watchface || !last.mValid;
    // A full frame draws everything again, but the buffer may hold an earlier frame of
    // this wake (progress()): the watchface digits have no background and would pile up
    if (full)
        mDisplay.fillScreen(0);

    if (watchface) {
        mDisplay.setRefreshMode(kSettings.mDisplay.mWatchLut);
        #define ARGS kSettings, kSettings.mWatchface, *this, mDisplay
        // Instantiate the watchface type we are using. A full frame is only drawn into
        // the buffer, a partial update it writes and refreshes by itself: it depends on
        // what it left in the display RAM
        switch(kSettings.mWatchface.mType) {
            case 0: default: DefaultWatchface(ARGS).draw(); break;
            case 1: EclipseWatchface(ARGS).draw(); break;
            // case 2: break;
            // case 3: break;
        }
        #undef ARGS
        Light::off(); // Always turn off light exiting the Menus
    } else {
        mDisplay.setRefreshMode(kSettings.mDisplay.mMenuLut);
        mDisplay.setCursor(0, 0);
        std::visit([&](const auto& e){
            if constexpr (has_render<decltype(e), Display&>::value) {
                e.render(mDisplay);
            } else {
                mDisplay.setTextSize(3);
                mDisplay.setTextColor(1, 0);
                mDisplay.println("UNIMPLEMENTED");
                mDisplay.println("PRESS BACK");
            }
        }, findUi());
    }

    if (full) {
        if (const auto& popup = kSettings.mUi.mPopup)
            UI::renderPopup(mDisplay, popup->data());
        mDisplay.writeAllAndRefresh();
        // The watchface's next partial needs this frame in the front buffer too: after a
        // partial it holds the frame before. A full refresh doesn't swap (T80)
        if (watchface && !mDisplay.lastRefreshFull())
            mDisplay.writeAll();
    }
    // The watchface redraws everything after the menus or a popup
    if (!watchface || kSettings.mUi.mPopup)
        last.mValid = false;

    mDisplay.hibernate();
}

void Core::progress(std::string_view msg) {
    kSettings.mUi.popup(msg);
    draw();
}

bool Core::runCancellable(std::string_view msg, std::function<void(const Cancel&)> job, int buttons) {
    // No polling loop here: waking every 50 ms costs power and each light sleep exit
    // and entry glitches a playing tone. The touch status latches, so the job's own
    // reads of cancel find a BACK press made while it slept
    const Cancel cancel{[this, buttons]{ return (mTouch.poll() & buttons) != 0; }};
    auto task = std::async(std::launch::async, [&]{ job(cancel); });
    progress(msg);
    task.get();
    kSettings.mUi.mPopup.reset();
    return bool(cancel);
}

// Rings the alarms that came due since the last check, one after the other
void Core::ringAlarms() {
    auto& ui = kSettings.mUi;
    const auto checked = kSettings.mAlarmsChecked;
    const auto now = std::max(checked, mTime.getMinute());
    kSettings.mAlarmsChecked = now;
    for (size_t i = 0; i < kSettings.mAlarms.size(); i++) {
        auto& alarm = kSettings.mAlarms[i];
        const auto at = alarm.next(checked, mTime.getMinutesWest());
        if (!at || *at > now)
            continue;
        alarm.fired();

        tmElements_t t;
        breakTime((time_t(*at) + mTime.getMinutesWest()) * 60, t);
        char msg[32];
        std::snprintf(msg, sizeof(msg), "%s %d\n%02d:%02d", alarm.isTimer() ? "Timer" : "Alarm",
                      int(i) + 1, t.Hour, t.Minute);

        const auto before = ui.mPopup;
        if (!alarm.silent()) {
            mTouch.setUp(false); // Any button stops it, at the faster rate of the menus
            mTouch.clear();
            const bool stopped = runCancellable(msg, [&](const Cancel& cancel) { alarm.ring(cancel); },
                                                Touch::BACK | Touch::MENU | Touch::UP | Touch::DOWN);
            mTime.readTime();
            if (stopped) {
                ui.mPopup = before; // Maybe the reset reason, not dismissed yet
                continue;
            }
        }
        // On the watchface it stays until a button dismisses it
        ui.mDepth = -1;
        ui.popup(alarm.silent() ? msg : "Missed\n" + std::string(msg));
    }
}

const UI::Any& Core::findUi() const {
    // Find current UI element in view by recursively finding deeper elements
    const UI::Any* item = &*mUi;
    for (auto i=0; i < kSettings.mUi.mDepth; i++) {
        const auto index = kSettings.mUi.mState[i];
        const UI::Any* nextItem = nullptr;
        std::visit([&](const auto& e) {
            if constexpr (has_sub<decltype(e), uint8_t>::value) {
                nextItem = e.sub(index);
            }
        }, *item);
        if (nextItem == nullptr)
            break;
        std::visit([&](const auto& e) {
            if constexpr (has_ref<decltype(e)>::value) {
                nextItem = &e.ref();
            }
        }, *nextItem);
        item = nextItem;
    }
    return *item;
}

void Core::handleTouch() {
    if (kSettings.mTouch.mHaptic)
        mTasks.emplace_back(std::async(std::launch::async, []{
            Peripherals::vibrator({25});
    }));

    // Clear WatchDog since we received a valid touch
    kSettings.mTouchWatchDog = false;

    // Convert to what button was it
    const Touch::Btn btn = Trace::touch(mTouch.readAndClear());
    ESP_LOGE("parsed", "%d, %s", btn, std::string(magic_enum::enum_name(btn)).c_str());

    auto& ui = kSettings.mUi;
    ESP_LOGE("ui", "depth%d st%d", ui.mDepth, ui.mDepth < 0 ? -1 : ui.mState[ui.mDepth]);

    // Sound feedback on the menus, and for the press that enters them
    if (kSettings.mTouch.mBeep && (ui.mDepth >= 0 ? btn != Touch::NONE : btn == Touch::MENU))
        mTasks.emplace_back(std::async(std::launch::async, Beep::beep));

    // A popup swallows the press, any button dismisses it (on the watchface as well)
    if (ui.mPopup) {
        ui.mPopup.reset();
        if (sBootSyncAt)
            bootSync();
        return;
    }

    // Button press on the watchface
    if (ui.mDepth < 0) {
        if (btn == Touch::LIGHT) {
            Light::toggle();
        } else if (btn == Touch::MENU) {
            ui.mDepth = 0;
        }
        return;
    }

    // Button press on the UI is sent to the current selected item
    const auto& item = findUi();

    // Send the touch event to the UI element to handle it, or fallback
    std::visit([&]<typename E>(const E& e) {
        if constexpr (has_button<E>::value) {
            e.button(btn);
        } else {
            // If a generic button handler is not implemented, try the specific ones
            if (btn & Touch::BACK) {
                if constexpr (has_button_back<E>::value) {
                    e.button_back();
                } else {
                    // Default option is to go back in the UI
                    ui.mDepth--;
                }
            } else if (btn & Touch::MENU) {
                if constexpr (has_button_menu<E>::value) {
                    e.button_menu();
                }
            } else {
                if constexpr (has_button_updown<E, int>::value) {
                    e.button_updown(btn == Touch::DOWN ? -1 : 1);
                }
            }
        }
    }, item);
}

void Core::finishTasks() {
    for(auto& f : mTasks)
        f.get();
    mTasks.clear();
}

void Core::setNextUpdate(uint32_t seconds)
{
    for (uint32_t next = mNextUpdate; seconds < next;)
        if (mNextUpdate.compare_exchange_weak(next, seconds))
            break;
}

#include <Arduino.h>
#include <WiFiManager.h>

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

#include "esp_sntp.h"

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

#include <HTTPClient.h>
#include <ArduinoJson.h>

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

// The part of a cold boot that waits for the reset popup: the reason is on the panel
// before WiFi and GPS load the battery
void Core::bootSync()
{
    sBootSyncAt = 0;
    const auto reset = kSettings.mUi.mPopup; // Still there if nobody dismissed it

    // Sets the time if a known WiFi is available
    NTPSync();
    if (reset) {
        char msg[128]; // popup() keeps what fits
        std::snprintf(msg, sizeof(msg), "%s\n%s", reset->data(), kSettings.mUi.mPopup->data());
        kSettings.mUi.popup(msg);
    }

    // Try to get GPS location, to setup time/location
    if constexpr (HW::kHasGps) {
        if (!mGps.mData.mLocation) {
            mGps.on();
            setNextUpdate(Gps::kGpsUpdateRate.count());
        }
    } else if (!mGps.mData.mLocation) {
        // HACK: Set a fixed location to start with, if the network gave none
        mGps.mData.mLocation = Gps::Data::Location{.mLat=51.438412, .mLon=-0.511787};
    }
}
