#!/usr/bin/env bash
# export-repo.sh — baut den veröffentlichbaren Export-Baum für
#   https://github.com/hintermayr/workshop_linux_on_esp32p4
# aus dem Arbeitsbaum (~12 GB inkl. Build-Trees) zusammen.
#
# Prinzip: NUR eigener Code + Konfigurationen + technische Notizen (kein Buch, keine Logs).
#   - Upstream-Bäume (linux-6.12, buildroot, esp_hosted, nuttx, apps, micropython,
#     dropbear) kommen NICHT als Kopie, sondern als PATCH gegen die benannte
#     Upstream-Version (Commit/Tarball) nach <ziel>/…/upstream-patches/.
#   - Build-Ausgaben, Binaries (ELF/bFLT/.bin), Downloads, Backups fliegen raus.
#   - Das WLAN-Passwort wird in allen Textdateien durch <WLAN-PASSWORT> ersetzt.
#
# Aufruf:  tools/export-repo.sh [SRC] [DST]
#   SRC = Arbeitsbaum (Default: Elternordner dieses Skripts/..)
#   DST = Export-Baum  (Default: ../workshop_linux_on_esp32p4 neben SRC)
#   FULL=1  → Vollvariante MIT Buch, Mitschnitten und Logs (privates Repo
#             linux_on_a_ESP32P4); Default = nur Code (öffentliches Workshop-Repo).
# Idempotent: DST wird (außer .git/) neu aufgebaut.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${1:-$(cd "$HERE/../.." && pwd)}
DST=${2:-$(dirname "$SRC")/workshop_linux_on_esp32p4}
WIFI_PW_PLACEHOLDER='<WLAN-PASSWORT>'
SECRETS_FILE=${SECRETS_FILE:-$SRC/.export-secrets}   # eine Zeile pro zu redaktierendem String (nicht im Repo!)

echo "SRC=$SRC"
echo "DST=$DST"
mkdir -p "$DST"
# Alles außer .git/ leeren
find "$DST" -mindepth 1 -maxdepth 1 ! -name .git -exec rm -rf {} +

RS="rsync -a --prune-empty-dirs"
# globale Ausschlüsse (Basename-Muster)
GX=(--exclude 'build/' --exclude 'managed_components/' --exclude 'slave_fw_bin/' --exclude '__pycache__/'
    --exclude '.git/' --exclude '*.bak*' --exclude '*.orig' --exclude '*.rej' --exclude 'sdkconfig.old'
    --exclude '*.bflt' --exclude '*.bin' --exclude '*.cpio' --exclude '*.romfs' --exclude '*.gdb'
    --exclude '*.pcapng' --exclude '*.o' --exclude '*.a' --exclude '*.dtb' --exclude '*.tar' --exclude '*.tar.*'
    --exclude '_backup-*/' --exclude '.vscode/' --exclude 'build-rv32/'
    )
FULL=${FULL:-0}
if [ "$FULL" != 1 ]; then
  GX+=(--exclude 'captures/' --exclude 'logs/' --exclude '*.log' --exclude 'boot-latest.txt' --exclude 'hw-validate-result.txt' --exclude 'index.html')
fi

# Buch: nur in der Vollvariante (Workshop-Repo = nur Code, Nutzerentscheid 2026-12-26)
if [ "$FULL" = 1 ]; then
  $RS "${GX[@]}" --exclude '*.aux' --exclude '*.toc' --exclude '*.out' "$SRC/book/" "$DST/book/"
fi

# ---------------------------------------------------------------- Workshop (Linux-Grundlagen + Übungen)
$RS "${GX[@]}" "$SRC/workshop/" "$DST/workshop/"

# ---------------------------------------------------------------- nommu-linux (eigener Code)
$RS "${GX[@]}" \
    --exclude '_buildroot/' --exclude 'esp_hosted/' --exclude 'esp-hosted-mcu-src' \
    --exclude 'kernel/linux-6.12/' --exclude 'kernel/linux-6.12.tar.xz' --exclude 'kernel/linux-6.19.14.tar.xz' \
    --exclude 'c6-ota-flasher/dependencies.lock' \
    "$SRC/nommu-linux/" "$DST/nommu-linux/"

