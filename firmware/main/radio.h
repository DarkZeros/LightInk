#pragma once

#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include <variant>

#include <Arduino.h>
#include <RadioLib.h>

#include "hardware.h"
#include "ook.h"

class Cancel;

namespace Signal {
  // Up to 64 bits packed MSB first, built at compile time with the _bits literal
  struct Bits {
    uint64_t mValue = 0;
    uint8_t mSize = 0;
    constexpr bool operator[](uint8_t i) const { return (mValue >> (mSize - 1 - i)) & 1; }
  };
  namespace literals {
    // Not constexpr: calling it from the consteval literal is a compile error
    void invalid_bits_literal();
    // 0001'1110_bits -> Bits{0b00011110, 8}. Leading zeros are kept, ' separators skipped
    template <char... C>
    consteval Bits operator""_bits() {
      Bits b;
      for (char c : {C...}) {
        if (c == '\'')
          continue;
        if ((c != '0' && c != '1') || b.mSize == 64)
          invalid_bits_literal();
        b.mValue = (b.mValue << 1) | (c == '1');
        b.mSize++;
      }
      return b;
    }
  }

  struct BasicOOK {
    const float mFrequency;
    const uint32_t mBitMicros;
    const std::span<const uint8_t> mSequence;
    const uint8_t mRepetitions = 1;
    const uint32_t mDelayRepetitions = 0;
    void send() const;
  };
  struct FixedWidthPWM {
    const float mFrequency;
    const uint32_t mBitMicros;
    const Bits mSequence, mPattern0, mPattern1;
    const uint8_t mRepetitions = 1;
    const uint32_t mDelayRepetitions = 0;
    void send() const;
  };
  using Sequence = std::variant<BasicOOK, FixedWidthPWM>;
  struct Entry {
    const char* mName;
    Sequence mSequence;
  };
  struct Group {
    const char* mName;
    std::span<const Entry> mSequences;
  };
}
// constinit in secrets.cpp: lives in flash, no construction at boot
extern const std::span<const Signal::Group> kSignals;

/* Helper class to use the Radio HW module 
 */
class Radio {
public:
  struct Pck {
    std::string mData;
    float mSNR;
    float mRSSI;
    float mFreqError;
  };

  // The packet that woke us, read by the constructor
  std::optional<Pck> mPck;

  Radio();

  static void startReceive();
  static void sleep();
  // True from startReceive() until sleep(), the only time DIO1 can wake us
  static bool isListening();
  static void sendSignal(const Signal::Sequence& seq);

  // The last OOK signal received, kept in RTC memory and in flash
  struct Capture {
    static constexpr uint8_t kVersion = 1; // Of the copy in flash
    uint8_t mVersion {kVersion};
    int8_t mRssi {0};      // dBm
    float mFrequency {0};  // MHz, 0 if nothing was captured yet
    Ook::Frame mFrame;

    // The bits and how it was received, in lines of up to 14 characters
    std::string describe() const;
    // Its name in kSignals, nullptr if it isn't one of them
    const char* knownName() const;
    void replay() const;
  };
  static const Capture& lastCapture();

  enum class CaptureResult { Ok, NoSignal, Unclear, Cancelled, Failed };
  // Listens for an OOK telegram until one is decoded, up to timeoutMs. Blocks and keeps the
  // CPU busy: the SX1262 has no OOK demodulator, so its RSSI is read about every 10 us.
  // unit is the us per bit as in kSignals, 0 if it isn't known
  static CaptureResult capture(float freq, uint16_t unit, const Cancel& cancel, uint32_t timeoutMs = 30'000);

private:
  friend class OOK;
  // The chip, shared by radio_lora.cpp, radio_ook.cpp and radio_capture.cpp. SX1262 doesn't expose the Module
  static Module kModule;
  static SX1262 kChip;
  // The Wio-SX1262 clock is a TCXO powered from DIO3 (1.7-3.3 V): without it XOSC never starts.
  // DIO3 must stay 200 mV under the supply, so the minimum also works on the 1.9 V rail
  static constexpr auto kTcxoVoltage = RadioLibTCXOVoltage_t::Voltage1V7;
  static bool kListening; // Kept in deep sleep

  // radio_lora.cpp
  static int16_t beginLora();
  void readLoraPck();

  // radio_capture.cpp
  static int16_t startRssi(float freq);
  static void loadCapture();
};

// On-off keying: the carrier is always on, the bits are its power
class OOK {
  uint32_t mBitUsDuration;
  int8_t mMinPower, mMaxPower;
  int16_t setOutputPowerFast(int8_t power);
  // Calls forEachBit(emit) and keys the carrier for every bit it emits
  template <typename F> void transmitBits(F&& forEachBit);
public:
  OOK(uint32_t bitUsDuration, float freq, int8_t minPower = -9, int8_t maxPower = 22);
  ~OOK();
  void transmit(std::span<const uint8_t> seq);
  void transmit(Signal::Bits seq);
  // Each bit of seq is sent as pattern1 (1) or pattern0 (0)
  void transmit(Signal::Bits seq, Signal::Bits pattern0, Signal::Bits pattern1);
};
