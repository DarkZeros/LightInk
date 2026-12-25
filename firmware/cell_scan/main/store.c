#include "store.h"

#include <stdlib.h>
#include <string.h>

#include "nvs.h"
#include "nvs_flash.h"
#include "sdr_os.h"

static const char space[] = "cell_scan", key[] = "xtal_ppb";

void store_init(void)
{
	const esp_err_t err = nvs_flash_init();
	if (err != ESP_OK) sdr_console_printf("nvs: %s, nothing will be kept\n", esp_err_to_name(err));
}

int store_xtal_load(int32_t *ppb)
{
	nvs_handle_t h;
	if (nvs_open(space, NVS_READONLY, &h) != ESP_OK) return -1;
	const esp_err_t err = nvs_get_i32(h, key, ppb);
	nvs_close(h);
	return err == ESP_OK ? 0 : -1;
}

static int change(const int32_t *ppb)
{
	nvs_handle_t h;
	if (nvs_open(space, NVS_READWRITE, &h) != ESP_OK) return -1;
	esp_err_t err = ppb ? nvs_set_i32(h, key, *ppb) : nvs_erase_key(h, key);
	if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
	if (err == ESP_OK) err = nvs_commit(h);
	nvs_close(h);
	return err == ESP_OK ? 0 : -1;
}

int store_xtal_save(int32_t ppb) { return change(&ppb); }
int store_xtal_clear(void) { return change(NULL); }

/* The watch's settings blob (main/settings_table.cpp): a format byte, then records of id, length, data */
int store_watch_calibration(uint32_t *cal)
{
	enum { format = 1, id_calibration = 60 };
	nvs_handle_t h;
	size_t size = 0;
	uint8_t *blob = NULL;
	int ret = -1;
	if (nvs_open("lightink", NVS_READONLY, &h) != ESP_OK) return -1;
	if (nvs_get_blob(h, "settings", NULL, &size) == ESP_OK && size > 1 && (blob = malloc(size)) &&
	    nvs_get_blob(h, "settings", blob, &size) == ESP_OK && blob[0] == format) {
		for (size_t i = 1; i + 2 <= size && i + 2 + blob[i + 1] <= size; i += 2U + blob[i + 1]) {
			if (blob[i] != id_calibration || blob[i + 1] != sizeof(*cal)) continue;
			memcpy(cal, blob + i + 2, sizeof(*cal));
			ret = 0;
		}
	}
	free(blob);
	nvs_close(h);
	return ret;
}
