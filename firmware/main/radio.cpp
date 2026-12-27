#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "esp_system.h"

#include "radio.h"
#include "power.h"
#include "spi.h"

namespace {
  // The radio drives MISO only while selected: its input is on just for that, see app_main()
  struct Hal : ArduinoHal {
    using ArduinoHal::ArduinoHal;
    void spiBeginTransaction() override {
      Spi::misoInput(true);
      ArduinoHal::spiBeginTransaction();
    }
    void spiEndTransaction() override {
      ArduinoHal::spiEndTransaction();
      Spi::misoInput(false);
    }
  } kHal(SPI, SPISettings(10'000'000, MSBFIRST, SPI_MODE0));

  // SX1262 doesn't expose the Module
  Module kModule(&kHal, HW::Lora::Cs, HW::Lora::Dio1, HW::Lora::Res, HW::Lora::Busy);
  SX1262 kRadio(&kModule);

  RTC_DATA_ATTR bool kListening {false};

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
  if (const int16_t err = kRadio.beginFSK({.frequency = RADIOLIB_UNIT_MEGA_FLT(freq), .bitRate = 4'800, .frequencyDeviation = 5'000,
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
    for (const uint8_t byte : seq)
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
      const auto pat = seq[i] ? pattern1 : pattern0;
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
  if (const int16_t status = kRadio.readData(data)) {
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