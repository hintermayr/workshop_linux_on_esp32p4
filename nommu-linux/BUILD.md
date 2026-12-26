# Variant 3 — NoMMU-Linux 6.12 on the Waveshare ESP32-P4 Module DevKit

Verified build & flash reference for the mainline-Linux variant. Every command
below was exercised on real hardware during bring-up. This is engineering
documentation, not the book.

## 0. What this is

A mainline Linux 6.12 kernel running **M-mode kernel + U-mode userspace** on the
ESP32-P4's RISC-V cores **without an MMU** (PMP only). An ESP-IDF "boot shim"
(itself an M-mode app) brings up clocks/PSRAM/Ethernet/SD, copies the kernel
`Image` + device tree into PSRAM, sets PMP, and jumps to Linux. Userspace is a
BusyBox **bFLT flat** rootfs embedded as an initramfs.

Boot chain: ESP-IDF 2nd-stage bootloader → boot shim (M-mode) → Linux.

## 1. Prerequisites

- ESP-IDF exported in the shell (`. ~/esp/esp-idf/export.sh`), target esp32p4.
- The buildroot-built cross toolchain, already present in-tree:
  `nommu-linux/_buildroot/output/host/bin` (prefix
  `riscv32-buildroot-linux-uclibc-`, rv32imac, uClibc, bFLT-capable via elf2flt).
- `dtc` (also in the buildroot host bin).
- Board on `/dev/ttyACM0` (USB-Serial-JTAG). Flashing this board is the only
  hardware action this guide performs.

```sh
export PATH=$PWD/nommu-linux/_buildroot/output/host/bin:$PATH
export ARCH=riscv CROSS_COMPILE=riscv32-buildroot-linux-uclibc-
```

## 1a. One-shot build

To build every artifact (initramfs → kernel → DTB → shim) and print a
verification summary with sizes and sha256, run from `nommu-linux/`:

```sh
./build-all.sh          # writes a full log to logs/build-all.log
```

It flashes nothing. The per-step detail below (§2–§5) documents what it runs.

## 2. Build the kernel

The tree's `.config` is already configured for the P4 (M-mode, CLIC, systimer,
UART0 console `ttyS0` on the on-board CH343 (plus the esp32-usj driver for the
native USB port), stmmac+dwmac-esp32p4 Ethernet, dw_mmc SD, MTD/romfs, the
embedded initramfs, non-coherent DMA, KALLSYMS/STACKTRACE for debugging). To rebuild after a config change:
`./scripts/config --enable X; make olddefconfig`.

```sh
cd nommu-linux/kernel/linux-6.12
make -j"$(nproc)" Image
# -> arch/riscv/boot/Image   (kernel + embedded initramfs, ~5.8 MB; must stay < 6 MiB)
```

Key config facts: `CONFIG_PAGE_OFFSET=0x48200000` (must match the shim's PSRAM
region base), `CONFIG_HZ=100`, FPU off, `CONFIG_INITRAMFS_SOURCE` points at
`nommu-linux/initramfs/rootfs_direct.cpio`.

## 3. Build the device tree

```sh
cd nommu-linux/dts
dtc -I dts -O dtb -o esp32p4-boot.dtb esp32p4-boot.dts
```

The DTS carries: `/memory` at 0x48200000 (26 MiB), a reserved coherent DMA pool
placeholder (0x5fff0000, runtime-patched by the shim), `ethernet@50098000`
(dwmac, rmii, `snps,pbl=1`, `dma-noncoherent`), `mmc@50083000` (dw-mshc),
`chosen/bootargs` (earlycon esp32usj + `console=ttyUSJ0`), and an optional
`mtd-rom` flash-romfs node (placeholder 0x4f1f0000, runtime-patched).

## 4. Build the boot shim

