idf_component_register(
    SRCS "boot_shim.c" "kernel_jump.c"
    INCLUDE_DIRS "."
    REQUIRES esp_partition esp_mm esp_psram spi_flash esp_system hal soc
             esp_eth esp_event esp_driver_sdmmc esp_driver_gpio usb
             esp_hw_support
)

# Native-boot attempt: hand off to the Linux kernel relinked at 0x48200000
# (the shim refuses to jump if the reserved region base differs at runtime).
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    SHIM_DO_JUMP=1
    EXPECTED_KADDR=0x48200000
    SHIM_INIT_ETH=1
    SHIM_INIT_SD=1
    SHIM_INIT_USB=1
    SHIM_XIP_PROBE=1
)

# SDMMC build target: default = C6 WiFi co-processor. Build the microSD variant
# with:  idf.py -DSHIM_TARGET_SD=1 build   (and use dts/esp32p4-boot-sd.dts).
# One DW-MSHC + single-slot dw_mmc => exactly one target per build (switchable).
# See docs/2026-12-23-sd-card-bringup-plan.md.
if(SHIM_TARGET_SD)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SHIM_TARGET_SD=1)
endif()
