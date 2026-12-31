/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* The console of the watch's cell scanner, after NoModem's apps/cell_scan/main/app_main.c. Receive only. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"

#include <esp_sdr/esp_sdr.h>

#include "board.h"
#include "clock.h"
#include "esp_sdr_level.h"
#include "lab_shell.h"
#include "lte_phy_internal.h" /* pusch_arena_init() */
#include "scan.h"
#include "sdr_os.h"
#include "store.h"

#define P sdr_console_printf

/* Every FDD band the receiver reaches, in kHz */
static const int32_t all_ranges[][2] = {
	{1840000, 1880000}, {1930000, 2020000}, {2110000, 2200000}, {2350000, 2360000}, {2620000, 2690000},
};

/* Aliases of cells 16 MHz away cost sensitivity at 16 MS/s: a filter just wider than the band that is sampled */
enum { bandwidth_mhz = 17 };

static struct cell cells[SCAN_CELLS_MAX];
static int ncells;
static int start_rc = -1;		/* 0: the radio and the scan's buffers are up */
static int gain_fixed = -1;		/* Set by hand, -1: from the level */

/* Where the crystal's value comes from, which says how far around it a cell is looked for */
static enum { XTAL_UNKNOWN, XTAL_CLOCK, XTAL_CELL } xtal;
static int shifts(void)			/* Of 4.9 kHz: about 2.4 ppm at 2 GHz */
{
	return xtal == XTAL_CELL ? 3 : xtal == XTAL_CLOCK ? 5 : CS_SHIFTS_WIDE;
}

static int32_t mhz_to_khz(const char *s) { return (int32_t)lroundf(strtof(s, NULL) * 10.0f) * 100; }

/* The highest gain that no signal of the range overloads. One for the whole range: its levels then compare */
static void set_gain(int32_t lo, int32_t hi)
{
	enum { step_khz = 5000, down = 3 };
	static const float loud = 90.0f;	/* Of 512: 15 dB for LTE's peaks and fading */
	int gain = esp_sdr_rx_gain_max();
	if (gain_fixed >= 0) {
		(void)esp_sdr_rx_set_gain(gain_fixed);
		return;
	}
	(void)esp_sdr_rx_set_gain(gain);
	float top = 0.0f;
	for (int32_t khz = lo;; khz += step_khz) {
		float rms;
		unsigned clipped;
		if (khz > hi) khz = hi;
		if (scan_tune(khz) == 0) {
			while (esp_sdr_rx_level(&rms, &clipped) == 0) {
				if ((rms <= loud && clipped == 0) || gain < down) {
					top = fmaxf(top, rms);
					break;
				}
				gain -= down;
				top = 0.0f;
				(void)esp_sdr_rx_set_gain(gain);
			}
		}
		if (khz == hi) break;
	}
	P("gain: %d of %d, level up to %.0f of 512\n", gain, esp_sdr_rx_gain_max(), top);
}

/* The strongest cell gives the crystal's error better than the clock does: kept for the next start */
static void calibrate(void)
{
	enum { tolerance_ppb = 1000 };	/* Cells differ a little */
	int32_t ppb, stored;
	int which;
	if (scan_xtal_measure(cells, ncells, &ppb, &which) != 0) return;
	P("crystal: %+.2f ppm by the cell at %ld.%ld MHz, PCI %d", ppb / 1000.0, (long)(cells[which].khz / 1000),
	  (long)(cells[which].khz % 1000 / 100), cells[which].pci);
	if (labs(ppb) > SCAN_XTAL_MAX_PPB) {
		P(": more than it can be, not used\n");
		return;
	}
	if (store_xtal_load(&stored) == 0 && labs(stored - ppb) <= tolerance_ppb) {
		P(", as stored\n");
		ppb = stored;
	} else {
		P(", %s\n", store_xtal_save(ppb) == 0 ? "stored" : "NOT stored (nvs error)");
	}
	xtal = XTAL_CELL;
	(void)esp_sdr_set_freq_corr_ppb(ppb);
}

