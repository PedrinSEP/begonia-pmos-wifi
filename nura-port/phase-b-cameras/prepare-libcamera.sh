#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-2.0-or-later
#
# prepare-libcamera.sh — Stage & verify open-source libcamera (0.8.0) SoftISP
# patches and sensor tuning YAMLs for Xiaomi Redmi Note 8 Pro (xiaomi-begonia).
#
# Credits & License Attribution:
#   - MediaTek MT6785 CAMSV pipeline, 5-sensor helpers, GPU SoftISP debayer,
#     MTISP packed 10-bit format, Contrast AF / tap-to-focus & begonia tuning
#     YAMLs: Kreata Media (https://github.com/darkonline/nura-xiaomi-begonia,
#     <1619372+darkonline@users.noreply.github.com>).
#   - Base Alpine / postmarketOS libcamera APKBUILD & SoftISP patches:
#     Robert Mader <robert.mader@collabora.com> and libcamera contributors.
#   - Licensing:
#       * libcamera package & patches: LGPL-2.1-or-later AND GPL-2.0-or-later
#       * Sensor tuning YAMLs:         CC0-1.0
#     Kept strictly separate from GPL-2.0-only kernel patches in ./patches/.

set -euo pipefail

NURA_LIBCAMERA_SRC="${NURA_LIBCAMERA_SRC:-$HOME/nura-xiaomi-begonia-study/sources/packages/libcamera}"
OUT_DIR="${OUT_DIR:-/tmp/libcamera-begonia-staging}"
MODE="stage"

usage() {
	cat <<'EOF'
Usage: prepare-libcamera.sh [OPTIONS]

Verify and stage the open-source libcamera (0.8.0) APKBUILD, 20 patches
(4 postmarketOS SoftISP + 16 Kreata Media / Nura begonia patches), qcam.desktop,
and 15 SoftISP tuning YAMLs (including all 5 xiaomi-begonia sensors).

Options:
  --check            Verify presence and SHA-512 checksums only (no copy).
  --src <dir>        Source directory (default: ~/nura-xiaomi-begonia-study/sources/packages/libcamera).
  --dest <dir>       Staging output directory (default: /tmp/libcamera-begonia-staging).
  -h, --help         Show this help message.

Environment variables:
  NURA_LIBCAMERA_SRC Override default source directory.
  OUT_DIR            Override default staging output directory.
EOF
}

while [ $# -gt 0 ]; do
	case "$1" in
		--check)
			MODE="check"
			shift
			;;
		--src)
			NURA_LIBCAMERA_SRC="$2"
			shift 2
			;;
		--dest)
			OUT_DIR="$2"
			shift 2
			;;
		-h|--help)
			usage
			exit 0
			;;
		*)
			echo "ERROR: unknown option: $1" >&2
			usage >&2
			exit 1
			;;
	esac
done

# Base postmarketOS / SoftISP patches (applied first in APKBUILD)
BASE_PATCHES=(
	"0001-libcamera-software_isp-Allow-limiting-output-sizes.patch"
	"0002-libcamera-Add-quad-Bayer-CFA-layout-support.patch"
	"0001-libcamera-simple-Enable-softISP-for-the-Pinephone.patch"
	"0002-libcamera-simple-Skip-hwISP-formats-if-swISP-is-acti.patch"
)

# Kreata Media / Nura xiaomi-begonia patches (MT6785 CAMSV, 5 sensors, GPU debayer, AF)
NURA_PATCHES=(
	"101-libcamera-Add-MediaTek-CAMSV-and-OV8856.patch"
	"102-libcamera-Add-Samsung-S5K3T1.patch"
	"103-libcamera-Add-GalaxyCore-GC2375.patch"
	"104-libcamera-Add-Samsung-S5KGW1.patch"
	"105-libcamera-software-ISP-contrast-auto-focus.patch"
	"106-ipa-softisp-af-keep-the-sweep-off-the-lens-end-stops.patch"
	"107-libcamera-Add-GalaxyCore-GC5035-sensor-helper-and-pr.patch"
	"108-ipa-softisp-af-stop-the-coarse-sweep-past-the-peak-p.patch"
	"109-libcamera-software_isp-GPU-debayer-for-14-bit-unpacked.patch"
	"110-libcamera-MediaTek-packed-10-bit-Bayer-MTISP.patch"
	"111-ipa-softisp-af-statistics-every-second-frame-local-refocus.patch"
	"112-software_isp-debayer_egl-statistics-over-the-visible-part.patch"
	"113-pipeline-simple-viewfinder-default-smallest-mode-1080p.patch"
	"114-software_isp-af-window-from-AfWindows-tap-to-focus.patch"
	"115-software_isp-GPU-debayer-noise-reduction-and-sharpening.patch"
	"116-ipa-libipa-awb-report-gains-on-frames-without-statistics.patch"
)

