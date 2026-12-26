#!/usr/bin/env bash
# build-and-flash.sh — Variante 3 (NoMMU-Linux): in einem Schritt bauen UND flashen.
#
# Ruft nacheinander ./build-all.sh (alle vier Artefakte: initramfs, Kernel, DTB,
# Boot-Shim) und ./flash-all.sh (schreibt sie an die festen Offsets) auf.
# Voraussetzungen siehe PREREQUISITES.md.
#
# Nutzung:
#   ./build-and-flash.sh [PORT] [--romfs]       # PORT voreingestellt /dev/ttyACM0
#   ./build-and-flash.sh --kernel-only [PORT]   # schnelle Iteration: nur Kernel+DTB
#
# Beispiele:
#   ./build-and-flash.sh                        # bauen + voll flashen auf /dev/ttyACM0
#   ./build-and-flash.sh /dev/ttyACM1           # anderer Port
#   ./build-and-flash.sh --kernel-only          # nur Kernel+DTB neu (Shim bleibt)
set -e
cd "$(dirname "$0")"

echo "==> 1/2  Bauen (build-all.sh)"
./build-all.sh

echo "==> 2/2  Flashen (flash-all.sh $*)"
./flash-all.sh "$@"

echo "Fertig. Serielle Konsole: 115200 8N1 auf dem Board-Port."
