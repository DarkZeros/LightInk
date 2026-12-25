#include <algorithm>
#include <cmath>
#include <cstdio>

#include <magic_enum.hpp>

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "radio.h"
#include "peripherals.h"
#include "power.h"
#include "secrets.h"
#include "storage.h"
#include "watchdog.h"

namespace {
  // The Module owns the HAL, SX1262 doesn't expose the Module
  const SPISettings kSpiSettings(10'000'000, MSBFIRST, SPI_MODE0);
  Module kModule(HW::Lora::Cs, HW::Lora::Dio1, HW::Lora::Res, HW::Lora::Busy, SPI, kSpiSettings);
  SX1262 kRadio(&kModule);

  RTC_DATA_ATTR bool kListening {false};
  RTC_DATA_ATTR Radio::Capture sCapture;
  constexpr const char* kCaptureKey = "ook"; // In flash

  // The Wio-SX1262 clock is a TCXO powered from DIO3 (1.7-3.3 V): without it XOSC never starts.
  // DIO3 must stay 200 mV under the supply, so the minimum also works on the 1.9 V rail
  constexpr auto kTcxoVoltage = RadioLibTCXOVoltage_t::Voltage1V7;

  // The chip only takes its setup in standby: standby() wakes it up or stops a reception
  int16_t beginLora() {
    kRadio.standby();
    kRadio.tcxoVoltage = kTcxoVoltage; // begin() clears it if the TCXO fails to start
    return kRadio.begin({.frequency = 434'000'000, .bandwidth = 125'000, .spreadingFactor = 9, .codingRate = 7,
                         .syncWord = 0x12, .power = 10, .preambleLength = 8});
  }
}

