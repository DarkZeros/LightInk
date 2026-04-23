#pragma once

#include "input.h"
#include "touch.h"

// Real buttons on RTC pins (Watchy), with the button order of the touch settings
class ButtonInput : public InputInterface {
private:
    TouchSettings& mSettings;
    uint64_t mWakePins {0};
public:
    explicit ButtonInput(TouchSettings& settings) : mSettings{settings} {}

    void setUp(bool onlyMenuLight) override;

    std::vector<uint16_t> readAll() const override;
    Btn read() const override;
    void clear() const override {}
    Btn readAndClear() const override { return read(); }
    Btn poll() const override; // Only what is pressed now, nothing latches a press

    void enable() const override;
    void disable() const override;

private:
    Btn toBtn(uint64_t pins) const;
};