# xiaomi-begonia 5-camera SoftISP tuning YAMLs (installed to /usr/share/libcamera/ipa/softisp/)
BEGONIA_YAMLS=(
	"s5kgw1.yaml"
	"s5k3t1.yaml"
	"ov8856.yaml"
	"gc2375.yaml"
	"gc5035.yaml"
)

# Additional tuning YAMLs referenced in APKBUILD
OTHER_YAMLS=(
	"hi846.yaml"
	"imx355.yaml"
	"imx363.yaml"
	"imx371.yaml"
	"imx376.yaml"
	"imx519.yaml"
	"imx800.yaml"
	"imx858.yaml"
	"s5k3l6xx.yaml"
	"s5kjn1.yaml"
)

EXTRA_FILES=(
	"APKBUILD"
	"qcam.desktop"
)

if [ ! -d "$NURA_LIBCAMERA_SRC" ]; then
	echo "ERROR: libcamera source directory not found: $NURA_LIBCAMERA_SRC" >&2
	exit 1
fi

ALL_FILES=(
	"${EXTRA_FILES[@]}"
	"${BASE_PATCHES[@]}"
	"${NURA_PATCHES[@]}"
	"${BEGONIA_YAMLS[@]}"
	"${OTHER_YAMLS[@]}"
)

echo "==> Verifying libcamera sources in: $NURA_LIBCAMERA_SRC"
MISSING=0
for f in "${ALL_FILES[@]}"; do
	if [ ! -f "$NURA_LIBCAMERA_SRC/$f" ]; then
		echo "  MISSING: $f" >&2
		MISSING=$((MISSING + 1))
	fi
done
if [ "$MISSING" -ne 0 ]; then
	echo "ERROR: $MISSING required file(s) missing." >&2
	exit 1
fi
echo "  OK: all ${#ALL_FILES[@]} files present (${#BASE_PATCHES[@]} base patches, ${#NURA_PATCHES[@]} Kreata Media patches, ${#BEGONIA_YAMLS[@]} begonia YAMLs, ${#OTHER_YAMLS[@]} other YAMLs, APKBUILD, qcam.desktop)."

echo "==> Verifying SHA-512 checksums from APKBUILD (excluding upstream tarball)..."
(
	cd "$NURA_LIBCAMERA_SRC"
	awk '
		/^sha512sums="/ { in_sums=1; next }
		in_sums && /^"/ { in_sums=0; next }
		in_sums && !/libcamera-v[0-9.]+\.tar\.gz/ && NF == 2 { print }
	' APKBUILD | sha512sum -c --quiet -
)
echo "  OK: all local patch, YAML, and desktop SHA-512 checksums match APKBUILD."

echo "==> Verifying license & Kreata Media attribution..."
grep -q '^license="LGPL-2.1-or-later AND GPL-2.0-or-later"' "$NURA_LIBCAMERA_SRC/APKBUILD"
grep -q 'Kreata Media' "$NURA_LIBCAMERA_SRC/101-libcamera-Add-MediaTek-CAMSV-and-OV8856.patch"
echo "  OK: license=LGPL-2.1-or-later AND GPL-2.0-or-later and Kreata Media attribution intact."

if [ "$MODE" = "check" ]; then
	echo "==> Check-only mode complete."
	exit 0
fi

echo "==> Staging libcamera package tree into: $OUT_DIR"
mkdir -p "$OUT_DIR"
for f in "${ALL_FILES[@]}"; do
	cp -a "$NURA_LIBCAMERA_SRC/$f" "$OUT_DIR/$f"
done

cat > "$OUT_DIR/ATTRIBUTION.txt" <<'EOF'
libcamera (0.8.0) SoftISP + MediaTek MT6785 CAMSV package for xiaomi-begonia
License: LGPL-2.1-or-later AND GPL-2.0-or-later (tuning YAMLs: CC0-1.0)

Upstream & Downstream Attribution:
  - Kreata Media (https://github.com/darkonline/nura-xiaomi-begonia)
    Patches 101-116 and tuning YAMLs (s5kgw1, s5k3t1, ov8856, gc2375, gc5035).
  - postmarketOS / Alpine Linux (Robert Mader <robert.mader@collabora.com>)
    APKBUILD and SoftISP base patches 0001-0002.
EOF

echo "==> Staged successfully to: $OUT_DIR"
cat <<EOF

Next steps (when ready to build userspace libcamera for aarch64):
  1. Copy staged files into your pmaports overlay (e.g. main/libcamera/):
       cp -a "$OUT_DIR"/* <pmaports>/main/libcamera/
  2. Build aarch64 package with pmbootstrap:
       pmbootstrap build libcamera --arch=aarch64
  3. Install libcamera, libcamera-ipa, libcamera-tools (and optionally qcam)
     on xiaomi-begonia; verify /usr/share/libcamera/ipa/softisp/{s5kgw1,s5k3t1,ov8856,gc2375,gc5035}.yaml
     are present, then run:
       cam -l
EOF
