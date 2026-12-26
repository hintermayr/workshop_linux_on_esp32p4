Ablageort für board-spezifische Dateien, sobald die Portierung beginnt:

  linux.config        Kernel-Fragment: CONFIG_MMU=n, CONFIG_RISCV_M_MODE=y,
                      CONFIG_ARCH_RV32I=y, NoMMU/FDPIC, initramfs.
  esp32p4.dts         Vollständiger Device-Tree (aktuell nur Skelett in ../../dts/).
  post-build.sh       Image-Nachbearbeitung (Kernel -> ins Boot-Shim-Format).
  genimage.cfg        Flash-Layout, falls per Image geflasht wird.

Als Kernel-Konfig-Vorlage eignet sich arch/riscv/configs der K210 (nommu,
M-Mode) am besten – der K210 ist der nächste Mainline-Verwandte.
