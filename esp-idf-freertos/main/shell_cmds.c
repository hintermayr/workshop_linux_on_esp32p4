/*
 * Unix-flavoured shell commands for the FreeRTOS mini-OS.
 * Each command is a small function registered with esp_console.
 */

#include <stdio.h>
#include <string.h>
#include <inttypes.h>

#include "esp_console.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_idf_version.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "shell_cmds.h"
#include "net.h"
#include "storage.h"

/* ---- uname: chip / SoC identity ----------------------------------------- */
static int cmd_uname(int argc, char **argv)
{
    esp_chip_info_t info;
    esp_chip_info(&info);

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);

    printf("SoC          : ESP32-P4 (RISC-V)\n");
    printf("Cores        : %d\n", info.cores);
    printf("Silicon rev  : v%d.%d\n", info.revision / 100, info.revision % 100);
    printf("Flash        : %" PRIu32 " MB\n", flash_size / (1024 * 1024));
    printf("ESP-IDF      : %s\n", esp_get_idf_version());
    printf("Kernel       : FreeRTOS (SMP)\n");
    return 0;
}

/* ---- free: heap usage, internal RAM + PSRAM ----------------------------- */
static int cmd_free(int argc, char **argv)
{
    size_t int_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    size_t int_free  = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t ps_total  = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    size_t ps_free   = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);

    printf("             %12s %12s %12s\n", "total", "used", "free");
    printf("Internal  %12u %12u %12u\n",
           (unsigned)int_total, (unsigned)(int_total - int_free), (unsigned)int_free);
    if (ps_total > 0) {
        printf("PSRAM     %12u %12u %12u\n",
               (unsigned)ps_total, (unsigned)(ps_total - ps_free), (unsigned)ps_free);
    } else {
        printf("PSRAM        (not detected / disabled)\n");
    }
    return 0;
}

/* ---- ps: list FreeRTOS tasks ------------------------------------------- */
static int cmd_ps(int argc, char **argv)
{
#if (configUSE_TRACE_FACILITY == 1 && configUSE_STATS_FORMATTING_FUNCTIONS == 1)
    /* ~40 bytes per task is plenty for the formatted line. */
    char *buf = malloc(uxTaskGetNumberOfTasks() * 48 + 128);
    if (!buf) {
        printf("out of memory\n");
        return 1;
    }
    printf("Name             State  Prio   Stack   Num  Core\n");
    vTaskList(buf);
    fputs(buf, stdout);
    free(buf);
#else
    printf("Task stats not compiled in (enable FREERTOS_USE_TRACE_FACILITY).\n");
#endif
    return 0;
}

/* ---- uptime: time since boot ------------------------------------------- */
static int cmd_uptime(int argc, char **argv)
{
    int64_t us = esp_timer_get_time();
    int64_t s = us / 1000000;
    printf("up %lld days, %02lld:%02lld:%02lld\n",
           s / 86400, (s % 86400) / 3600, (s % 3600) / 60, s % 60);
    return 0;
}

/* ---- reboot: restart the SoC ------------------------------------------- */
static int cmd_reboot(int argc, char **argv)
{
    printf("Rebooting...\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
    return 0; /* not reached */
}

/* ---- ip: Ethernet / DHCP status ---------------------------------------- */
static int cmd_ip(int argc, char **argv)
{
	net_print_ip();
	return 0;
}

/* ---- sd: SD card info, listing, write test ----------------------------- */
static int cmd_sd(int argc, char **argv)
{
	if (argc >= 2 && strcmp(argv[1], "write") == 0)
		return sd_write_test();
	sd_info();
	sd_ls();
	return 0;
}

static void reg(const char *cmd, const char *help, esp_console_cmd_func_t fn)
{
    const esp_console_cmd_t c = {
        .command = cmd,
        .help = help,
        .hint = NULL,
        .func = fn,
    };
    ESP_ERROR_CHECK(esp_console_cmd_register(&c));
}

void register_shell_commands(void)
{
    reg("uname",  "Print SoC / kernel identity", &cmd_uname);
    reg("free",   "Show internal RAM and PSRAM usage", &cmd_free);
    reg("ps",     "List running FreeRTOS tasks", &cmd_ps);
    reg("uptime", "Time since boot", &cmd_uptime);
    reg("ip",     "Show Ethernet link / DHCP address", &cmd_ip);
    reg("sd",     "SD card info + list (`sd write` writes a test file)", &cmd_sd);
    reg("reboot", "Restart the board", &cmd_reboot);
}
