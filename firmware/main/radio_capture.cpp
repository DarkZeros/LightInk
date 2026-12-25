#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <magic_enum.hpp>

#include "driver/gpio.h"
#include "esp_timer.h"

#include "radio.h"
#include "power.h"
#include "secrets.h"
#include "storage.h"
#include "task.h"
#include "watchdog.h"

namespace {
  RTC_DATA_ATTR Radio::Capture sCapture;
  constexpr const char* kCaptureKey = "ook"; // In flash
}

void Radio::loadCapture() {
  const auto data = Storage::read(kCaptureKey);
  if (data.size() == sizeof(sCapture) && data[0] == Capture::kVersion)
    memcpy(&sCapture, data.data(), sizeof(sCapture));
}

// The SX1262 demodulates only FSK and LoRa, but in FSK reception it reports the power in
// the channel at any time: read fast enough, that is the OOK envelope
int16_t Radio::startRssi(float freq) {
  kChip.standby(); // As beginLora()
  kChip.tcxoVoltage = kTcxoVoltage;
  // Cheap remotes are up to 75 kHz off. The bit rate isn't used, a fast one is for the
  // chip to follow the signal quickly
  if (const int16_t err = kChip.beginFSK({.frequency = RADIOLIB_UNIT_MEGA_FLT(freq), .bitRate = 100'000, .frequencyDeviation = 25'000,
                                     .receiverBandwidth = 234'300, .power = 0, .preambleLength = 16}))
    return err;
  // It must never lock on a packet: no preamble detector, and a sync word nobody sends
  uint8_t sync[] = {0x9A, 0x35, 0xC6, 0x5B, 0xA9, 0x6C, 0x53, 0x95};
  if (const int16_t err = kChip.setSyncWord(sync, sizeof(sync)))
    return err;
  if (const int16_t err = kChip.setPreambleLength(16, RADIOLIB_SX126X_GFSK_PREAMBLE_DETECT_OFF))
    return err;
  if (const int16_t err = kChip.setRxBoostedGainMode(true, false))
    return err;
  return kChip.startReceive();
}

namespace {
  // GetRssiInst without the allocations and the bus setup of RadioLib, for speed. The bus
  // has to be ours. The RSSI in -0.5 dBm, nothing if the chip hangs
  std::optional<uint8_t> readRssi() {
    constexpr auto cs = (gpio_num_t)HW::Lora::Cs, busy = (gpio_num_t)HW::Lora::Busy;
    if (gpio_get_level(busy)) {
      const int64_t start = esp_timer_get_time();
      while (gpio_get_level(busy))
        if (esp_timer_get_time() - start > 5'000)
          return {};
    }
    const uint8_t out[] = {RADIOLIB_SX126X_CMD_GET_RSSI_INST, 0, 0}; // Command, status, RSSI
    uint8_t in[sizeof(out)];
    gpio_set_level(cs, 0);
    SPI.transferBytes(out, in, sizeof(out));
    gpio_set_level(cs, 1);
    return in[2];
  }

  // The line for secrets.cpp, and what went into it
  void logCapture(std::span<const uint16_t> pulses) {
    std::string text;
    char buf[80];
    for (size_t i = 0; i < std::min<size_t>(pulses.size(), 128); i++) {
      std::snprintf(buf, sizeof(buf), " %u", pulses[i]);
      text += buf;
    }
    ESP_LOGE("capture", "%u pulses, us on/off:%s", unsigned(pulses.size()), text.c_str());
    if (!sCapture.mFrequency)
      return;
    const auto& frame = sCapture.mFrame;
    text = "constexpr uint8_t kCaptured[] = {";
    for (auto byte : frame.bytes()) {
      std::snprintf(buf, sizeof(buf), "0x%02x, ", byte);
      text += buf;
    }
    std::snprintf(buf, sizeof(buf), "};\n{\"Captured\", Signal::BasicOOK{%.2ff, %u, kCaptured, 4, %lu}},",
                  sCapture.mFrequency, frame.mUnit, (unsigned long)frame.mGap);
    ESP_LOGE("capture", "For secrets.cpp:\n%s%s", text.c_str(), buf);
  }

  // The cells of a signal as they are received: without the off ones around them
  Ook::Frame framed(size_t cells, auto&& cell) {
    size_t first = 0;
    while (first < cells && !cell(first))
      first++;
    while (cells > first && !cell(cells - 1))
      cells--;
    Ook::Frame frame;
    for (size_t i = first; i < cells; i++)
      if (!frame.push(cell(i)))
        return {};
    return frame;
  }
  Ook::Frame frameOf(const Signal::BasicOOK& s) {
    return framed(s.mSequence.size() * 8, [&](size_t i) { return (s.mSequence[i / 8] >> (7 - i % 8)) & 1; });
  }
  Ook::Frame frameOf(const Signal::FixedWidthPWM& s) {
    // The patterns have the same length
    const size_t width = std::max<size_t>(s.mPattern0.mSize, 1);
    if (s.mPattern1.mSize != width)
      return {};
    return framed(s.mSequence.mSize * width, [&](size_t i) {
      return (s.mSequence[i / width] ? s.mPattern1 : s.mPattern0)[i % width];
    });
  }
}

const Radio::Capture& Radio::lastCapture() {
  return sCapture;
}

Radio::CaptureResult Radio::capture(float freq, uint16_t unit, const Cancel& cancel, uint32_t timeoutMs) {
  if constexpr (!HW::kHasRadio)
    return CaptureResult::Failed;

  Power::Lock lock{Power::Flag::Lora};
  struct Sleep { ~Sleep() { Radio::sleep(); } } sleepAtEnd;
  if (int16_t err = startRssi(freq)) {
    ESP_LOGE("capture", "setup error: %d", err);
    return CaptureResult::Failed;
  }

  Ook::Slicer slicer;
  auto result = CaptureResult::NoSignal;
  std::optional<Ook::Frame> frame;
  uint32_t samples = 0;
  bool hang = false;
  const int64_t start = esp_timer_get_time();
  int64_t now = start, nextCheck = start;

  kModule.hal->spiBeginTransaction(); // Turns the MISO input on
  while (now - start < int64_t(timeoutMs) * 1000) {
    now = esp_timer_get_time();
    if (now >= nextCheck) {
      nextCheck = now + 50'000;
      Watchdog::feed();
      if (cancel) {
        result = CaptureResult::Cancelled;
        break;
      }
    }
    const auto rssi = readRssi();
    if (!rssi) {
      hang = true;
      break;
    }
    samples++;
    if (!slicer.sample(uint32_t(now), 255 - *rssi))
      continue;
    if ((frame = Ook::analyze(slicer.pulses(), unit)))
      break;
    result = CaptureResult::Unclear; // Maybe the next one
    logCapture(slicer.pulses());
    slicer.restart();
  }
  kModule.hal->spiEndTransaction();

  auto dbm = [](int level) { return (level - 255) / 2; };
  ESP_LOGE("capture", "%lu samples, %.1f us each, noise %d dBm, peak %d dBm%s", (unsigned long)samples,
           float(now - start) / std::max<uint32_t>(samples, 1), dbm(slicer.floor()), dbm(slicer.peak()),
           hang ? ", BUSY stuck" : "");
  if (hang)
    return CaptureResult::Failed;
  if (!frame)
    return result;

  sCapture = {.mRssi = int8_t(std::max(dbm(slicer.peak()), -127)), .mFrequency = freq, .mFrame = *frame};
  logCapture(slicer.pulses());
  if (!Storage::write(kCaptureKey, {reinterpret_cast<const uint8_t*>(&sCapture), sizeof(sCapture)}))
    ESP_LOGE("capture", "not saved");
  return CaptureResult::Ok;
}

std::string Radio::Capture::describe() const {
  const auto d = Ook::decode(mFrame);
  char buf[32];
  std::string text{d.mCoding == Ook::Coding::Manchester ? "Manch" : magic_enum::enum_name(d.mCoding)};
  std::snprintf(buf, sizeof(buf), " %u bit\n", d.mBits);
  text += buf;
  const int digits = (std::min<int>(d.mBits, 64) + 3) / 4;
  std::snprintf(buf, sizeof(buf), "%0*llX", digits, (unsigned long long)d.mValue);
  std::string hex{buf};
  if (hex.size() > 12)
    hex.insert(12, "\n");
  std::snprintf(buf, sizeof(buf), "\n%uus %u/%u\n%d dBm", mFrame.mUnit, mFrame.mSeen, mFrame.mTotal, mRssi);
  return text + hex + buf;
}

const char* Radio::Capture::knownName() const {
  for (auto& group : kSignals) {
    for (auto& entry : group.mSequences) {
      const bool same = std::visit([&](auto& s) {
        return std::abs(int(s.mBitMicros) - mFrame.mUnit) * 100 < int(s.mBitMicros) * 15 && frameOf(s).sameCells(mFrame);
      }, entry.mSequence);
      if (same)
        return entry.mName;
    }
  }
  return nullptr;
}

void Radio::Capture::replay() const {
  if (!mFrequency)
    return;
  const auto bytes = mFrame.bytes();
  // Whole bytes are sent: the cells after the last one count for the gap
  const uint32_t padding = (bytes.size() * 8 - mFrame.mCells) * mFrame.mUnit;
  const uint32_t gap = mFrame.mGap ? mFrame.mGap : 30 * mFrame.mUnit;
  // At least 4 times as some receivers want, but the watchdog allows 10 s
  const uint32_t length = mFrame.mCells * mFrame.mUnit + gap;
  const auto repetitions = std::clamp<uint32_t>(3'000'000 / length, 1, std::clamp<uint32_t>(mFrame.mSeen, 4, 10));
  Signal::BasicOOK{mFrequency, mFrame.mUnit, bytes, uint8_t(repetitions), gap > padding ? gap - padding : 0}.send();
}