```sh
cd nommu-linux/loader/esp-idf-shim
. ~/esp/esp-idf/export.sh
idf.py build
# -> build/p4_linux_boot_shim.bin          (the M-mode shim app, flashed @0x10000)
#    build/bootloader/bootloader.bin        (2nd-stage bootloader,  flashed @0x2000)
#    build/partition_table/partition-table.bin (flashed @0x8000)
```

The shim: reserves one 2 MiB-aligned PSRAM region (base 0x48200000, 26 MiB),
copies the kernel (flash 0x110000) to the region base and the DTB (flash
0x710000) to the top 64 KiB, allocates + patches the internal-SRAM DMA pool into
the DTB, brings up Ethernet (EMAC+IP101G, then quiesces) and the SD host
(dw-mshc, routes IRQ matrix src 23→CLIC 24), sets PMP entries 9 (U-mode RWX on
PSRAM) and 10 (U-mode R+X on the 0x40000000 flash window), masks `mie`, and
jumps to Linux (a0=hartid, a1=dtb).

## 5. Build the initramfs (only when the rootfs changes)

```sh
cd nommu-linux/initramfs
./rebuild-initramfs.sh            # repacks rootfs_staging/ -> rootfs_direct.cpio
# BUSYBOX=/path/to/new/busybox.bflt ./rebuild-initramfs.sh  # to swap busybox
```

The staging tree (`rootfs_staging/`) is the source of truth: a trimmed BusyBox
(417 KB → order-7 per-process alloc, the NoMMU fork-wall fix), `/init` that
mounts devtmpfs/proc/sys then `exec /sbin/init`, inittab→getty→login (root has
an empty password), and `S40network` (lo up + `udhcpc -i eth0` backgrounded).
After changing it, rebuild the kernel (§2) so the new cpio is embedded.

## 6. Flash layout and commands

| Offset    | Size  | Contents                                   |
|-----------|-------|--------------------------------------------|
| 0x2000    | —     | ESP-IDF 2nd-stage bootloader               |
| 0x8000    | —     | partition table                            |
| 0x10000   | 1 MiB | boot shim (`factory` app)                  |
| 0x110000  | 6 MiB | Linux `Image` (`kernel` partition)         |
| 0x710000  | 64 KiB| device tree blob (`dtb` partition)         |
| 0x720000  | 4 MiB | optional read-only flash-romfs (`rootfs`)  |

One-shot: `./flash-all.sh [PORT] [--romfs]` (or `--kernel-only` for fast
kernel+dtb iteration) flashes exactly the offsets below. Manual equivalent, full
flash (from `nommu-linux/`):

```sh
. ~/esp/esp-idf/export.sh
L=loader/esp-idf-shim/build
python -m esptool --chip esp32p4 -p /dev/ttyACM0 -b 460800 \
  write_flash \
  0x2000    $L/bootloader/bootloader.bin \
  0x8000    $L/partition_table/partition-table.bin \
  0x10000   $L/p4_linux_boot_shim.bin \
  0x110000  kernel/linux-6.12/arch/riscv/boot/Image \
  0x710000  dts/esp32p4-boot.dtb
# optional flash-romfs:
#  0x720000 flash-romfs/flash-rootfs.romfs
```

Iterating on just the kernel/DTB (shim unchanged) is faster:

```sh
python -m esptool --chip esp32p4 -p /dev/ttyACM0 -b 460800 --after no_reset \
  write_flash 0x110000 kernel/linux-6.12/arch/riscv/boot/Image \
              0x710000 dts/esp32p4-boot.dtb
```

## 7. Boot & verify

Serial 115200 8N1 on `/dev/ttyACM0` (the board's CH343 on UART0 = the Linux
console `ttyS0`; `CONFIG_CMDLINE_FORCE` sets
`console=ttyS0,115200 earlycon=esp32uart,mmio32,0x500ca000`). Reset → ~19 s →
`buildroot login:` (shim hands off at ~7.7 s, kernel prompt at ~11 s kernel
time; measured with `tools/tscap.py`, log in `docs/logs/boot_timing_2026-12-20b.log`). Log in as `root`, password `mammut`. Expected, all verified on HW
(2026-12-20):

