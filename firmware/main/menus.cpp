#include "core.h"
#include "light.h"
#include "touch.h"
#include "peripherals.h"
#include "hardware.h"
#include "settings.h"
#include "ble.h"
#include "watchdog.h"

#include <atomic>
#include <cstdio>

namespace {

// What Capture can listen for: every frequency in kSignals at any rate, and at the known ones
struct CapturePreset {
  float mFrequency;
  uint16_t mUnit; // us per bit, 0 finds it
};
std::vector<CapturePreset> capturePresets() {
  std::vector<CapturePreset> presets;
  auto add = [&](float freq, uint16_t unit) {
    for (auto& p : presets)
      if (p.mFrequency == freq && p.mUnit == unit)
        return;
    presets.push_back({freq, unit});
  };
  add(433.92f, 0);
  for (uint32_t known : {0, 1})
    for (auto& group : kSignals)
      for (auto& entry : group.mSequences)
        std::visit([&](auto& s) { add(s.mFrequency, known * s.mBitMicros); }, entry.mSequence);
  return presets;
}
RTC_DATA_ATTR uint8_t sPreset {0};

UI::Menu captureMenu(Core& core) {
  const auto presets = capturePresets();
  const auto preset = presets[sPreset % presets.size()];
  const size_t count = presets.size();
  char name[20];
  std::snprintf(name, sizeof(name), preset.mUnit ? "%.2f %uus" : "%.2f any", preset.mFrequency, preset.mUnit);
  return {"Capture", {
    UI::Action{"Listen", [&core, preset]{ core.captureSignal(preset.mFrequency, preset.mUnit); }},
    // Each press takes the next one
    UI::Action{name, [&core, count]{
      sPreset = (sPreset + 1) % count;
      core.regenerateMenus(); // For the name of the entry
    }},
    UI::Optional{[]{ return Radio::lastCapture().mFrequency > 0; },
      UI::Action{"Replay last", []{ Radio::lastCapture().replay(); }}},
    UI::Text{[] -> std::string {
      auto& last = Radio::lastCapture();
      if (!last.mFrequency)
        return "\nNothing captured";
      const char* known = last.knownName();
      return "\n" + (known ? known + std::string("\n") : "") + last.describe();
    }},
  }};
}

} // namespace

std::vector<UI::Any> buildRadios(Core& core) {
  std::vector<UI::Any> radios;
  for (auto& group : kSignals) {
    UI::Menu menu{group.mName, {}};
    for (auto& [name, seq] : group.mSequences) {
      menu.items.emplace_back(UI::Action{name, [&]{ Radio::sendSignal(seq); }});
    }
    radios.push_back(menu);
  }
  if constexpr (HW::kHasRadio)
    radios.push_back(captureMenu(core));
  return radios;
};

namespace {

// "hh:mm dd/mm" in local time, or "never"
std::string stamp(time_t utc, Time& time) {
  if (!utc)
    return "never";
  tmElements_t t;
  breakTime(utc + time.getMinutesWest() * 60, t);
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%02d:%02d %02d/%02d", t.Hour, t.Minute, t.Day, t.Month);
  return buf;
}

std::string bleStatus(Time& time) {
  auto& ble = kSettings.mBle;
  if (!ble.mPeer)
    return "\nNot paired";
  // 16 characters fit in a line
  return "\nPaired\nLast: " + std::string(magic_enum::enum_name(ble.mResult)) +
    "\nSync " + stamp(ble.mLastSync, time) +
    "\nSeen " + stamp(ble.mLastSeen, time);
}

const char* bleMessage(BleResult result) {
  switch (result) {
  case BleResult::Synced: return "Synced";
  case BleResult::Seen: return "Phone seen\nnothing new";
  case BleResult::NoPhone: return "Phone not\nfound\nIs the app\nrunning?";
  case BleResult::NeedsPair: return "Phone lost\nthe pairing\nForget phone\nand pair again";
  case BleResult::Cancelled: return "Cancelled";
  default: return "Bluetooth\nfailed";
  }
}

} // namespace