static void scan_ranges(const int32_t (*ranges)[2], int n)
{
	ncells = 0;
	for (int i = 0; i < n && ncells < SCAN_CELLS_MAX; i++) {
		set_gain(ranges[i][0], ranges[i][1]);
		ncells += scan_run(ranges + i, 1, 100, shifts(), cells + ncells, SCAN_CELLS_MAX - ncells);
		if (i + 1 < n) P("scan: next range in 2 s, any key ends here\n");
		for (int t = 0; i + 1 < n && t < 20; t++) {
			sdr_sleep_ms(100);
			if (sdr_console_getc() >= 0) n = i + 1;
		}
	}
	scan_print(cells, ncells);
	calibrate();
}

/* scan | scan <band> | scan <from MHz> <to MHz> */
static void cmd_scan(char **w, int n)
{
	int32_t r[1][2] = {{0, 0}};
	if (n == 1) {
		scan_ranges(all_ranges, sizeof(all_ranges) / sizeof(all_ranges[0]));
		return;
	}
	if (n == 3) {
		r[0][0] = mhz_to_khz(w[1]);
		r[0][1] = mhz_to_khz(w[2]);
	} else {
		const int band = atoi(w[1]);
		for (int32_t khz = 1840000; band > 0 && khz <= 2780000; khz += 100) {
			if (scan_band(khz) != band) continue;
			if (!r[0][0]) r[0][0] = khz;
			r[0][1] = khz;
		}
	}
	if (r[0][0] == 0 || r[0][1] < r[0][0]) P("scan: bands 1, 2, 3 (from 1840 MHz), 4, 7, 25, 30, 66 and 70, or two frequencies in MHz\n");
	else scan_ranges(r, 1);
}

static void cmd_lock(char **w, int n)
{
	const int32_t khz = mhz_to_khz(w[1]);
	set_gain(khz, khz);
	scan_lock(khz, n == 3 ? atoi(w[2]) : -1, shifts());
}

/* One point of the raster with every step printed */
static void cmd_diag(char **w)
{
	const int32_t khz = mhz_to_khz(w[1]), r[1][2] = {{khz, khz}};
	set_gain(khz, khz);
	scan_diag = 1;
	P("diag: crystal %+.2f ppm\n", esp_sdr_get_freq_corr_ppb() / 1000.0);
	ncells = scan_run(r, 1, 100, CS_SHIFTS_WIDE, cells, SCAN_CELLS_MAX);
	scan_diag = 0;
	scan_print(cells, ncells);
}

/* level <MHz>: each gain, to see that the receiver works at all */
static void cmd_level(char **w)
{
	const int rc = scan_tune(mhz_to_khz(w[1]));
	if (rc != 0) {
		P("level: can't tune there (%d)\n", rc);
		return;
	}
	for (int gain = 0; gain <= esp_sdr_rx_gain_max(); gain += 5) {
		float rms;
		unsigned clipped;
		(void)esp_sdr_rx_set_gain(gain);
		const int err = esp_sdr_rx_level(&rms, &clipped);
		if (err != 0) P("level: gain %d: no capture (%d)\n", gain, err);
		else P("level: gain %2d: rms %.1f, clipped %u.%u%%\n", gain, rms, clipped / 10, clipped % 10);
	}
}

/* nr | nr <band> | nr <MHz> */
static void cmd_nr(char **w, int n)
{
	const float v = n == 2 ? strtof(w[1], NULL) : 0.0f;
	(void)esp_sdr_rx_set_gain(gain_fixed >= 0 ? gain_fixed : esp_sdr_rx_gain_max() * 2 / 3);
	nr_scan(v < 1000.0f ? (int)v : 0, v < 1000.0f ? 0 : (int32_t)lroundf(v * 1000.0f), xtal == XTAL_CELL);
}

/* The clock's value, if it has one */
static int32_t from_clock(void)
{
	int32_t ppb = 0;
	xtal = clock_xtal_ppb(&ppb) == 0 && labs(ppb) <= SCAN_XTAL_MAX_PPB ? XTAL_CLOCK : XTAL_UNKNOWN;
	return xtal == XTAL_CLOCK ? ppb : 0;
}

static void cmd_xtal(char **w, int n)
{
	int32_t ppb;
	if (n == 2 && !strcmp(w[1], "clear")) {
		P("xtal: %s\n", store_xtal_clear() == 0 ? "cleared" : "NOT cleared (nvs error)");
		(void)esp_sdr_set_freq_corr_ppb(from_clock());
	} else {
		P("xtal: %+.2f ppm in use, from %s; ", esp_sdr_get_freq_corr_ppb() / 1000.0,
		  xtal == XTAL_CELL ? "a cell" : xtal == XTAL_CLOCK ? "the 32 kHz clock" : "nowhere");
		if (store_xtal_load(&ppb) == 0) P("%+.2f ppm stored\n", ppb / 1000.0);
		else P("nothing stored\n");
		(void)clock_xtal_ppb(&ppb);
	}
}

