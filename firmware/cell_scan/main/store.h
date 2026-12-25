#pragma once
#include <stdint.h>

/* nvs, shared with the watch: never erased here, even if it can't be read */
void store_init(void);

/* The crystal's error found by a scan, in ppb (positive: it runs fast). 0 or -1 */
int store_xtal_load(int32_t *ppb);
int store_xtal_save(int32_t ppb);
int store_xtal_clear(void);

/* The watch's own 32 kHz calibration: true period of a cycle, in us << 19. 0 or -1 */
int store_watch_calibration(uint32_t *cal);
