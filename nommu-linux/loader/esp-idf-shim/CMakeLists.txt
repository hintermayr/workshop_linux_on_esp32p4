# ESP-IDF boot-shim for native RV32 NoMMU Linux on the ESP32-P4.
# Loads a kernel Image + DTB from flash into PSRAM and (optionally) jumps to it
# in M-mode. See README.md — this is a scaffold, the jump is opt-in.
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(p4_linux_boot_shim)
