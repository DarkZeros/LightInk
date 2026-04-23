#pragma once

#include <cstdint>
#include <vector>

// What Core needs from the buttons of the watch: Touch (pads) or ButtonInput, the board
// picks one (HW::kInputType)
class InputInterface {
public:
    enum Btn {
        NONE = 0,
        DOWN = 0b0001,
        UP   = 0b0010,
        MENU = 0b0100,
        BACK = 0b1000,
        // Alias
        LIGHT = BACK,
    };

    virtual void setUp(bool onlyMenuLight) = 0;

    virtual std::vector<uint16_t> readAll() const = 0;
    virtual Btn read() const = 0; // The press that woke us
    virtual void clear() const = 0;
    virtual Btn readAndClear() const = 0;
    virtual Btn poll() const = 0; // Presses since the last clear, for use while awake. Also clears

    virtual void enable() const = 0; // As wake source
    virtual void disable() const = 0;
};
