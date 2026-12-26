#pragma once
#include "esp_err.h"

esp_err_t sd_mount(void);   /* mount FAT at /sdcard */
void sd_info(void);         /* print card info */
void sd_ls(void);           /* list /sdcard */
int  sd_write_test(void);   /* write a test file */