- `uname -a` → `Linux buildroot 6.12.0 … riscv32 GNU/Linux`
- `/proc/interrupts` shows CLIC 20 (esp32-systimer, climbs ~100/s), 26
  (esp32-uart, climbs on keypress), 22 (eth0), 21 (esp32-usj), 24 (dw-mci).
- `ifconfig eth0` → `Link encap:Ethernet`, link up 100/Full; DHCP runs in the
  background. On the FRITZ!Box LAN the board gets `192.168.30.92` (kmsg line
  `P4LEASE i=eth0 ip=... gw=...`); static fallback `192.168.30.222`.
- **SSH**: `ssh root@192.168.30.92` (password `mammut`) from any host on the
  same LAN logs in (dropbear in inetd mode behind `sshdrun`, see
  `../ssh-build/README.md`); the host key is regenerated every boot, so use
  `-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null`. Verified
  twice on 2026-12-20, log in `docs/logs/ssh_login_lan_2026-12-20.log`.
- Read-only flash-romfs (if flashed): `mount -t romfs /dev/mtdblock0 /mnt`.
- Register peeking: `/dev/mem` is enabled (`CONFIG_DEVMEM`, range check
  relaxed for this SoC) and `p4mem ADDR [COUNT|=VALUE]` (source in
  `../ssh-build/src/p4mem.c`) reads/writes 32-bit peripheral registers, e.g.
  `p4mem 0x500ca020` for UART0 CONF0_SYNC. Hex addresses only.

### 7a. One-shot hardware validator

After seating a working microSD and/or cabling a LAN with a DHCP server, run the
validator from any host with the board on `/dev/ttyACM0` (needs pyserial):

```sh
python3 tools/hw-validate.py            # or: tools/hw-validate.py /dev/ttyACM1
```

It resets the board, logs in, and prints PASS/FAIL for SD read/write
(non-destructive: creates then removes one small file, never overwrites card
data) and for DHCP lease + ping (gateway and 8.8.8.8). With nothing plugged in
it reports both as SKIP.

## 8. Known hardware-dependent items (not software)

- **SD/MMC**: driver + IRQ routing + clock are correct and verified; the card
  enumerates as `/dev/mmcblk0` **only with a physically responsive microSD**.
  Since 2026-12-20 the shim probes the card itself before handing off
  (`sdmmc_card_init()`, ~1.9 s when empty) and logs either
  `SD probe: card present: name=... capacity=... MiB` or
  `SD probe: no responding card (ESP_ERR_TIMEOUT) -- slot empty or card dead`.
  If the shim says "no responding card", Linux's `card is polling` + clock
  retries are expected and the problem is the slot/card, not the kernel.
  Cross-checked 2026-12-20 with a card inserted: the FreeRTOS variant (whose
  SD path once mounted a 7.5 GB card, `book/assets/captures/freertos-console.txt`)
  failed on the same card the same way (`sdmmc_init_ocr: send_op_cond (1)
  returned 0x107`, ACMD41 timeout) — all three stacks agree, so reseat or
  swap the card (`captures/ssh-lan-2026-12-20/freertos_sd_crosscheck_2026-12-20.log`).
  **2026-12-21 (kernel `#335`): a second, different card failed identically**, and
  the whole software path was verified correct and ruled out: the CIU clock is
  really 20 MHz (ESP-IDF `host_div=8` from 160 MHz PLL, matches the DT), the SD
  pins are byte-for-byte the FreeRTOS config that once mounted `33333`, and the
  GPIO-matrix routing was read live under Linux with `p4mem` (OUT_SEL pins
  43/44/39-42 = CCLK/CCMD/CDATA0-3 = 0/1/2-5; IN_SEL CCMD/CDATA0-3 = Matrix-enable
  + pins 44/39-42). Every software-controlled register is correct, so the
  non-response is purely the slot/card. Full analysis in
  `docs/2026-12-20-ssh-root-causes.md` (sections dated 2026-12-21).
  **Kernel-config requirement for SD (added `#335`):** `CONFIG_MSDOS_PARTITION=y`
  and `CONFIG_EFI_PARTITION=y` must be on, or a normally formatted card's first
  partition (`/dev/mmcblk0p1`) is never created. `CONFIG_VFAT_FS`/`CONFIG_EXT2_FS`
  and NLS codepage 437 are on; the board busybox has `mount`/`umount`/`dd`/`sync`
  but no `fdisk`/`mkfs.vfat`, so format the card on a PC (FAT32).
