#include "ook.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace Ook {
namespace {

// In half dB. The floor sits a few dB under the mean noise, see sample()
constexpr int kMargin = 2 * 14;
constexpr int kMaxDrop = 2 * 12;     // Off is this much under the peak
constexpr int kHysteresis = 2 * 2;
constexpr uint32_t kWarmUpSamples = 64;

constexpr float kMinUnit = 80, kMaxUnit = 2'500; // us
constexpr float kHintRange = 0.15f;
constexpr uint16_t kGlitch = 40;     // us
constexpr float kGapUnits = 5.5f;    // A longer pause separates two frames
constexpr float kMaxError = 0.13f;   // RMS, in units
constexpr float kGoodError = 0.03f;  // As good as the best rate
constexpr size_t kFitPulses = 256;
constexpr uint16_t kMinCells = 8;

// The slicer sees the pulses longer than sent and the pauses shorter, or the opposite:
// on = n * mUnit + mBias, off = n * mUnit - mBias
struct Fit {
    float mUnit {0}, mBias {0};

    float cells(float us, bool on) const {
        return std::max(1.f, std::round((on ? us - mBias : us + mBias) / mUnit));
    }

    // RMS distance to whole cells, in units. The gaps between frames don't count
    float error(std::span<const uint16_t> pulses) const {
        float sum = 0;
        size_t used = 0;
        for (size_t i = 0; i < pulses.size(); i++) {
            const bool on = i % 2 == 0;
            const float us = pulses[i];
            if (us > kGapUnits * mUnit)
                continue;
            const float e = (on ? us - mBias : us + mBias) / mUnit - cells(us, on);
            sum += e * e;
            used++;
        }
        return used * 2 >= pulses.size() ? std::sqrt(sum / used) : 1.f;
    }

    // Least squares over the pulses, with the cells they have at the current fit
    void refine(std::span<const uint16_t> pulses) {
        float nn = 0, ns = 0, ss = 0, nd = 0, sd = 0;
        for (size_t i = 0; i < pulses.size(); i++) {
            const bool on = i % 2 == 0;
            const float us = pulses[i], sign = on ? 1 : -1;
            if (us > kGapUnits * mUnit)
                continue;
            const float n = cells(us, on);
            nn += n * n, ns += n * sign, ss += 1, nd += n * us, sd += sign * us;
        }
        const float det = nn * ss - ns * ns;
        if (det < 1e-3f)
            return;
        mUnit = (nd * ss - sd * ns) / det;
        mBias = (sd * nn - nd * ns) / det;
    }
};

// Every divisor of the unit fits too, a bit worse: take the longest of the good ones
std::optional<Fit> fitUnit(std::span<const uint16_t> pulses, uint16_t hint) {
    pulses = pulses.first(std::min(pulses.size(), kFitPulses));
    const float first = hint ? hint * (1 + kHintRange) : kMaxUnit;
    const float last = hint ? hint * (1 - kHintRange) : kMinUnit;

    struct Candidate { Fit mFit; float mError {1}; };
    std::vector<Candidate> candidates;
    for (float unit = first; unit >= last; unit *= 0.98f) {
        auto& c = candidates.emplace_back();
        for (int b = -7; b <= 7; b++) {
            const Fit fit{unit, unit * b * 0.05f};
            if (const float error = fit.error(pulses); error < c.mError)
                c = {fit, error};
        }
    }
    const float good = kGoodError + std::ranges::min(candidates, {}, &Candidate::mError).mError;
    auto it = std::ranges::find_if(candidates, [&](auto& c) { return c.mError <= good; });
    while (std::next(it) != candidates.end() && std::next(it)->mError < it->mError)
        ++it;

    Fit best = it->mFit;
    for (int i = 0; i < 4; i++)
        best.refine(pulses);
    if (!(best.mUnit > 0) || best.error(pulses) > kMaxError)
        return {};
    return best;
}

struct Run {
    bool mOn;
    uint16_t mCells;
};
std::vector<Run> runsOf(const Frame& frame) {
    std::vector<Run> runs;
    for (size_t i = 0; i < frame.mCells; i++) {
        if (runs.empty() || runs.back().mOn != frame[i])
            runs.push_back({frame[i], 0});
        runs.back().mCells++;
    }
    return runs;
}

void addBit(Decoded& d, bool bit) {
    if (d.mBits++ < 64)
        d.mValue = (d.mValue << 1) | bit;
}

// Pairs of (on, off), or of (off, on) after a first pulse that only marks the start
std::optional<Decoded> pwm(std::span<const Run> runs, bool offFirst) {
    if (offFirst)
        runs = runs.subspan(1);
    if (runs.size() < 4)
        return {};
    const int period = runs[0].mCells + runs[1].mCells;
    if (period < 3)
        return {};
    Decoded d{Coding::PWM, 0, 0};
    std::array<int, 2> on{0, 0}; // Cells on of a 0 and of a 1
    for (size_t i = 0; i < runs.size(); i += 2) {
        // The pause of the last bit is part of the gap
        const bool last = i + 1 == runs.size();
        if (last ? runs[i].mCells >= period : runs[i].mCells + runs[i + 1].mCells != period)
            return {};
        const int cells = offFirst ? period - runs[i].mCells : runs[i].mCells;
        const bool bit = cells * 2 > period;
        if (on[bit] && on[bit] != cells)
            return {};
        on[bit] = cells;
        addBit(d, bit);
    }
    return d;
}

std::optional<Decoded> ppm(std::span<const Run> runs) {
    int shortOff = Frame::kMaxCells, longOff = 0;
    for (auto& run : runs) {
        if (run.mOn) {
            if (run.mCells != runs[0].mCells)
                return {};
        } else {
            shortOff = std::min<int>(shortOff, run.mCells);
            longOff = std::max<int>(longOff, run.mCells);
        }
    }
    if (shortOff >= longOff)
        return {};
    Decoded d{Coding::PPM, 0, 0};
    for (auto& run : runs) {
        if (run.mOn)
            continue;
        if (run.mCells != shortOff && run.mCells != longOff)
            return {};
        addBit(d, run.mCells == longOff);
    }
    return d;
}

std::optional<Decoded> manchester(const Frame& frame, bool lead) {
    // With lead, the first half was off and looked like part of the gap. So can the last
    const size_t halves = frame.mCells + lead;
    auto half = [&](size_t i) {
        if (lead && i == 0)
            return false;
        i -= lead;
        return i < frame.mCells && frame[i];
    };
    Decoded d{Coding::Manchester, 0, 0};
    for (size_t i = 0; i < halves; i += 2) {
        if (half(i) == half(i + 1))
            return {};
        addBit(d, half(i));
    }
    return d;
}

} // namespace

