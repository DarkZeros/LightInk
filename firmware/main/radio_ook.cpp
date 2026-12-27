#include "radio.h"

OOK::OOK(uint32_t bitUsDuration, float freq, int8_t minPower, int8_t maxPower)
: mBitUsDuration(bitUsDuration)
, mMinPower(minPower)
, mMaxPower(maxPower)
{
  if constexpr (!HW::kHasRadio)
    return;
  Radio::kChip.standby(); // As beginLora()
  Radio::kChip.tcxoVoltage = Radio::kTcxoVoltage;
  if (const int16_t err = Radio::kChip.beginFSK({.frequency = RADIOLIB_UNIT_MEGA_FLT(freq), .bitRate = 4'800, .frequencyDeviation = 5'000,
                                        .receiverBandwidth = 156'200, .power = mMinPower, .preambleLength = 16})) {
    ESP_LOGE("Radio", "OOK error: %d", err);
  }
  // Radio::kChip.setFrequency(freq); // Initially set to correct freq already
  Radio::kChip.transmitDirect();
  // Radio::kChip.setOutputPower(mMinPower);  // Initially set to low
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
  return Radio::kModule.SPIwriteStream(RADIOLIB_SX126X_CMD_SET_TX_PARAMS, data, 2);
}

template <typename F>
void OOK::transmitBits(F&& forEachBit) {
  if constexpr (!HW::kHasRadio)
    return;
  RadioLibTime_t start = Radio::kModule.hal->micros();
  std::optional<bool> lastPower;
  forEachBit([&](bool bit) {
    if (bit != lastPower) {
      setOutputPowerFast(bit ? mMaxPower : mMinPower);
      lastPower = bit;
    }
    Radio::kModule.waitForMicroseconds(start, mBitUsDuration);
    start += mBitUsDuration;
  });
  Radio::kChip.setOutputPower(mMinPower);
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

void Radio::sendSignal(const Signal::Sequence& seq) {
  std::visit([&](auto& e) {
    ESP_LOGD("", "Sending signal");
    e.send();
    ESP_LOGD("", "Sending signal done");
  }, seq);
}
