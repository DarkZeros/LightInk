#pragma once

#include <cstdint>
#include <array>
#include <sdkconfig.h>

#if CONFIG_IDF_TARGET_ESP32S3
#define HW_VERSION 10 // First WIP board
#else
#define HW_VERSION CONFIG_LIGHTINK_HW_VERSION // 4: last board fully working
#endif

#if HW_VERSION == 5 && CONFIG_ESP32_REV_MIN_FULL < 300
#error "HW_5 is an ESP32-PICO-V3: set the minimum ESP32 revision to v3.0 (sdkconfig.defaults.v5)"
#endif

enum class HW_chips {ESP_32, ESP_32_S3};
enum class InputType {TOUCH, BUTTONS};

// Original ESP32-PICO-D4 board based off from Watchy
// there were 2 previous revisions with wrong wiring/touch/chip
// that I am not even going to ever cover with code
struct HW_1 {
    constexpr static uint8_t kVersion = 1;
    constexpr static HW_chips kChipType = HW_chips::ESP_32;
    constexpr static InputType kInputType = InputType::TOUCH;
    constexpr static bool kFlipDisplay = true; // Default of the Flip 180 setting
    constexpr static bool kHasLowVoltage = true;
    constexpr static bool kVoltageSelectInverted = false;
    constexpr static bool kHasRadio = false;
    constexpr static bool kHasGps = false;
    constexpr static bool kHasDisplayBusyWake = false;

    struct Touch {
        enum PadNames {BotR /*Down*/, TopR /*Up*/, TopL /*Menu*/, BotL /*Back*/};
        constexpr static std::array<uint8_t, 4> Pad = {{6,0,2,5}};
    };

    struct Spi {
        constexpr static uint8_t Sck = 18;
        constexpr static uint8_t Miso = -1; 
        constexpr static uint8_t Mosi = 23;
    };

    struct Display {
        constexpr static uint8_t Cs = 5;
        constexpr static uint8_t Res = 9;
        constexpr static uint8_t Dc = 10; // 8 bit transfer mode
        constexpr static uint8_t Busy = 19; // 35 better, never manufactured
    };
    
    struct Gps {
        // constexpr static uint8_t Tx = -1;
        constexpr static uint8_t Rx = -1;
        constexpr static uint8_t Vcc = -1; // RTC reqired
        constexpr static auto BaudRate = 115200;
    };
    struct Lora {
        constexpr static uint8_t Cs = -1; // RTC reqired
        constexpr static uint8_t Res = -1;
        constexpr static uint8_t Busy = -1; // Input only pin
        constexpr static uint8_t Dio1 = -1; // IRQ // Input only pin
    };

    constexpr static uint8_t kAdcPin = 34;
    constexpr static uint8_t kLightPin = 25;
    constexpr static uint8_t kSpeakerPin = 26;
    constexpr static uint8_t kVibratorPin = 27;
    constexpr static uint8_t kVoltageSelectPin = 13;

    // Left out of the cold-boot input loop: U0TXD, the PICO-D4 flash, missing GPIOs, 32 kHz pads
    constexpr static uint64_t kKeepGpios = 0b11110001000000110000100111000010 | (0b11ull << 32);

    // Unused but available in V1 and V2
    // constexpr static uint8_t kRtcIntPin = 32;
    // constexpr static uint8_t kSdaPin = ??;
    // constexpr static uint8_t kSclPin = ??;
};

// Minor changes done to the board
struct HW_2 : public HW_1 {
    constexpr static uint8_t kVersion = 2;
    constexpr static bool kVoltageSelectInverted = true;
};

// Added Lora/GPS to PICOD4, reshuffle pins
// Use as much as possible INPUT ONLY pins 34-39
// NOTE: I never build a final version out of this HW
//       since it didn´t fit on a small case
struct HW_3 : public HW_2 {
    constexpr static uint8_t kVersion = 3;
    constexpr static bool kHasRadio = true;
    constexpr static bool kHasGps = true;
    constexpr static bool kHasDisplayBusyWake = true;

