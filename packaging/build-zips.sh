#!/usr/bin/env bash
# Build reproducible fastboot and TWRP flashable packages for xiaomi-begonia
# (postmarketOS edge, kernel 6.16.4).
#
# Usage:
#   ./packaging/build-zips.sh \
#     --boot /path/to/boot.img \
#     --vbmeta /path/to/vbmeta.img \
#     --rootfs /path/to/xiaomi-begonia.img \
#     --modules-dir /path/to/extra-ko-zst/ \
#     --out /path/to/out/ \
#     [--version 2026-12-28] \
#     [--dry-run]
set -euo pipefail

BOOT=""
VBMETA=""
ROOTFS=""
MODULES_DIR=""
OUT="./dist"
VERSION="$(date +%Y-%m-%d)"
DRY_RUN=0

while [ $# -gt 0 ]; do
  case "$1" in
    --boot)        BOOT="$2"; shift 2 ;;
    --vbmeta)      VBMETA="$2"; shift 2 ;;
    --rootfs)      ROOTFS="$2"; shift 2 ;;
    --modules-dir) MODULES_DIR="$2"; shift 2 ;;
    --out)         OUT="$2"; shift 2 ;;
    --version)     VERSION="$2"; shift 2 ;;
    --dry-run)     DRY_RUN=1; shift ;;
    -h|--help)
      sed -n '2,13p' "$0"
      exit 0
      ;;
    *) echo "Unknown option: $1" >&2; exit 1 ;;
  esac
done

FASTBOOT_ZIP="${OUT}/begonia-pmos-fastboot-${VERSION}.zip"
TWRP_ZIP="${OUT}/begonia-pmos-twrp-${VERSION}.zip"

if [ "$DRY_RUN" -eq 1 ]; then
  echo "[DRY-RUN] Would build:"
  echo "  1) $FASTBOOT_ZIP (boot.img, vbmeta.img, xiaomi-begonia.img, extra-modules/, flash.sh, flash.bat, SHA256SUMS)"
  echo "  2) $TWRP_ZIP (META-INF/com/google/android/update-binary, updater-script, boot.img, vbmeta.img, SHA256SUMS)"
  exit 0
fi

for f in "$BOOT" "$VBMETA"; do
  [ -n "$f" ] && [ -f "$f" ] || { echo "Missing required file: $f" >&2; exit 1; }
done

command -v zip >/dev/null || { echo "Please install 'zip' package." >&2; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT" "$WORK/fb" "$WORK/twrp/META-INF/com/google/android"

# --- 1. Fastboot package ---
cp "$BOOT" "$WORK/fb/boot.img"
cp "$VBMETA" "$WORK/fb/vbmeta.img"
if [ -n "$ROOTFS" ] && [ -f "$ROOTFS" ]; then
  cp "$ROOTFS" "$WORK/fb/xiaomi-begonia.img"
fi
if [ -n "$MODULES_DIR" ] && [ -d "$MODULES_DIR" ]; then
  mkdir -p "$WORK/fb/extra-modules"
  cp "$MODULES_DIR"/*.ko.zst "$WORK/fb/extra-modules/" 2>/dev/null || true
fi

cat > "$WORK/fb/flash.sh" << 'FLASH_SH'
#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
echo "=== Xiaomi Redmi Note 8 Pro (xiaomi-begonia) postmarketOS Fastboot Flash ==="
fastboot flash boot boot.img
fastboot flash vbmeta vbmeta.img
if [ -f xiaomi-begonia.img ]; then
  echo "Flashing userdata (full rootfs)..."
  fastboot flash userdata xiaomi-begonia.img
fi
fastboot reboot
FLASH_SH
chmod +x "$WORK/fb/flash.sh"

cat > "$WORK/fb/flash.bat" << 'FLASH_BAT'
@echo off
cd /d "%~dp0"
fastboot flash boot boot.img || exit /b 1
fastboot flash vbmeta vbmeta.img || exit /b 1
if exist xiaomi-begonia.img fastboot flash userdata xiaomi-begonia.img || exit /b 1
fastboot reboot
FLASH_BAT

(cd "$WORK/fb" && sha256sum * > SHA256SUMS 2>/dev/null || find . -maxdepth 2 -type f ! -name SHA256SUMS -exec sha256sum {} + > SHA256SUMS)
(cd "$WORK/fb" && zip -r -9 "$FASTBOOT_ZIP" .)

# --- 2. TWRP package (boot + vbmeta update-binary shell script) ---
cp "$BOOT" "$WORK/twrp/boot.img"
cp "$VBMETA" "$WORK/twrp/vbmeta.img"

cat > "$WORK/twrp/META-INF/com/google/android/update-binary" << 'UPDATE_BIN'
#!/sbin/sh
OUTFD="$2"
ZIPFILE="$3"
ui_print() { echo "ui_print $1" >> "/proc/self/fd/$OUTFD"; echo "ui_print" >> "/proc/self/fd/$OUTFD"; }

ui_print "=== begonia-pmos-wifi (postmarketOS 6.16.4) ==="
ui_print "Checking device..."
DEV="$(getprop ro.product.device)"
case "$DEV" in
  begonia|begoniain|xiaomi-begonia) ;;
  *) ui_print "ERROR: Wrong device ($DEV). Expected begonia."; exit 1 ;;
esac

TMP="/tmp/pmos-twrp"
rm -rf "$TMP" && mkdir -p "$TMP"
unzip -o "$ZIPFILE" boot.img vbmeta.img -d "$TMP" >/dev/null

ui_print "Flashing boot (/dev/block/by-name/boot)..."
dd if="$TMP/boot.img" of=/dev/block/by-name/boot bs=4M || exit 1
ui_print "Flashing vbmeta (/dev/block/by-name/vbmeta)..."
dd if="$TMP/vbmeta.img" of=/dev/block/by-name/vbmeta bs=4M || exit 1
sync
rm -rf "$TMP"
ui_print "Done! Reboot system to start postmarketOS."
exit 0
UPDATE_BIN
chmod +x "$WORK/twrp/META-INF/com/google/android/update-binary"
echo "# dummy updater-script (handled by shell update-binary)" > "$WORK/twrp/META-INF/com/google/android/updater-script"
(cd "$WORK/twrp" && find . -type f ! -name SHA256SUMS -exec sha256sum {} + > SHA256SUMS)
(cd "$WORK/twrp" && zip -r -9 "$TWRP_ZIP" .)

echo "Built:"
ls -lh "$FASTBOOT_ZIP" "$TWRP_ZIP"