# ---------------------------------------------------------------- die drei anderen Varianten + SSH
$RS "${GX[@]}" "$SRC/esp-idf-freertos/" "$DST/esp-idf-freertos/"
$RS "${GX[@]}" --exclude 'nuttx/' --exclude 'apps/' --exclude '.tools/' "$SRC/nuttx-os/" "$DST/nuttx-os/"
$RS "${GX[@]}" --exclude 'micropython/' "$SRC/micropython-src/" "$DST/micropython-src/"
$RS "${GX[@]}" --exclude 'dropbear-2022.83/' --exclude 'dropbear.tar' "$SRC/ssh-build/" "$DST/ssh-build/"

# ---------------------------------------------------------------- Patches gegen Upstream
P="$DST/nommu-linux/upstream-patches"; mkdir -p "$P"

# Kernel 6.12: diff gegen den vanilla-Tarball (nur Quellen)
KW=$(mktemp -d); trap 'rm -rf "$KW"' EXIT
tar -xJf "$SRC/nommu-linux/kernel/linux-6.12.tar.xz" -C "$KW"
diff -ruN \
  -x '*.o' -x '*.a' -x '*.cmd' -x '*.ko' -x '*.mod' -x '*.mod.c' -x '*.order' -x '*.symvers' -x 'Module.symvers' \
  -x '.config*' -x '*.dtb' -x 'Image' -x 'vmlinux*' -x 'System.map' -x '.tmp*' -x '.*.d' -x 'generated' \
  -x 'include/config' -x 'basic' -x 'kconfig' -x 'dtc' -x 'mod' -x 'genksyms' -x 'sorttable' -x 'kallsyms' \
  -x 'initramfs_data*' -x 'gen_init_cpio' -x '*.i' -x '*.s' -x '*.lds' -x 'fixdep' -x 'tags' -x 'cscope*' \
  -x '.version' -x '.missing-syscalls.d' -x '.vmlinux*' -x 'rootfs*.cpio*' -x '*.bin' -x '*.gz' -x 'modules.builtin*' \
  -x '.built-in*' -x '.modules*' -x 'built-in.a' -x 'lib.a' -x '.lib*' -x '__pycache__' -x 'Documentation' -x 'tools' \
  -x 'samples' -x '.gitignore' -x '*.orig' -x '*.rej' -x '*.bak*' -x 'asm-offsets.s' -x 'bounds.s' \
  "$KW/linux-6.12" "$SRC/nommu-linux/kernel/linux-6.12" > "$P/linux-6.12-esp32p4.patch" || true
# Pfadpräfixe normalisieren: a/ b/ wie git
sed -i -E "s#^(diff -ruN .*) $KW/linux-6.12/#\1 a/#; s#^--- $KW/linux-6.12/#--- a/#; s#^\+\+\+ $SRC/nommu-linux/kernel/linux-6.12/#+++ b/#; s#^diff -ruN .* $SRC/nommu-linux/kernel/linux-6.12/(.*)#diff -ruN a/\1 b/\1#; s#^Only in $KW/linux-6.12#Only in a#; s#^Only in $SRC/nommu-linux/kernel/linux-6.12#Only in b#" "$P/linux-6.12-esp32p4.patch"
sed -i -E 's/^(--- |\+\+\+ )(.*)\t[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9:.]+ [+-][0-9]{4}$/\1\2/' "$P/linux-6.12-esp32p4.patch"
cp "$SRC/nommu-linux/kernel/linux-6.12/.config" "$P/linux-6.12-esp32p4.config"

# git-Clones: Patch + Upstream-Commit
gitpatch() { # repo-dir  ziel-basisname
  local repo="$1" out="$2"
  git -C "$repo" diff > "$out.patch"
  { echo "origin: $(git -C "$repo" remote get-url origin)";
    echo "commit: $(git -C "$repo" rev-parse HEAD)";
    echo "describe: $(git -C "$repo" describe --tags --always 2>/dev/null)";
    echo "untracked (separat kopiert, s. gleichnamiger Ordner):";
    git -C "$repo" status --porcelain | grep '^??' | sed 's/^?? /  /' | grep -v '/$' || true; } > "$out.upstream.txt"
}
gitpatch "$SRC/nommu-linux/_buildroot"   "$P/buildroot-2026.02.3"
cp "$SRC/nommu-linux/_buildroot/.config"   "$P/buildroot-2026.02.3.config"
gitpatch "$SRC/nommu-linux/esp_hosted"   "$P/esp-hosted-mcu"
mkdir -p "$DST/nuttx-os/upstream-patches"
gitpatch "$SRC/nuttx-os/nuttx" "$DST/nuttx-os/upstream-patches/nuttx"
echo "apps commit: $(git -C "$SRC/nuttx-os/apps" rev-parse HEAD) ($(git -C "$SRC/nuttx-os/apps" remote get-url origin))" >> "$DST/nuttx-os/upstream-patches/nuttx.upstream.txt"
# neue (untracked) NuttX-Datei mitnehmen
git -C "$SRC/nuttx-os/nuttx" status --porcelain | grep '^??' | sed 's/^?? //' | grep -v '/$' | while read -r f; do
  mkdir -p "$DST/nuttx-os/upstream-patches/nuttx-new-files/$(dirname "$f")"
  cp "$SRC/nuttx-os/nuttx/$f" "$DST/nuttx-os/upstream-patches/nuttx-new-files/$f"
