#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

/* Turns a sampled signal level into OOK telegrams. No hardware here, Radio::capture() feeds
 * it: the RSSI samples go through a Slicer, which gives the pulses of a burst, analyze()
 * finds the bit rate and the frame that repeats, and decode() reads its bits.
 * tests/ook_test.cpp runs all of it on a PC
 */
namespace Ook {

class Slicer {
public:
    // Shorter bursts are noise, a full buffer has more than enough repetitions
    static constexpr size_t kMinPulses = 16, kMaxPulses = 1024;
    // The burst is over after this much silence, longer than the gap between repetitions
    static constexpr uint32_t kEndUs = 50'000;

    Slicer() { mPulses.reserve(kMaxPulses); }

    // Level in half dB, higher is stronger. True once a burst is complete
    bool sample(uint32_t us, int level);

    // Back to waiting for a burst, the noise floor stays
    void restart() { reset(floor()); }

    // Lengths in us: on, off, on, ... from the first to the last time the signal was on
    std::span<const uint16_t> pulses() const { return mPulses; }
    int floor() const { return mFloor / kScale; }
    int peak() const { return mPeak; }

private:
    static constexpr int kScale = 1024; // Fixed point of mFloor
    void reset(int level);

    std::vector<uint16_t> mPulses;
    int mFloor {0}, mPeak {0};
    uint32_t mWarmUp {0};
    uint32_t mEdge {0};  // When the current state started
    uint32_t mFlip {0};  // First sample of the other state
    bool mOn {false}, mFlipping {false};
};

// A telegram as cells of one unit of time, the first and the last one are on
struct Frame {
    static constexpr size_t kMaxCells = 512;

    uint16_t mUnit {0};  // us per cell
    uint16_t mCells {0};
    uint32_t mGap {0};   // us off between two repetitions, 0 if only one was seen
    uint8_t mSeen {0};   // Identical frames, out of mTotal received
    uint8_t mTotal {0};
    std::array<uint8_t, kMaxCells / 8> mData{}; // MSB first

    bool operator[](size_t i) const { return (mData[i / 8] >> (7 - i % 8)) & 1; }
    bool push(bool on, size_t count = 1); // False when it is full
    bool sameCells(const Frame& o) const { return mCells == o.mCells && mData == o.mData; }
    std::span<const uint8_t> bytes() const { return std::span(mData).first((mCells + 7) / 8); }
};

// unit: us per cell if known, only rates within 15% of it are tried. 0 finds it
std::optional<Frame> analyze(std::span<const uint16_t> pulses, uint16_t unit = 0);

enum class Coding : uint8_t {
    PWM,        // Fixed period, 1 is on for the longer part of it (PT2262, EV1527, ...)
    PPM,        // Pulses of one length, 1 is the longer pause
    Manchester, // 1 is on-off, 0 is off-on
    Raw,        // None of them: the bits are the cells
};
struct Decoded {
    Coding mCoding;
    uint16_t mBits;
    uint64_t mValue; // The first 64 bits, MSB first
};
Decoded decode(const Frame& frame);

} // namespace Ook
