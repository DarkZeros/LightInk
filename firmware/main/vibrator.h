#pragma once

#include <initializer_list>
#include <inttypes.h>

class Vibrator {
public:
    // On, off, on, ... in ms. Blocks, one that comes meanwhile waits for its turn
    static void play(std::initializer_list<uint16_t> pattern);
};