static bool run(char **w, int n)
{
	static const char *const radio[] = {"scan", "nr", "lock", "diag", "level", "gain"};
	for (size_t i = 0; start_rc != 0 && i < sizeof(radio) / sizeof(radio[0]); i++) {
		if (strcmp(w[0], radio[i])) continue;
		P("%s: the radio did not start (%d)\n", w[0], start_rc);
		return true;
	}
	if (!strcmp(w[0], "scan") && n <= 3) cmd_scan(w, n);
	else if (!strcmp(w[0], "lock") && (n == 2 || n == 3)) cmd_lock(w, n);
	else if (!strcmp(w[0], "nr") && n <= 2) cmd_nr(w, n);
	else if (!strcmp(w[0], "diag") && n == 2) cmd_diag(w);
	else if (!strcmp(w[0], "level") && n == 2) cmd_level(w);
	else if (!strcmp(w[0], "xtal")) cmd_xtal(w, n);
	else if (!strcmp(w[0], "selftest")) scan_selftest();
	else if (!strcmp(w[0], "gain") && n == 2) {
		const int max = esp_sdr_rx_gain_max(), gain = strcmp(w[1], "auto") ? atoi(w[1]) : -1;
		gain_fixed = gain < 0 ? -1 : gain > max ? max : gain;
		if (gain_fixed < 0) P("gain: from the level\n");
		else P("gain: %d of %d\n", gain_fixed, max);
	} else if (!strcmp(w[0], "heap")) {
		P("heap: %u free, %u at least, largest %u; stack %u unused\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
		  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),
		  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), (unsigned)uxTaskGetStackHighWaterMark(NULL));
	} else return false;
	return true;
}

static int no_sim(const char *hex, size_t len) { return -1; }
static bool sim_none(void) { return false; }
static const char *sim_clear(void) { return "no SIM in this firmware"; }

static int start(void)
{
	/* The two big blocks first, while the heap is in one piece. selftest needs no more than them */
	int rc = pusch_arena_init();
	if (rc == 0) rc = scan_init(NULL);
	if (rc != 0) {
		P("start: no memory for the search\n");
		return rc;
	}
	store_init();
	int32_t ppb = 0;
	if (store_xtal_load(&ppb) == 0) xtal = XTAL_CELL;
	else ppb = from_clock();
	rc = esp_sdr_set_freq_corr_ppb(ppb);
	if (rc == 0) rc = esp_sdr_rx_set_bandwidth(bandwidth_mhz);
	if (rc == 0) rc = esp_sdr_init();
	return rc;
}

static void scan_task(void *arg)
{
	const char *version = esp_app_get_description()->version;
	P("\ncell_scan %s, watch board v%d, reset %d (receive only)\n", version, CONFIG_LIGHTINK_HW_VERSION, (int)esp_reset_reason());
	start_rc = start();
	if (start_rc != 0) P("start: failed (%d)\n", start_rc);
	else P("ready: crystal %+.2f ppm (%s), gain up to %d\n", esp_sdr_get_freq_corr_ppb() / 1000.0,
	       xtal == XTAL_CELL ? "a cell's, stored" : xtal == XTAL_CLOCK ? "the 32 kHz clock's" : "not known, searching wide",
	       esp_sdr_rx_gain_max());
	P("commands: scan [band | from to], lock <MHz> [PCI], nr [band | MHz], diag <MHz>, level <MHz>, xtal [clear],\n"
	  "          gain <n | auto>, selftest, heap, version, reset\n");
	const struct lab_shell shell = {version, no_sim, sim_none, sim_clear, run};
	lab_shell_run(&shell);
}

void app_main(void)
{
	board_init();
	sdr_os_init();
	esp_log_set_vprintf(sdr_console_vprintf);
	if (xTaskCreatePinnedToCore(scan_task, "scan", 16384, NULL, 5, NULL, 0) != pdPASS) P("start: no memory for the task\n");
}
