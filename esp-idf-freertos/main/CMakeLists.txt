idf_component_register(
    SRCS "main.c" "shell_cmds.c" "net.c" "storage.c"
    INCLUDE_DIRS "."
    REQUIRES console esp_system esp_timer driver spi_flash
             esp_eth esp_netif esp_event
             fatfs esp_driver_sdmmc
)
