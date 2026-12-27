#include "radio.h"

// The chip only takes its setup in standby: standby() wakes it up or stops a reception
int16_t Radio::beginLora() {
  kChip.standby();
  kChip.tcxoVoltage = kTcxoVoltage; // begin() clears it if the TCXO fails to start
  return kChip.begin({.frequency = 434'000'000, .bandwidth = 125'000, .spreadingFactor = 9, .codingRate = 7,
                      .syncWord = 0x12, .power = 10, .preambleLength = 8});
}

void Radio::startReceive()
{
  if constexpr (!HW::kHasRadio)
    return;

  // ESP_LOGE("lora", "listening");

  // Cold sleep loses the setup
  beginLora();

  kChip.startReceive(); // 4.65mA @ 3.3V
  kListening = true;
}

void Radio::readLoraPck() {
  kChip.standby(); // A new packet would overwrite this one

  // Read before begin(): it clears the IRQ flags, which hold the CRC result
  String data;
  if (const int16_t status = kChip.readData(data)) {
    ESP_LOGE("Radio", "receive error: %d", status);
  } else {
    mPck = Radio::Pck{.mData = data.c_str(),
                      .mSNR = kChip.getSNR(),
                      .mRSSI = kChip.getRSSI(),
                      .mFreqError = NAN};
    // getFrequencyError() needs the bandwidth begin() sets
    if (beginLora() == RADIOLIB_ERR_NONE)
      mPck->mFreqError = kChip.getFrequencyError();
  }
  sleep();
}
