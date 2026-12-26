
#pragma once

#include "hardware.h"

#include <SPI.h>

#include "soc/gpio_periph.h"
#include "soc/io_mux_reg.h"

// Helper class to initialize the SPI bus
struct Spi {
    Spi() {
        SPI.begin(HW::Spi::Sck, HW::Spi::Miso, HW::Spi::Mosi, -1);
        misoInput(false);
    }

    // Only the radio uses it, off while nothing drives it. ESP32 only, like the loop of app_main()
    static void misoInput(bool on) {
        if constexpr (HW::kHasRadio && HW::kChipType != HW_chips::ESP_32_S3) {
            if (on)
                PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[HW::Spi::Miso]);
            else
                PIN_INPUT_DISABLE(GPIO_PIN_MUX_REG[HW::Spi::Miso]);
        }
    }
};