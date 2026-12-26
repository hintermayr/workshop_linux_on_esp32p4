/*
 * M-mode handoff from the ESP-IDF shim to the Linux kernel.
 *
 * The ESP32-P4 HP core already runs ESP-IDF code in RISC-V M-mode, which is
 * exactly what a NoMMU `CONFIG_RISCV_M_MODE=y` kernel expects — there is no
 * SBI/OpenSBI layer to set up. We just mask interrupts and jump with the
 * RISC-V Linux boot protocol in registers.
 */

#include "kernel_jump.h"

void __attribute__((noreturn))
shim_jump_to_kernel(void *entry, unsigned long hartid, const void *dtb)
{
	/* Linux will install its own trap vector and interrupt controller. */
	__asm__ volatile("csrw mie, zero");       /* disable all M-mode IRQ sources */
	__asm__ volatile("csrci mstatus, 0x8");   /* clear MSTATUS.MIE (bit 3)      */

	/*
	 * Order all prior stores (the kernel/DTB copy into PSRAM) before the
	 * jump. I-cache coherence for the PSRAM copy is handled by the caller
	 * via esp_cache_msync(); `fence.i` is avoided because Zifencei is not
	 * guaranteed on this core.
	 */
	__asm__ volatile("fence rw, rw");

	/*
	 * RISC-V Linux boot protocol: a0 = boot hartid, a1 = DTB physical addr.
	 * The RISC-V C ABI passes the first two integer args in a0/a1, so a plain
	 * indirect call sets them for us.
	 */
	void (*kernel)(unsigned long, unsigned long) =
		(void (*)(unsigned long, unsigned long))entry;
	kernel(hartid, (unsigned long)dtb);

	__builtin_unreachable();
}
