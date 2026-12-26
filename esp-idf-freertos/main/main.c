/*
 * Waveshare ESP32-P4 Module DevKit
 * Variant 1: ESP-IDF + FreeRTOS "mini OS"
 *
 * On boot it prints a banner, starts a background heartbeat task (to show
 * FreeRTOS multitasking is live), and drops you into an interactive shell
 * over the console. Type `help` for the command list.
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_console.h"
#include "esp_log.h"
#include "esp_chip_info.h"
#include "esp_system.h"

#include "shell_cmds.h"
#include "net.h"
#include "storage.h"

static const char *TAG = "p4-os";

/* Background task: proves the scheduler keeps running under the shell. */
static void heartbeat_task(void *arg)
{
    uint32_t beat = 0;
    while (1) {
        /* Deliberately quiet: logs to the default log channel, not stdout,
         * so it does not fight with the interactive prompt. */
        ESP_LOGD(TAG, "heartbeat %" PRIu32, ++beat);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void print_banner(void)
{
    esp_chip_info_t info;
    esp_chip_info(&info);

    printf("\n");
    printf("  ______ _____ _____  ____ ___      _____  _  _   \n");
    printf(" |  ____/ ____|  __ \\|___ \\__ \\    |  __ \\| || |  \n");
    printf(" | |__ | (___ | |__) | __) | ) |___| |__) | || |_ \n");
    printf(" |  __| \\___ \\|  ___/ |__ < / // __|  ___/|__   _|\n");
    printf(" | |____ ____) | |    ___) / /_\\__ \\ |       | |  \n");
    printf(" |______|_____/|_|   |____/____|___/_|       |_|  \n");
    printf("\n");
    printf(" FreeRTOS mini-OS on the Waveshare ESP32-P4 Module DevKit\n");
    printf(" RISC-V cores: %d   |   IDF: built-in console shell\n", info.cores);
    printf(" Type 'help' and press Enter.\n\n");
}

void app_main(void)
{
    print_banner();

    xTaskCreate(heartbeat_task, "heartbeat", 2048, NULL, 1, NULL);

    /* Bring up peripherals: SD card and Ethernet (DHCP). Failures are
     * non-fatal — the shell still comes up so you can diagnose. */
    if (sd_mount() == ESP_OK)
        ESP_LOGI(TAG, "SD card ready at /sdcard");
    net_start();

    /* --- Set up the interactive REPL on whichever console is configured. */
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_config = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_config.prompt = "p4>";
    repl_config.max_cmdline_length = 256;

#if defined(CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG)
    esp_console_dev_usb_serial_jtag_config_t dev_config =
        ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_usb_serial_jtag(&dev_config, &repl_config, &repl));
#elif defined(CONFIG_ESP_CONSOLE_UART_DEFAULT) || defined(CONFIG_ESP_CONSOLE_UART_CUSTOM)
    esp_console_dev_uart_config_t dev_config = ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_uart(&dev_config, &repl_config, &repl));
#else
#error "No supported console configured. Pick USB-Serial-JTAG or UART in menuconfig."
#endif

    /* Built-in `help`, plus our own commands. */
    ESP_ERROR_CHECK(esp_console_register_help_command());
    register_shell_commands();

    ESP_ERROR_CHECK(esp_console_start_repl(repl));
}
