/*
 * microSD (TF) card via SDMMC 4-bit for the Waveshare ESP32-P4 Module DevKit.
 * Pins: CLK=43, CMD=44, D0..D3=39..42, card power enable = GPIO45 (active low).
 * Mounts a FAT filesystem at /sdcard.
 */

#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include "storage.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdmmc_host.h"
#include "driver/gpio.h"

#define SD_CLK  43
#define SD_CMD  44
#define SD_D0   39
#define SD_D1   40
#define SD_D2   41
#define SD_D3   42
#define SD_PWR_EN 45          /* active low: drive low to power the card */
#define MOUNT_POINT "/sdcard"

static const char *TAG = "sd";
static sdmmc_card_t *s_card;

esp_err_t sd_mount(void)
{
	/* Enable card power (GPIO45 low). */
	gpio_config_t io = {
		.pin_bit_mask = 1ULL << SD_PWR_EN,
		.mode = GPIO_MODE_OUTPUT,
	};
	gpio_config(&io);
	gpio_set_level(SD_PWR_EN, 0);

	sdmmc_host_t host = SDMMC_HOST_DEFAULT();
	sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
	slot.width = 4;
	slot.clk = SD_CLK;
	slot.cmd = SD_CMD;
	slot.d0 = SD_D0;
	slot.d1 = SD_D1;
	slot.d2 = SD_D2;
	slot.d3 = SD_D3;
	slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

	esp_vfs_fat_sdmmc_mount_config_t mcfg = {
		.format_if_mount_failed = false,
		.max_files = 5,
		.allocation_unit_size = 16 * 1024,
	};

	esp_err_t err = esp_vfs_fat_sdmmc_mount(MOUNT_POINT, &host, &slot,
						&mcfg, &s_card);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "mount failed: %s", esp_err_to_name(err));
		return err;
	}
	ESP_LOGI(TAG, "mounted %s", MOUNT_POINT);
	return ESP_OK;
}

void sd_info(void)
{
	if (!s_card) {
		printf("SD not mounted\n");
		return;
	}
	printf("Card : %s\n", s_card->cid.name);
	printf("Type : %s\n", (s_card->ocr & (1 << 30)) ? "SDHC/SDXC" : "SDSC");
	printf("Size : %llu MB\n",
	       ((uint64_t)s_card->csd.capacity * s_card->csd.sector_size) / (1024 * 1024));
	printf("Speed: %lu kHz\n", (unsigned long)s_card->max_freq_khz);
}

void sd_ls(void)
{
	if (!s_card) {
		printf("SD not mounted\n");
		return;
	}
	DIR *d = opendir(MOUNT_POINT);
	if (!d) {
		printf("cannot open %s\n", MOUNT_POINT);
		return;
	}
	struct dirent *e;
	printf("%s:\n", MOUNT_POINT);
	while ((e = readdir(d)) != NULL)
		printf("  %s%s\n", e->d_name, (e->d_type == DT_DIR) ? "/" : "");
	closedir(d);
}

int sd_write_test(void)
{
	if (!s_card) {
		printf("SD not mounted\n");
		return -1;
	}
	FILE *f = fopen(MOUNT_POINT "/p4test.txt", "w");
	if (!f) {
		printf("open for write failed\n");
		return -1;
	}
	fprintf(f, "Hello from the ESP32-P4 FreeRTOS mini-OS!\n");
	fclose(f);
	printf("wrote %s/p4test.txt\n", MOUNT_POINT);
	return 0;
}
