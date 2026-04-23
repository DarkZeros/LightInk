#include "buttons.h"

#include "driver/rtc_io.h"
#include "esp_sleep.h"

// The boards without buttons don't have the pins
#if CONFIG_LIGHTINK_WATCHY
namespace {
  // Through the RTC mux: app_main() turns the digital inputs off
  uint64_t pressedPins() {
    uint64_t pins = 0;
    for (const auto pin : HW::Buttons::Pins)
      if (rtc_gpio_get_level((gpio_num_t)pin))
        pins |= 1ULL << pin;
    return pins;
  }
}

void ButtonInput::setUp(bool onlyMenuLight) {
  mWakePins = 0;
  for (auto i = 0; i < HW::Buttons::Pins.size(); i++) {
    const auto pin = (gpio_num_t)HW::Buttons::Pins[mSettings.mMap[i]];
    rtc_gpio_init(pin);
    rtc_gpio_set_direction(pin, RTC_GPIO_MODE_INPUT_ONLY);
    if (!onlyMenuLight || i == HW::Touch::TopL || i == HW::Touch::BotL)
      mWakePins |= 1ULL << pin;
  }
}

void ButtonInput::enable() const {
  esp_sleep_enable_ext1_wakeup(mWakePins, ESP_EXT1_WAKEUP_ANY_HIGH);
}

void ButtonInput::disable() const {
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT1);
}

InputInterface::Btn ButtonInput::toBtn(uint64_t pins) const {
  uint8_t bitmask {};
  for (auto i = 0; i < HW::Buttons::Pins.size(); i++)
    bitmask |= ((pins >> HW::Buttons::Pins[mSettings.mMap[i]]) & 1) << i;
  return (Btn)bitmask;
}

std::vector<uint16_t> ButtonInput::readAll() const {
  std::vector<uint16_t> res;
  for (const auto i : mSettings.mMap)
    res.emplace_back(rtc_gpio_get_level((gpio_num_t)HW::Buttons::Pins[i]));
  return res;
}

InputInterface::Btn ButtonInput::read() const {
  return toBtn(esp_sleep_get_ext1_wakeup_status()); // It may be released already
}

InputInterface::Btn ButtonInput::poll() const {
  return toBtn(pressedPins());
}
#endif