OOK::OOK(uint32_t bitUsDuration, float freq, int8_t minPower, int8_t maxPower)
: mBitUsDuration(bitUsDuration)
, mMinPower(minPower)
, mMaxPower(maxPower)
{
  if constexpr (!HW::kHasRadio)
    return;
  kRadio.standby(); // As beginLora()
  kRadio.tcxoVoltage = kTcxoVoltage;
  if (int16_t err = kRadio.beginFSK({.frequency = RADIOLIB_UNIT_MEGA_FLT(freq), .bitRate = 4'800, .frequencyDeviation = 5'000,
                                        .receiverBandwidth = 156'200, .power = mMinPower, .preambleLength = 16})) {
    ESP_LOGE("Radio", "OOK error: %d", err);
  }
  // kRadio.setFrequency(freq); // Initially set to correct freq already
  kRadio.transmitDirect();
  // kRadio.setOutputPower(mMinPower);  // Initially set to low
}
OOK::~OOK() {
  Radio::sleep();
}

void Signal::BasicOOK::send() const {
  // auto ook = OOK(mBitMicros, mFrequency, -9, 22); // Custom power transmission
  auto ook = OOK(mBitMicros, mFrequency);
  for(auto i=0; i<mRepetitions; i++) {
    ook.transmit(mSequence);
    delayMicroseconds(mDelayRepetitions);
  }
}
void Signal::FixedWidthPWM::send() const {
  // auto ook = OOK(mBitMicros, mFrequency, -9, 22); // Custom power transmission
  auto ook = OOK(mBitMicros, mFrequency);
  for(auto i=0; i<mRepetitions; i++) {
    ook.transmit(mSequence, mPattern0, mPattern1);
    delayMicroseconds(mDelayRepetitions);
  }
}

int16_t OOK::setOutputPowerFast(int8_t power) {
  if (power < RADIOLIB_SX1262_POUT_MIN || power > RADIOLIB_SX1262_POUT_MAX)
    return RADIOLIB_ERR_INVALID_OUTPUT_POWER;
  const uint8_t data[] = { static_cast<uint8_t>(power), RADIOLIB_SX126X_PA_RAMP_10U };
  return kModule.SPIwriteStream(RADIOLIB_SX126X_CMD_SET_TX_PARAMS, data, 2);
}

template <typename F>
void OOK::transmitBits(F&& forEachBit) {
  if constexpr (!HW::kHasRadio)
    return;
  RadioLibTime_t start = kModule.hal->micros();
  std::optional<bool> lastPower;
  forEachBit([&](bool bit) {
    if (bit != lastPower) {
      setOutputPowerFast(bit ? mMaxPower : mMinPower);
      lastPower = bit;
    }
    kModule.waitForMicroseconds(start, mBitUsDuration);
    start += mBitUsDuration;
  });
  kRadio.setOutputPower(mMinPower);
}
void OOK::transmit(std::span<const uint8_t> seq) {
  transmitBits([&](auto emit) {
    for (uint8_t byte : seq)
      for (int bitIdx = 7; bitIdx >= 0; --bitIdx)
        emit((byte >> bitIdx) & 0x01);
  });
}
void OOK::transmit(Signal::Bits seq) {
  transmitBits([&](auto emit) {
    for (uint8_t i = 0; i < seq.mSize; i++)
      emit(seq[i]);
  });
}
void OOK::transmit(Signal::Bits seq, Signal::Bits pattern0, Signal::Bits pattern1) {
  transmitBits([&](auto emit) {
    for (uint8_t i = 0; i < seq.mSize; i++) {
      auto pat = seq[i] ? pattern1 : pattern0;
      for (uint8_t j = 0; j < pat.mSize; j++)
        emit(pat[j]);
    }
  });
}


Radio::Radio() {
  if constexpr (!HW::kHasRadio) {
    return;
  }
  kRadio.resetOnStartup = false; // Keeps a received packet
  // Only begin() sets it, standby() and sleep() send no opcode at the default of 0 bits
  kModule.spiConfig.widths[RADIOLIB_MODULE_SPI_WIDTH_CMD] = Module::BITS_8;

  // CS is held high in deep sleep: drive it high before releasing the hold
  kModule.hal->pinMode(kModule.getIrq(), kModule.hal->GpioModeInput);
  kModule.hal->pinMode(kModule.getGpio(), kModule.hal->GpioModeInput);
  kModule.init();
  Power::hold((gpio_num_t)HW::Lora::Cs, false);

  // Not a deep sleep wake: the chip may be in any state
  if (esp_reset_reason() != ESP_RST_DEEPSLEEP) {
    sleep();
    const auto data = Storage::read(kCaptureKey);
    if (data.size() == sizeof(sCapture) && data[0] == Capture::kVersion)
      memcpy(&sCapture, data.data(), sizeof(sCapture));
    return;
  }

  // DIO1 (RxDone) woke us
  if (kListening && (esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_EXT1)))
    readLoraPck();
}

void Radio::startReceive()
{
  if constexpr (!HW::kHasRadio)
    return;

  // ESP_LOGE("lora", "listening");

  // Cold sleep loses the setup
  beginLora();

  kRadio.startReceive(); // 4.65mA @ 3.3V
  kListening = true;
}

bool Radio::isListening() {
  return kListening;
}

void Radio::sendSignal(const Signal::Sequence& seq) {
  std::visit([&](auto& e) {
    ESP_LOGD("", "Sending signal");
    e.send();
    ESP_LOGD("", "Sending signal done");
  }, seq);
}

void Radio::sleep()
{
  if constexpr (!HW::kHasRadio)
    return;

  kRadio.standby(); // SetSleep is only taken in standby
  kRadio.sleep(false); // ~0.3 uA @ 3.3V
  // kRadio.sleep(); // ~0.7 uA @3.3V
  kListening = false;
}

void Radio::readLoraPck() {
  kRadio.standby(); // A new packet would overwrite this one

  // Read before begin(): it clears the IRQ flags, which hold the CRC result
  String data;
  if (int16_t status = kRadio.readData(data)) {
    ESP_LOGE("Radio", "receive error: %d", status);
  } else {
    mPck = Radio::Pck{.mData = data.c_str(),
                      .mSNR = kRadio.getSNR(),
                      .mRSSI = kRadio.getRSSI(),
                      .mFreqError = NAN};
    // getFrequencyError() needs the bandwidth begin() sets
    if (beginLora() == RADIOLIB_ERR_NONE)
      mPck->mFreqError = kRadio.getFrequencyError();
  }
  sleep();
}

namespace {
  // The SX1262 demodulates only FSK and LoRa, but in FSK reception it reports the power in
  // the channel at any time: read fast enough, that is the OOK envelope
  int16_t startRssi(float freq) {
    kRadio.standby(); // As beginLora()
    kRadio.tcxoVoltage = kTcxoVoltage;
    // Cheap remotes are up to 75 kHz off. The bit rate isn't used, a fast one is for the
    // chip to follow the signal quickly
    if (int16_t err = kRadio.beginFSK({.frequency = RADIOLIB_UNIT_MEGA_FLT(freq), .bitRate = 100'000, .frequencyDeviation = 25'000,
                                       .receiverBandwidth = 234'300, .power = 0, .preambleLength = 16}))
      return err;
    // It must never lock on a packet: no preamble detector, and a sync word nobody sends
    uint8_t sync[] = {0x9A, 0x35, 0xC6, 0x5B, 0xA9, 0x6C, 0x53, 0x95};
    if (int16_t err = kRadio.setSyncWord(sync, sizeof(sync)))
      return err;
    if (int16_t err = kRadio.setPreambleLength(16, RADIOLIB_SX126X_GFSK_PREAMBLE_DETECT_OFF))
      return err;
    if (int16_t err = kRadio.setRxBoostedGainMode(true, false))
      return err;
    return kRadio.startReceive();
  }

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

  SPI.beginTransaction(kSpiSettings);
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
  SPI.endTransaction();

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
