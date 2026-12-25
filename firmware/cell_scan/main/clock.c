#include "clock.h"

#include <stdlib.h>

#include "sdr_os.h"
#include "soc/rtc.h"
#include "store.h"

#define P sdr_console_printf

/* kDefaultCalibration of the watch (main/time.h): no sync has corrected it yet */
enum { watch_default = 15997810 };

/* A 32 kHz period on the 40 MHz crystal, us << 19. 0.5 s: a crystal cycle is 0.05 ppm of it, the result's step 0.06 */
static uint32_t measure(void) { return rtc_clk_cal(CLK_CAL_32K_XTAL, 16384); }

int clock_xtal_ppb(int32_t *ppb)
{
	rtc_clk_32k_enable_external();
	sdr_sleep_ms(50);
	const uint32_t a = measure(), b = measure();
	if (!a || !b) {
		P("clock: no 32 kHz input\n");
		return -1;
	}
	if (abs((int)(a - b)) > 16) { /* 1 ppm */
		P("clock: the 32 kHz input is not steady (%lu, %lu)\n", (unsigned long)a, (unsigned long)b);
		return -1;
	}
	uint32_t truth;
	if (store_watch_calibration(&truth) != 0 || truth == watch_default) {
		P("clock: 32 kHz measured (%lu), but the watch has not calibrated it: sync the time twice with the watch's\n"
		  "       firmware, some hours apart, and leave it an hour more to save it\n", (unsigned long)a);
		return -1;
	}
	/* The same period counted with a fast crystal comes out longer */
	const int64_t sum = (int64_t)a + b;
	*ppb = (int32_t)((sum - 2 * (int64_t)truth) * 1000000000 / (2 * (int64_t)truth));
	P("clock: the 40 MHz crystal is %+.2f ppm off the watch's 32 kHz clock\n", *ppb / 1000.0);
	return 0;
}
