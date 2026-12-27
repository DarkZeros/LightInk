#pragma once

#include <inttypes.h>
#include <span>

class Cancel;

// A frequency for some time, 0 Hz is silence
struct Note {
    uint16_t mHz, mMs;
};

class Speaker {
public:
    // Block until the end, a sound that comes meanwhile waits for its turn
    static void play(std::span<const Note> pattern);
    static void tetris(const Cancel& cancel);
};
