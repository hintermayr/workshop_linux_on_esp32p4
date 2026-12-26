ESP32-P4 NoMMU-Linux: read-only romfs stored in SPI flash.

This filesystem lives in the "rootfs" flash partition (offset 0x720000) and is
memory-mapped by the ESP-IDF boot shim into the CPU flash window. The Linux
MTD_ROM/physmap driver exposes it as /dev/mtd0; mount it with:

    mount -t romfs /dev/mtdblock0 /mnt

Read-only data served this way costs no PSRAM (it is read in place from the
flash cache window), unlike the RAM-loaded initramfs. Executable XIP from here
is NOT possible on RISC-V (the -fPIC GOT is accessed PC-relative, so it reads
the unrelocated flash GOT) -- data files only.
