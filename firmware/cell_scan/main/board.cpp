#include "board.h"
#include "../../main/hardware.h"

#include "driver/gpio.h"
#include "esp_rom_sys.h"

namespace {
constexpr uint8_t kNone = 0xff;

void drive(uint8_t pin, bool level) {
  if (pin == kNone)
    return;
  gpio_config_t config{};
  config.pin_bit_mask = 1ull << pin;
  config.mode = GPIO_MODE_OUTPUT;
  gpio_set_level(gpio_num_t(pin), level);
  gpio_config(&config);
  // The watch leaves its pads held over a software reset
  gpio_hold_dis(gpio_num_t(pin));
}
} // namespace

void board_init() {
  // As Power::set(true)
  drive(HW::kVoltageSelectPin, !HW::kVoltageSelectInverted);
  drive(HW::kLightPin, false);
  drive(HW::kSpeakerPin, false);
  drive(HW::kVibratorPin, false);
  // Active low: the GPS supply, and the chip selects so the SPI bus stays quiet
  if constexpr (HW::kHasGps)
    drive(HW::Gps::Vcc, true);
  drive(HW::Display::Cs, true);
  if constexpr (HW::kHasRadio)
    drive(HW::Lora::Cs, true);
  esp_rom_delay_us(3000); // The rail's ramp (storage.cpp)
}
