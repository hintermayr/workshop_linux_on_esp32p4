# Top-level build file for the Waveshare ESP32-P4 Module DevKit
# Variant 1: ESP-IDF + FreeRTOS "mini OS" with an interactive UART shell.
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(p4_freertos_shell)