- **DHCP/ping/SSH**: proven end to end on a real LAN (lease, ping, SSH login).
  A live lease needs a network with a DHCP server.

## 8a. ESP32-P4 platform fixes you must not lose (all in the tree)

- **CLIC `mret` type must match the current trap entry** (`entry.S`,
  `p4_outer_type`): returning to U-mode restores `mcause` with the interrupt
  bit the hart recorded when it left U-mode, `mpil = 0`. Without it a context
  switch from a timer interrupt into a task sleeping in a syscall wedges
  exception delivery: the CPU parks on the next user `ecall`, no traps, no
  interrupts, only the watchdog resets. Also restore `mcause` before `mret`
  at all (mpil reload) and zero `mcause_full` in `start_thread`.
- **EMAC TX checksum offload is broken** on this SoC: `tx_coe = 0`
  (`stmmac_main.c`, under `CONFIG_ESP32P4_NONCOHERENT`); otherwise TCP data
  segments leave with a wrong checksum while ACKs/ICMP/UDP look fine.
- **Systimer catch-up** (`timer-esp32p4-systimer.c`): if the next target is
  already in the past when the ISR re-arms, move it to now+10 µs
  (`esp32_lost_ticks` counts these).
- EMAC: `snps,pbl=1` + `snps,no-pbl-x8`, descriptors/TX bounce in internal
  SRAM, `dma-noncoherent`, matrix source 92; I-cache/L2 write-back on exec
  (`local_flush_icache_all`); devtmpfs mounted by `/init`.
- Console: the DevKit has two USB-C ports. The native USB-Serial-JTAG port
  was used for the early bring-up (console + JTAG log dumps); since
  2026-12-20 the console is the CH343 UART port (UART0 = `ttyS0`), and the
  USJ port may simply not be connected. Any unbounded wait on the USJ hangs
  the boot, and even a *bounded* one costs
  dearly: two leftover USJ test strings in the shim's handoff path burned
  ~23 s per boot, and 17 leftover USJ markers in `drivers/tty/serial/earlycon.c`
  another 3.4 s (2 M spins per character), until both were removed on 2026-12-20. All early markers and the console use
  UART0 (`esp32_uart.c` variant `esp,esp32p4-uart`; `CONFIG_SERIAL_8250`
  must stay off, it claims the same `ttyS0`).
- Details and the debugging story: `docs/2026-12-20-ssh-root-causes.md`.

## 9. Not supported: XIP of executables

Read-only **data** can be served XIP from a flash romfs (§6, mtd-rom). Executing
flat binaries in place from flash is **not** possible on RISC-V with mainline
GCC/uClibc: `-fPIC` emits PC-relative (`auipc`) GOT access, which reads the
unrelocated GOT copy in read-only flash rather than the relocated GOT in RAM,
and GCC has no gp-relative-GOT code model. The kernel-side pieces (an
`arch/riscv` `FLAT_PLAT_INIT` passing the RAM data base, PMP U-mode flash
execute, romfs-on-MTD_ROM XIP mmap) are all in place and correct, but the
compiler's code generation makes XIP-exec unreachable. RAM-loaded flat is the
design.
