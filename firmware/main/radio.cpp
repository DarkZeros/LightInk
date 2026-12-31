#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "esp_system.h"

#include "radio.h"
#include "power.h"
#include "spi.h"

namespace {
  // The radio drives MISO only while selected: its input is on just for that, see app_main()
  struct Hal : ArduinoHal {
    using ArduinoHal::ArduinoHal;
    void spiBeginTransaction() override {
      Spi::misoInput(true);
      ArduinoHal::spiBeginTransaction();
    }
    void spiEndTransaction() override {
      ArduinoHal::spiEndTransaction();
      Spi::misoInput(false);
    }
  } kHal(SPI, SPISettings(10'000'000, MSBFIRST, SPI_MODE0));
}

Module Radio::kModule(&kHal, HW::Lora::Cs, HW::Lora::Dio1, HW::Lora::Res, HW::Lora::Busy);
SX1262 Radio::kChip(&kModule);

RTC_DATA_ATTR bool Radio::kListening {false};

Radio::Radio() {
  if constexpr (!HW::kHasRadio) {
    return;
  }
  kChip.resetOnStartup = false; // Keeps a received packet
  // Only begin() sets it, standby() and sleep() send no opcode at the default of 0 bits
  kModule.spiConfig.widths[RADIOLIB_MODULE_SPI_WIDTH_CMD] = Module::BITS_8;

  // CS is held high in deep sleep: drive it high before releasing the hold
  kModule.hal->pinMode(kModule.getIrq(), kModule.hal->GpioModeInput);
  kModule.hal->pinMode(kModule.getGpio(), kModule.hal->GpioModeInput);
  kModule.init();
  Power::hold((gpio_num_t)HW::Lora::Cs, false);

  // Not a deep sleep wake: the chip may be in any state
  if (esp_reset_reason() != ESP_RST_DEEPSLEEP) {
    sleep();
    loadCapture();
    return;
  }

  // DIO1 (RxDone) woke us
  if (kListening && (esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_EXT1)))
    readLoraPck();
}

bool Radio::isListening() {
  return kListening;
}

void Radio::sleep()
{
  if constexpr (!HW::kHasRadio)
    return;

  kChip.standby(); // SetSleep is only taken in standby
  kChip.sleep(false); // ~0.3 uA @ 3.3V
  // kChip.sleep(); // ~0.7 uA @3.3V
  kListening = false;
}