void Slicer::reset(int level) {
    mPulses.clear();
    mFloor = level * kScale;
    mPeak = 0;
    mOn = mFlipping = false;
}

bool Slicer::sample(uint32_t us, int level) {
    if (mWarmUp < kWarmUpSamples) {
        mFloor += (level * kScale - mFloor) / int(++mWarmUp);
        return false;
    }

    const bool burst = mOn || !mPulses.empty();
    int threshold = floor() + kMargin;
    if (burst) {
        mPeak = std::max(mPeak, level);
        threshold = std::max(threshold, mPeak - kMaxDrop) - (mOn ? kHysteresis : 0);
    } else {
        // Follows the noise, faster down than up: also finds the floor if it starts in
        // the middle of a telegram
        const int diff = level * kScale - mFloor;
        mFloor += diff / (diff < 0 ? 64 : 512);
    }

    // Two samples in a row change the state, the noise has peaks of one
    if ((level > threshold) != mOn) {
        if (!mFlipping) {
            mFlipping = true;
            mFlip = us;
            return false;
        }
        mFlipping = false;
        if (burst)
            mPulses.push_back(std::min<uint32_t>(mFlip - mEdge, UINT16_MAX));
        else
            mPeak = level;
        mOn = !mOn;
        mEdge = mFlip;
        // Ends on a pulse, as when it goes silent
        return mPulses.size() >= kMaxPulses - 1 && !mOn;
    }
    mFlipping = false;

    if (us - mEdge < kEndUs || !burst)
        return false;
    // A carrier without data is the new floor
    if (mOn) {
        reset(level);
        return false;
    }
    if (mPulses.size() >= kMinPulses)
        return true;
    reset(floor()); // Noise
    return false;
}

bool Frame::push(bool on, size_t count) {
    if (mCells + count > kMaxCells)
        return false;
    for (; count; count--, mCells++)
        if (on)
            mData[mCells / 8] |= 0x80 >> (mCells % 8);
    return true;
}

std::optional<Frame> analyze(std::span<const uint16_t> raw, uint16_t hint) {
    // A glitch joins the pulses around it
    std::vector<uint16_t> pulses;
    pulses.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); i++) {
        if (raw[i] < kGlitch && !pulses.empty() && i + 1 < raw.size()) {
            pulses.back() = std::min<uint32_t>(pulses.back() + raw[i] + raw[i + 1], UINT16_MAX);
            i++;
        } else {
            pulses.push_back(raw[i]);
        }
    }

    const auto fit = fitUnit(pulses, hint);
    if (!fit)
        return {};

    // The frames, the first one may miss its start
    std::vector<Frame> frames;
    Frame frame;
    bool fits = true;
    auto finish = [&](uint32_t gap) {
        if (fits && frame.mCells >= kMinCells) {
            frame.mGap = gap;
            frames.push_back(frame);
        }
        frame = {};
        fits = true;
    };
    for (size_t i = 0; i < pulses.size(); i++) {
        const bool on = i % 2 == 0;
        if (!on && pulses[i] > kGapUnits * fit->mUnit)
            finish(pulses[i] + std::lround(fit->mBias));
        else
            fits = frame.push(on, size_t(fit->cells(pulses[i], on))) && fits;
    }
    finish(0);

    // The one received most times, the longest of those
    Frame best;
    std::vector<uint32_t> gaps;
    for (auto& f : frames) {
        const int seen = std::count_if(frames.begin(), frames.end(), [&](auto& o) { return f.sameCells(o); });
        if (seen < best.mSeen || (seen == best.mSeen && f.mCells <= best.mCells))
            continue;
        best = f;
        best.mSeen = std::min(seen, UINT8_MAX);
        gaps.clear();
        for (auto& o : frames)
            if (o.sameCells(f) && o.mGap)
                gaps.push_back(o.mGap);
    }
    if (!best.mSeen)
        return {};
    best.mUnit = std::lround(fit->mUnit);
    best.mTotal = std::min<size_t>(frames.size(), UINT8_MAX);
    best.mGap = 0;
    if (!gaps.empty()) {
        std::nth_element(gaps.begin(), gaps.begin() + gaps.size() / 2, gaps.end());
        best.mGap = gaps[gaps.size() / 2];
    }
    return best;
}

Decoded decode(const Frame& frame) {
    const auto runs = runsOf(frame);
    if (auto d = pwm(runs, false))
        return *d;
    if (auto d = pwm(runs, true))
        return *d;
    if (auto d = ppm(runs))
        return *d;
    for (bool lead : {false, true})
        if (auto d = manchester(frame, lead))
            return *d;
    Decoded d{Coding::Raw, 0, 0};
    for (size_t i = 0; i < frame.mCells; i++)
        addBit(d, frame[i]);
    return d;
}

} // namespace Ook