    struct Spi {
        constexpr static uint8_t Sck = 10;
        constexpr static uint8_t Miso = 38; 
        constexpr static uint8_t Mosi = 9;
    };

    struct Display {
        constexpr static uint8_t Cs = 5;
        constexpr static uint8_t Res = 23;
        constexpr static uint8_t Dc = 18; // Could be 9 bit transfer and avoid this pin
        constexpr static uint8_t Busy = 35; // RTC required // Input only pin
    };

    struct Lora {
        constexpr static uint8_t Cs = 26; // RTC reqired
        constexpr static uint8_t Res = 19;
        constexpr static uint8_t Busy = 37; // Input only pin
        constexpr static uint8_t Dio1 = 36; // IRQ // Input only pin
    };

    struct Gps {
        constexpr static uint8_t Rx = 39; // Input only pin
        constexpr static uint8_t Vcc = 27; // RTC required
        constexpr static auto BaudRate = 115200;
    };

    constexpr static uint8_t kAdcPin = 34;
    constexpr static uint8_t kLightPin = 25; // RTC required
    constexpr static uint8_t kSpeakerPin = 22;
    constexpr static uint8_t kVibratorPin = 21;
    constexpr static uint8_t kVoltageSelectPin = 13; // RTC required
};

// Minor changes to accomodate HW_3 issues into a smaller board
struct HW_4 : public HW_3 {
    constexpr static uint8_t kVersion = 4;
    // constexpr static bool kHasRadio = false;
    // constexpr static bool kHasGps = false;
    // constexpr static bool kHasDisplayBusyWake = false;
    // constexpr static bool kHasLowVoltage = false;

    struct Touch {
        enum PadNames {BotR /*Down*/, TopR /*Up*/, TopL /*Menu*/, BotL /*Back*/};
        constexpr static std::array<uint8_t, 4> Pad = {{7, 2, 4, 6}};
    };

    struct Gps {
        constexpr static uint8_t Rx = 39; // Input only pin
        constexpr static uint8_t Vcc = 12; // RTC required
        constexpr static auto BaudRate = 115200;
    };

    constexpr static uint8_t kVoltageSelectPin = 4; // RTC required
};

// Tentative changes for ECOV3 chip (ESP32-PICO-V3)
struct HW_5 : public HW_4 {
    constexpr static uint8_t kVersion = 5;
    constexpr static bool kHasGps = false;

    // Gps::set() still drives and holds Vcc: keep it off GPIO12, the vibrator
    struct Gps {
        constexpr static uint8_t Rx = -1;
        constexpr static uint8_t Vcc = -1;
        constexpr static auto BaudRate = 115200;
    };

    // Pads 8/7/6 = DIO1, MISO, BUSY in U9's order
    struct Lora {
        constexpr static uint8_t Cs = 26; // Pad 15 // RTC required
        constexpr static uint8_t Res = 21; // Pad 42
        constexpr static uint8_t Busy = 37; // Pad 6 // Input only pin
        constexpr static uint8_t Dio1 = 39; // Pad 8 // IRQ // RTC required // Input only pin
    };

    constexpr static uint8_t kVibratorPin = 12; // Pad 18 // VDD_SDIO strap: R17's 100k pull-down on Q7's gate keeps it low

    // GPIO18/23 are NC. GPIO7/8 are VDD_SDIO pads (off in deep sleep, pulled up at reset):
    // fine for CS and DC, RES has a 100k pull-up so it needs an always powered pad
    struct Display {
        constexpr static uint8_t Cs = 7;
        constexpr static uint8_t Res = 5;
        constexpr static uint8_t Dc = 8;
        constexpr static uint8_t Busy = 35; // RTC required // Input only pin
    };

    // GPIO7/8 are free; the in-package flash uses unbonded pads such as GPIO18 (WP), skip 18 and 23
    constexpr static uint64_t kKeepGpios = (HW_4::kKeepGpios & ~(0b11ull << 7)) | (1ull << 18) | (1ull << 23);
};