Ble::Watch Core::bleWatch() {
  return {mTime.getTimeval().tv_sec, mBattery.mCurVoltage, mBattery.mCurPercent};
}

void Core::pairPhone() {
  Cancel cancel{[this]{ return (mTouch.poll() & Touch::BACK) != 0; }};
  std::atomic<int32_t> code{-1};
  auto job = std::async(std::launch::async, [&]{
    return Ble::pair(bleWatch(), cancel, [&](uint32_t c){ code = c; });
  });
  progress("Pairing\nIn the app\ntap Pair\nBACK cancels");
  // The code comes from the radio task once the phone is found, the phone then asks
  // for it right away
  bool shown = false;
  while (job.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready) {
    if (!shown && code >= 0) {
      shown = true;
      char msg[48];
      std::snprintf(msg, sizeof(msg), "Pair code\n%03ld %03ld\nType it on\nthe phone",
                    (long)code / 1000, (long)code % 1000);
      progress(msg);
    }
  }
  const auto result = job.get();
  if (result == BleResult::Cancelled)
    kSettings.mUi.mPopup.reset();
  else if (result == BleResult::Synced)
    kSettings.mUi.popup("Paired!");
  else
    kSettings.mUi.popup(shown ? "Pairing\nfailed" : bleMessage(result));
  regenerateMenus();
}

void Core::syncPhone() {
  auto result = BleResult::Failed;
  bool changed = false;
  runCancellable("Syncing\nBACK cancels", [&](const Cancel& cancel) {
    result = Ble::syncNow(bleWatch(), cancel, changed);
  });
  if (result != BleResult::Cancelled)
    kSettings.mUi.popup(bleMessage(result));
  if (changed)
    regenerateMenus();
}

void Core::captureSignal(float freq, uint16_t unit) {
  char msg[64];
  std::snprintf(msg, sizeof(msg), "%.2f MHz\nPress the\nremote now\nBACK cancels", freq);
  // Not runCancellable(): the display is on the same SPI bus, so it has to finish first
  progress(msg);
  const auto result = Radio::capture(freq, unit, Cancel{[this]{ return (mTouch.poll() & Touch::BACK) != 0; }});
  using enum Radio::CaptureResult;
  auto& ui = kSettings.mUi;
  switch (result) {
  case Ok: {
    auto& last = Radio::lastCapture();
    const char* known = last.knownName();
    ui.popup((known ? known + std::string("\n") : "") + last.describe());
    break;
  }
  case NoSignal: ui.popup("No signal"); break;
  case Unclear: ui.popup("Signal seen\nbut not clear\nTry closer"); break;
  case Cancelled: ui.mPopup.reset(); break;
  case Failed: ui.popup("Radio\nfailed"); break;
  }
}

