# Patches gegen Upstream

Die großen Quellbäume liegen nicht im Repository. Hier stehen die Änderungen
als Patch plus die jeweils passende Version und Konfiguration.

| Datei | Basis | Anwenden |
|---|---|---|
| `linux-6.12-esp32p4.patch` | `linux-6.12.tar.xz` (kernel.org, Vanilla 6.12) | `tar xJf linux-6.12.tar.xz && cd linux-6.12 && patch -p1 < ../linux-6.12-esp32p4.patch` |
| `linux-6.12-esp32p4.config` | dito | als `.config` kopieren, dann `make ARCH=riscv olddefconfig` |
| `buildroot-2026.02.3.patch` | Buildroot, Commit in `buildroot-2026.02.3.upstream.txt` | `git apply` im Buildroot-Clone |
| `buildroot-2026.02.3.config` | dito | als `.config` kopieren; externer Tree: `../buildroot_ext/` (`BR2_EXTERNAL`) |
| `esp-hosted-mcu.patch` | espressif/esp-hosted-mcu, Commit in `esp-hosted-mcu.upstream.txt` | `git apply`; danach `<WLAN-PASSWORT>` und SSID in den sdkconfig-Defaults eintragen |

Der Kernel-Patch enthält unter anderem die eigenen Treiber für den ESP32-P4:

- `arch/riscv/mm/esp32p4-dma.c` (DMA-Kohärenz ohne MMU), Anpassungen in
  `head.S`, `entry.S`, `setup.c`, `traps.c` (M-Mode-Boot ohne SBI)
- `drivers/irqchip/irq-esp32p4-clic.c` (CLIC-Interrupt-Controller)
- `drivers/clocksource/timer-esp32p4-systimer.c` (System-Timer-Tick)
- `drivers/tty/serial/esp32_usj_serial.c` und `esp32_uart*.c` (Konsole)
- `drivers/net/ethernet/stmicro/stmmac/dwmac-esp32p4.c` (Ethernet-Glue) +
  `drivers/net/phy/icplus.c`
- `drivers/mmc/host/dw_mmc*.c` (SDIO zum ESP32-C6, Sub-Block-Read-Fix)
- `drivers/net/wireless/esp_hosted/` (esp-hosted-Linux-Treiber, SDIO-Transport)
- `drivers/video/fbdev/esp32p4-dsi.c` (MIPI-DSI-Host, D-PHY, JD9165-Panel,
  BRG/GDMA-Scanout, fbcon)
- `drivers/input/touchscreen/esp32p4-gt911.c` (GT911 über Bit-Bang-I2C)
- `drivers/usb/dwc2/` (USB-Host-Parameter)

Die zugehörigen Device Trees stehen in `../dts/`, die Hintergründe im Buch
und in `../docs/`.
