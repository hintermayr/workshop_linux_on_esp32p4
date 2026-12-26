#pragma once

/*
 * M-mode handoff to the Linux kernel.
 * entry  : physical address of the kernel Image start
 * hartid : value to place in a0 (boot hart, usually 0)
 * dtb    : physical address of the flattened device tree (goes in a1)
 * Never returns.
 */
void __attribute__((noreturn))
shim_jump_to_kernel(void *entry, unsigned long hartid, const void *dtb);