done
mkdir -p "$DST/micropython-src/upstream-patches"
gitpatch "$SRC/micropython-src/micropython" "$DST/micropython-src/upstream-patches/micropython"

# Dropbear: diff gegen vanilla-Tarball
DW=$(mktemp -d); tar -xf "$SRC/ssh-build/dropbear.tar" -C "$DW"
diff -ruN -x '*.o' -x '*.a' -x '*.gdb' -x 'dropbear' -x 'dbclient' -x 'dropbearkey' -x 'dropbearconvert' -x 'scp' \
  -x 'dropbearmulti' -x 'config.log' -x 'config.status' -x 'config.h' -x 'Makefile' -x 'autom4te.cache' -x '*.d' \
  -x '.deps' -x 'default_options_guard.h' \
  "$DW/dropbear-2022.83" "$SRC/ssh-build/dropbear-2022.83" > "$DST/ssh-build/dropbear-2022.83-nommu-esp32p4.patch" || true
sed -i -E "s#$DW/dropbear-2022.83/#a/#g; s#$SRC/ssh-build/dropbear-2022.83/#b/#g" "$DST/ssh-build/dropbear-2022.83-nommu-esp32p4.patch"
sed -i -E 's/^(--- |\+\+\+ )(.*)\t[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9:.]+ [+-][0-9]{4}$/\1\2/' "$DST/ssh-build/dropbear-2022.83-nommu-esp32p4.patch"
rm -rf "$DW"

# ---------------------------------------------------------------- Repo-Metadaten (README, .gitignore)
if [ "$FULL" = 1 ]; then cp "$SRC/repo-export/README-full.md" "$DST/README.md"; else cp "$SRC/repo-export/README.md" "$DST/README.md"; fi
cp "$SRC/repo-export/gitignore" "$DST/.gitignore"
cp "$SRC/repo-export/LICENSE" "$DST/LICENSE"
cp "$SRC/repo-export/upstream-patches-README.md" "$P/README.md"

# ---------------------------------------------------------------- Binaries raus (ELF/bFLT ohne Endung)
find "$DST" -type f -size +8k ! -path '*/.git/*' -exec file {} + | grep -E ':.*(ELF|BFLT)' | cut -d: -f1 | while read -r f; do rm -f "$f"; done

# ---------------------------------------------------------------- Redaktion
redact() { # string
  { grep -rIl --exclude-dir=.git -F "$1" "$DST" || true; } | while read -r f; do
    sed -i "s|$(printf '%s' "$1" | sed 's/[|&\\]/\\&/g')|$WIFI_PW_PLACEHOLDER|g" "$f"
  done
}
if [ -f "$SECRETS_FILE" ]; then
  while IFS= read -r s; do [ -n "$s" ] && redact "$s"; done < "$SECRETS_FILE"
fi

# ---------------------------------------------------------------- Kontrolle
echo "--- Kontrolle: Reste von Geheimnissen (muss leer sein)"
if [ -f "$SECRETS_FILE" ]; then
  while IFS= read -r s; do [ -n "$s" ] && grep -rIl --exclude-dir=.git -F "$s" "$DST" || true; done < "$SECRETS_FILE"
fi
echo "--- Binaries (muss leer sein)"
find "$DST" -type f ! -path '*/.git/*' -exec file {} + | grep -E ':.*(ELF|BFLT)' || true
echo "--- Größe"
du -sh "$DST" --exclude=.git
find "$DST" -type f ! -path '*/.git/*' | wc -l