// New board based on ESP32-S3-FN8
struct HW_10 {
    constexpr static uint8_t kVersion = 10;
    constexpr static HW_chips kChipType = HW_chips::ESP_32_S3;
    constexpr static InputType kInputType = InputType::TOUCH;
    constexpr static bool kFlipDisplay = true; // Default of the Flip 180 setting
    // Sadly the feature makes the SoC off...
    constexpr static bool kHasLowVoltage = false;
    constexpr static bool kVoltageSelectInverted = true /*false*/; // TEMPORARY
    constexpr static bool kHasRadio = true;
    constexpr static bool kHasGps = true;
    constexpr static bool kHasDisplayBusyWake = true;
    constexpr static uint64_t kKeepGpios = ~0ull; // No cold-boot input loop

    struct Touch {
        enum PadNames {BotR /*Down*/, TopR /*Up*/, TopL /*Menu*/, BotL /*Back*/};
        constexpr static std::array<uint8_t, 4> Pad = {{1,4,8,6}};
    };

    struct Spi {
        constexpr static uint8_t Sck = 19;
        constexpr static uint8_t Miso = 34; //DIO1 // 17;
        constexpr static uint8_t Mosi = 18;
    };

    struct Display {
        constexpr static uint8_t Cs = 20;
        constexpr static uint8_t Res = 10; // NOT ALLOWED 22
        constexpr static uint8_t Dc = 21; // Could be 9 bit transfer
        constexpr static uint8_t Busy = 7;
    };

    struct Lora {
        // constexpr static uint8_t Cs = 35; // PULL UP REQUIRED
        // TEMPORARY TEST
        constexpr static uint8_t Cs = 2; // PULL UP REQUIRED
        

        constexpr static uint8_t Res = 38; //13;
        constexpr static uint8_t Busy = 36;
        constexpr static uint8_t Dio1 = 17; // MISO // 34; // IRQ?
        
        // constexpr static uint8_t Dio2 = 33; // Needed? NO
        //constexpr static uint8_t Vcc = ?; // Can it share with RES? 0.3uA/3.3V, not needed!
    };

    struct Gps {
        constexpr static uint8_t Tx = 38;  // Not need to TX to the GPS
        constexpr static uint8_t Rx = 37;
        constexpr static uint8_t Vcc = 11;
        constexpr static auto BaudRate = 115200;
    };

    constexpr static uint8_t kAdcPin = 9;
    // constexpr static uint8_t kRtcIntPin = 1;
    constexpr static uint8_t kLightPin = 12;
    constexpr static uint8_t kSpeakerPin = 2;
    constexpr static uint8_t kVibratorPin = 14;
    constexpr static uint8_t kVoltageSelectPin = 5;
};

// Watchy v1.0, partial support
struct Watchy_1 : public HW_1 {
    constexpr static bool kHasLowVoltage = false;
    constexpr static InputType kInputType = InputType::BUTTONS;
    constexpr static bool kFlipDisplay = false;

    struct Buttons {
        // Same order as Touch::PadNames. High when pressed // RTC required
        constexpr static std::array<uint8_t, 4> Pins = {{4,32,25,26}};
    };

    constexpr static uint8_t kAdcPin = 33;
    constexpr static uint8_t kLightPin = -1;
    constexpr static uint8_t kSpeakerPin = -1;
    constexpr static uint8_t kVibratorPin = 13;
    constexpr static uint8_t kVoltageSelectPin = -1;

    // Unused: RTC (PCF8563) interrupt on 27, I2C on 21 (SDA) and 22 (SCL)
};

#define CONCAT(a, b) a##b
#define HW_TYPE(version) CONCAT(HW_, version)

#if CONFIG_LIGHTINK_WATCHY
using HW = Watchy_1;
#else
using HW = HW_TYPE(HW_VERSION);
#endif
