#include "vibrator.h"
#include "hardware.h"
#include "trace.h"

#include <mutex>

#include "driver/gpio.h"
#include "Arduino.h"

void Vibrator::play(std::initializer_list<uint16_t> pattern) {
  // Two patterns at once would end up in one, with the pauses of neither
  static std::mutex sPlaying;
  const std::lock_guard lock{sPlaying};

  static constexpr gpio_config_t kConf = {
    .pin_bit_mask = (1ULL<<HW::kVibratorPin),
    .mode = GPIO_MODE_OUTPUT,
    .pull_up_en = GPIO_PULLUP_DISABLE,
    .pull_down_en = GPIO_PULLDOWN_DISABLE,
    .intr_type = GPIO_INTR_DISABLE,
  };

  //Configure GPIO with the given settings
  gpio_config(&kConf);
  Trace::vibrator(pattern);

  bool on = false;
  for (const auto ms : pattern) {
    gpio_set_level((gpio_num_t)HW::kVibratorPin, on = !on);
    delay(ms);
  }
  gpio_set_level((gpio_num_t)HW::kVibratorPin, 0);
}