UI::Any Core::generateMenus() {
  std::vector<UI::Any> alarms;
  alarms.reserve(kSettings.mAlarms.size());
  for (auto& alarm : kSettings.mAlarms) {
    alarms.emplace_back(UI::AlarmEdit{"Alarm " + std::to_string(alarms.size() + 1), alarm, mTime, [this, &alarm]{
      mTasks.emplace_back(std::async(std::launch::async, Beep::previewAlarm, alarm.mSound));
    }});
  }

  return UI::Menu{"Main Menu", {
    UI::Menu{"Clock", {
      UI::DateTime{"Set DateTime", mTime},
      UI::Indent{1, {
        UI::Number{"UTC",
          []{ return kSettings.mTime.mMinutesWest / 60;},
          [](int v){ auto& west = kSettings.mTime.mMinutesWest;
                    west = std::clamp<int16_t>(west + v * 60, -12 * 60, 14 * 60);}
        },
      }},
      UI::Menu{"Calibration", {
        UI::Action{"Sync", [&]{ mTime.calUpdate(); }},
        UI::Action{"Reset", [&]{ mTime.calReset(); }},
        UI::Text{[&] -> std::string {
          if (!kSettings.mTime.mSync)
            return "\n Not calibrated\n Set Date/Time\n then press Sync";
          auto& sync = *kSettings.mTime.mSync;
          tmElements_t last;
          breakTime(sync.mTime.tv_sec, last);
          char lastTime[32];
          std::sprintf(lastTime, "\n  %02d:%02d:%02d\n  %02d/%02d/%04d", last.Hour, last.Minute, last.Second, last.Day, last.Month, last.Year + 1970);
          auto elapsed = mTime.getTimeval().tv_sec - sync.mTime.tv_sec;
          auto actuallyElapsed = elapsed - kSettings.mTime.mSync->mDrift.tv_sec;
          bool megasec = actuallyElapsed > 1'000'000;
          char ppm[10];
          std::sprintf(ppm, "%+.2f", mTime.getPpm());

          return "\n Last sync on:" + std::string(lastTime) +
            "\n Err: " + std::to_string(kSettings.mTime.mSync->mDrift.tv_sec) +
            "/" + std::to_string(actuallyElapsed / (megasec ? 1'000'000 : 1)) + (megasec ? "M" : "") +
            "\n PPM:" + std::string(ppm) +
            "\n Cal:" + std::to_string(kSettings.mTime.mCalibration);
        }},
      }},
      UI::Menu{"Hour Beep", {
        UI::Bool{"Beep", kSettings.mHourly.mBeep },
        // Each press takes the next sound and plays it, as it would sound at this hour
        UI::Optional{kSettings.mHourly.mBeep, UI::Indent{1, {
          UI::Action{std::string(magic_enum::enum_name(kSettings.mHourly.mSound)), [&]{
            auto& sound = kSettings.mHourly.mSound;
            const auto count = magic_enum::enum_count<Beep::Sound>();
            sound = magic_enum::enum_value<Beep::Sound>((magic_enum::enum_index(sound).value_or(0) + 1) % count);
            mTasks.emplace_back(std::async(std::launch::async, Beep::preview, mNow.Hour));
            regenerateMenus(); // For the name of the entry
          }},
        }}},
        UI::Bool{"Vibrate", kSettings.mHourly.mVib },
        UI::NumberRange<int8_t>{"First Hour", kSettings.mHourly.mFirst, {0, 24} },
        UI::NumberRange<int8_t>{"Last Hour", kSettings.mHourly.mLast, {0, 24} },
      }},
      UI::Menu{"Alarms", std::move(alarms)},
      UI::Action{"NTP", [&]{ NTPSync(); }},
      UI::Action{(HW::kHasGps ? (mGps.isOn() ? "GPS Off" : "GPS resync") : "No GPS"), [&]{
        if constexpr (!HW::kHasGps) {
          return;
        }
        if (mGps.isOn()) {
          mGps.off();
          mGps.mData.mLocation = Gps::Data::Location{.mLat=51.438412, .mLon=-0.511787};
        } else {
          mGps.mData.mLocation.reset();
          mGps.on();
        }
        regenerateMenus();
      }},
    }},
    UI::Menu{"Watchface", {
      UI::Loop<uint8_t>{"Style", kSettings.mWatchface.mType, 2},

      UI::Bool{"DEBUG MODE", kSettings.mWatchface.mDebug},

      UI::Bool{"Show Battery %", kSettings.mWatchface.mConfig.mBattery},
      UI::Bool{"Moon Phases", kSettings.mWatchface.mConfig.mMoon},
      UI::Bool{"Sunset/Sunrise", kSettings.mWatchface.mConfig.mSun},
      UI::Bool{"Tides", kSettings.mWatchface.mConfig.mTides},
    }},
    UI::Menu{"Display", {
      UI::Bool{"Invert", kSettings.mDisplay.mInvert },
      UI::Bool{"Border", kSettings.mDisplay.mDarkBorder },
      UI::Bool{"Flip 180", kSettings.mDisplay.mFlip},
      UI::Loop<DisplayMode>{"Menu Lut", kSettings.mDisplay.mMenuLut },
      UI::Loop<DisplayMode>{"Watch Lut", kSettings.mDisplay.mWatchLut },
    }},
    UI::Menu{"Power", {
      UI::Bool{"Night (0-6am)", kSettings.mPower.mNight },
      UI::Bool{"Auto (<25%)", kSettings.mPower.mAuto },
      UI::Bool{"Low Voltage", kSettings.mPower.mLowVoltage },
    }},
    UI::Menu{"Touch", {
      UI::Bool{"Haptic", kSettings.mTouch.mHaptic},
      UI::Bool{"Beep", kSettings.mTouch.mBeep},
      UI::NumberRange<int8_t>{"Sensitivity", kSettings.mTouch.mSensitivity, {40, 80}},
      UI::Loop<MeasureRate>{"Menu Rate", kSettings.mTouch.mRate[0]},
      UI::Loop<MeasureRate>{"Watch Rate", kSettings.mTouch.mRate[1]},
    }},
    UI::Menu{"Bluetooth", {
      // One entry: pairing again starts from a clean state on both sides
      kSettings.mBle.mPeer
        ? UI::Action{"Forget phone", [&]{
            Ble::forget();
            kSettings.mUi.popup("Phone\nforgotten\nForget the\nwatch in the\napp as well");
            regenerateMenus();
          }}
        : UI::Action{"Pair phone", [&]{ pairPhone(); }},
      UI::Optional{[]{ return kSettings.mBle.mPeer.has_value(); },
        UI::Action{"Sync now", [&]{ syncPhone(); }}},
      UI::Loop<SyncEvery>{"Auto", kSettings.mBle.mEvery},
      UI::Text{[&]{ return bleStatus(mTime); }},
    }},
    UI::Menu{"Radio", buildRadios(*this)},
    UI::Menu{"Test", {
      UI::Action{"Vib 2x75ms", [&]{
        mTasks.emplace_back(std::async(std::launch::async, []{
          Peripherals::vibrator(std::vector<int>{75,75,75});
        }));
      }},
      UI::Action{"Vib 200ms", [&]{
        mTasks.emplace_back(std::async(std::launch::async, []{
          Peripherals::vibrator(std::vector<int>{200});
        }));
      }},
      UI::Action{"Beep", [&]{
        mTasks.emplace_back(std::async(std::launch::async, Beep::preview, mNow.Hour));
      }},
      UI::Action{"Tetris Sound", [&]{
        runCancellable("Playing Tetris\nBACK to cancel", Peripherals::tetris);
      }},
      UI::Action{"Lora Start Rcv", [&]{
        mTasks.emplace_back(std::async(std::launch::async, [&]{
          mRadio.startReceive();
        }));
      }},
      UI::Action{"Light toggle", [&]{
        mTasks.emplace_back(std::async(std::launch::async, []{
          Light::toggle();
        }));
      }},
      UI::Action{"Display Restore", [&]{
        auto oldMode = mDisplay.getRefreshMode();
        // mDisplay.setRefreshMode(DisplayMode::REPAIR);
        bool inverted = false;
        while (true) {
          Watchdog::feed(); // Runs until a touch, a frame at a time
          mDisplay.setInverted(inverted = !inverted);
          // Write some random patterns
          for (int16_t y = 0; y < mDisplay.height(); y++) {
            for (int16_t x = 0; x < mDisplay.width(); x++) {
              // Random black or white
              mDisplay.drawPixel(x, y, random(2));
            }
          }
          mDisplay.writeAllAndRefresh();
          if (mTouch.poll() != Touch::Btn::NONE)
            break;
        }
        mDisplay.setRefreshMode(oldMode);
      }},
      UI::Action{"Parallel All", [&]{
        runCancellable("Parallel test\nBACK to cancel", [](const Cancel& cancel){
          auto vibrate = std::async(std::launch::async, [&]{
            for (auto i=0; i<10 && !cancel; i++) {
              delay(1300);
              Peripherals::vibrator(std::vector<int>{70});
            }
          });
          auto light = std::async(std::launch::async, [&]{
            for (auto i=0; i<30 && !cancel; i++) {
              delay(1000);
              Light::toggle();
            }
            Light::off();
          });
          Peripherals::tetris(cancel);
        });
      }},
    }},
    UI::Menu{"Test2", {
      UI::Name{"Battery V "+std::to_string(mBattery.mCurVoltage)},
    }},
  }};
};
