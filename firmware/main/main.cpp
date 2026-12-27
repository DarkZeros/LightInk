#include "core.h"
#include "display_test.h"
#include "esp_pm.h"
#include "hardware.h"
#include "soc/gpio_periph.h"
#include "soc/io_mux_reg.h"
#include "watchdog.h"

static Core& getInstance() {
    static Core instance; // Lazily initialized on first call
    return instance;
}

extern "C" {
void app_main(void) {
    Watchdog::start();

    // Deep sleep turns the digital input of most pins back on. In light sleep one that floats
    // near its threshold flips bits in RAM. The drivers turn on the ones they read
    for (int i = 0; i < GPIO_NUM_MAX; i++)
        if (!((HW::kKeepGpios >> i) & 0b1))
            PIN_INPUT_DISABLE(GPIO_PIN_MUX_REG[i]);

    // Enable PM for auto sleep while executing
    static constexpr esp_pm_config_t kPmConfig = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .min_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .light_sleep_enable = true
    };
    esp_pm_configure(&kPmConfig);

    DisplayTest::run(); // Debug only, never returns when enabled
    getInstance();
}
}
