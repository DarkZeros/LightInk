#include <inttypes.h>

#include <magic_enum.hpp>

#include "display.h"

struct DeepSleepState {
  // This is needed because the HW pin is not properly wired to a RTC GPIO
  [[no_unique_address]] struct BusyWait {
    constexpr static auto kStartWait = 25'000u; // Super low value to start with
    constexpr static auto kReduce = 500u;
    constexpr static auto kWaitStep = 100u;

    uint32_t currentWait {kStartWait};
    uint8_t missedTimes {0};
  } busyWait[magic_enum::enum_count<DisplayMode>() * !HW::kHasDisplayBusyWake];

  // Display minute update variables
  uint8_t currentMinutes {0};
  uint8_t stepSize {1};
  int8_t minutes {10};
  bool redrawDec {false};
  bool redrawBattery {false};
  bool displayBusy {false};

  // ext1 masks (RTC IO numbers): BUSY during a refresh, DIO1 otherwise, 0 if not listening
  uint32_t busyWakePin {0};
  uint32_t radioWakePin {0};

  // Light
  uint8_t lightPad {0};
};

extern struct DeepSleepState kDSState;

extern void wake_stub_deepsleep(void);