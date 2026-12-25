// The OOK decoder (main/ook.cpp) against simulated remotes: RSSI samples in, bits out.
// Runs on the PC, from firmware/:
//   g++ -std=c++23 -O2 -Wall -iquote main tests/ook_test.cpp main/ook.cpp -o /tmp/ook_test && /tmp/ook_test

#include "ook.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>

namespace {

int sFailed = 0;

struct Remote {
    std::string mCells;      // "1" on, "0" off
    double mUnit;            // us
    int mRepeat = 5;
    double mGap = 10'000;    // us
    double mDbm = -50;
    double mOffDbm = -200;   // Of a transmitter that doesn't switch off completely
    double mSampleUs = 12;   // Time between two RSSI reads
    double mSettleUs = 8;    // Time constant of the RSSI
    double mJitterUs = 5;    // Of each edge
    double mStartUs = 30'000; // Negative starts in the middle of a telegram
};

// What the SX1262 would read, into the slicer until it has a burst
bool receive(const Remote& r, Ook::Slicer& slicer, unsigned seed, double noiseDbm = -105) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> gauss;
    std::vector<std::pair<double, bool>> edges;
    double at = r.mStartUs;
    for (int n = 0; n < r.mRepeat; n++) {
        for (char c : r.mCells) {
            edges.emplace_back(at + gauss(rng) * r.mJitterUs, c == '1');
            at += r.mUnit;
        }
        edges.emplace_back(at, false);
        at += r.mGap;
    }
    auto mw = [](double dbm) { return std::pow(10, dbm / 10); };
    double power = mw(noiseDbm);
    bool on = false;
    size_t next = 0;
    for (double t = 0; t < at + 200'000; t += r.mSampleUs * (1 + 0.2 * std::abs(gauss(rng)))) {
        for (; next < edges.size() && edges[next].first <= t; next++)
            on = edges[next].second;
        // Signal plus complex noise, averaged by the RSSI filter
        const double a = std::sqrt(mw(on ? r.mDbm : r.mOffDbm)), s = std::sqrt(mw(noiseDbm) / 2);
        const double i = a + s * gauss(rng), q = s * gauss(rng);
        power += (i * i + q * q - power) * (1 - std::exp(-r.mSampleUs / r.mSettleUs));
        const int raw = std::clamp(int(std::lround(-2 * 10 * std::log10(power))), 0, 255);
        if (slicer.sample(uint32_t(t), 255 - raw))
            return true;
    }
    return false;
}

std::string pwm(const std::string& bits, const char* zero, const char* one) {
    std::string cells;
    for (char b : bits)
        cells += b == '1' ? one : zero;
    return cells;
}

void check(const char* name, const Remote& r, Ook::Coding coding, const std::string& bits, uint16_t hint = 0) {
    int good = 0;
    constexpr int kRuns = 20;
    std::string why;
    for (int seed = 0; seed < kRuns; seed++) {
        Ook::Slicer slicer;
        if (!receive(r, slicer, seed)) {
            why = "no burst";
            continue;
        }
        const auto frame = Ook::analyze(slicer.pulses(), hint);
        if (!frame) {
            why = "no rate in " + std::to_string(slicer.pulses().size()) + " pulses";
            continue;
        }
        const auto d = Ook::decode(*frame);
        uint64_t value = 0;
        for (char b : bits.substr(0, 64))
            value = value << 1 | (b == '1');
        const std::string cells = r.mCells.substr(0, r.mCells.rfind('1') + 1);
        std::string got;
        for (size_t i = 0; i < frame->mCells; i++)
            got += (*frame)[i] ? '1' : '0';
        const double gap = r.mGap + (r.mCells.size() - cells.size()) * r.mUnit;
        if (d.mCoding != coding || d.mBits != bits.size() || d.mValue != value || got != cells
            || std::abs(frame->mUnit - r.mUnit) > 0.03 * r.mUnit
            || (r.mRepeat > 1 && std::abs(frame->mGap - gap) > 0.05 * gap)) {
            char msg[200];
            std::snprintf(msg, sizeof(msg), "coding %d, %d bits %llx, %d us, gap %d, %d/%d frames of %d cells",
                          int(d.mCoding), d.mBits, (unsigned long long)d.mValue, frame->mUnit, int(frame->mGap),
                          frame->mSeen, frame->mTotal, frame->mCells);
            why = msg;
            continue;
        }
        good++;
    }
    std::printf("%s %2d/%d  %s%s%s\n", good == kRuns ? "ok  " : "FAIL", good, kRuns, name,
                why.empty() ? "" : ": ", why.c_str());
    sFailed += good != kRuns;
}

} // namespace

int main() {
    using enum Ook::Coding;
    const std::string ev = "1010010111000011010100101"; // 24 bits and the sync pulse, read as a 0
    const std::string ev0 = ev.substr(0, 24) + "0";
    const Remote base{pwm(ev0, "1000", "1110"), 350, 6, 350 * 28};
    auto with = [&](auto change) { Remote r = base; change(r); return r; };

    check("EV1527 24 bit", base, PWM, ev0);
    check("EV1527, rate known", base, PWM, ev0, 330);
    check("strong, -10 dBm", with([](auto& r) { r.mDbm = -10; }), PWM, ev0);
    check("weak, 20 dB over the noise", with([](auto& r) { r.mDbm = -85; }), PWM, ev0);
    check("from the middle of a telegram", with([](auto& r) { r.mStartUs = -20'000; }), PWM, ev0);
    check("one telegram only", with([](auto& r) { r.mRepeat = 1; }), PWM, ev0);
    check("slow RSSI, 40 us", with([](auto& r) { r.mSettleUs = 40; }), PWM, ev0);
    check("slow reads, 40 us", with([](auto& r) { r.mSampleUs = 40; }), PWM, ev0);
    check("fast remote, 150 us", with([](auto& r) { r.mUnit = 150; r.mGap = 4'500; }), PWM, ev0);
    check("another LightInk, off is -31 dB", with([](auto& r) { r.mDbm = -30; r.mOffDbm = -61; }), PWM, ev0);
    // The examples of secrets.default.cpp
    check("garage up", {"1000100010001110", 266, 4, 1700}, PWM, "0001");
    check("door bell", {pwm("101001011100", "100", "110"), 350, 4, 10'000}, PWM, "101001011100");
    check("1:2 PWM, off first", {"1" + pwm("110100101101", "001", "011"), 320, 5, 11'000}, PWM, "110100101101");
    check("PPM weather sensor", {pwm("100101100011101000011101", "100", "10000") + "1", 500, 6, 4'000}, PPM,
          "100101100011101000011101");
    check("Manchester", {pwm("1110010110001101", "01", "10"), 400, 5, 8'000}, Manchester, "1110010110001101");
    check("NRZ", {"1101110010111101", 500, 5, 8'000}, Raw, "1101110010111101");

    // 60 s of noise without any averaging, the worst case, is never a telegram
    int telegrams = 0;
    Ook::Slicer slicer;
    std::mt19937 rng(1);
    std::exponential_distribution<double> noise;
    for (uint32_t us = 0; us < 60'000'000; us += 12) {
        if (slicer.sample(us, 255 - int(-20 * std::log10(noise(rng) * 1e-10 + 1e-12)))) {
            telegrams += Ook::analyze(slicer.pulses()).has_value();
            slicer.restart();
        }
    }
    std::printf("%s noise: %d telegrams\n", telegrams ? "FAIL" : "ok  ", telegrams);
    sFailed += telegrams != 0;

    return sFailed != 0;
}
