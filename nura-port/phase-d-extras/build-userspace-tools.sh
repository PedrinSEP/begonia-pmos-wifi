#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Lightweight local build script for Nura Phase D userspace tools
# (xiaomi-begonia: begonia-modem + begonia-vpu).
#
# Upstream sources:
#   Kreata Media (darkonline/nura-xiaomi-begonia, repo LICENSE: MIT;
#   individual C sources carry SPDX-License-Identifier: GPL-2.0,
#   and mt6785_vpu_uapi.h carries GPL-2.0 WITH Linux-syscall-note).
#
# Builds (aarch64 static by default, sequential / single-threaded):
#   - ccci_mdinit  (sources/begonia-modem/ccci_mdinit.c)
#   - md_fsd       (sources/begonia-modem/md_fsd.c)
#   - md_rpcd      (sources/begonia-modem/md_rpcd.c)
#   - at_chat      (sources/begonia-modem/at_chat.c)
#   - vpuctl       (sources/begonia-vpu/driver/vpuctl.c + mt6785_vpu_uapi.h)
#
# Usage:
#   ./build-userspace-tools.sh [options] [tool ...]
#
# Options:
#   --host-check   Compile-check with host cc (outputs to $OUT_DIR/host-check)
#                  when an aarch64 cross-compiler/sysroot is not installed yet.
#   --dynamic      Link dynamically instead of -static.
#   -h, --help     Show this help.
#
# Environment overrides:
#   NURA_DIR       Path to nura-xiaomi-begonia-study (default: ~/nura-xiaomi-begonia-study)
#   OUT_DIR        Output directory (default: /tmp/begonia-phase-d-bin)
#   CC             Cross-compiler override (default: auto-detect aarch64 gcc)
#   CFLAGS         Extra compiler flags (default: -O2 -Wall -Wextra)
#   STATIC         1 for -static (default), 0 for dynamic

set -eu

NURA_DIR="${NURA_DIR:-$HOME/nura-xiaomi-begonia-study}"
OUT_DIR="${OUT_DIR:-/tmp/begonia-phase-d-bin}"
CFLAGS="${CFLAGS:--O2 -Wall}"
STATIC="${STATIC:-1}"
HOST_CHECK=0

ALL_TOOLS="ccci_mdinit md_fsd md_rpcd at_chat vpuctl"
TARGETS=""

usage() {
	cat <<EOF
Usage: $0 [--host-check] [--dynamic] [tool ...]

Tools (default: all):
  ccci_mdinit md_fsd md_rpcd at_chat vpuctl

Environment:
  NURA_DIR=$NURA_DIR
  OUT_DIR=$OUT_DIR
  CC=${CC:-<auto-detect aarch64>}
  STATIC=$STATIC
EOF
}

while [ $# -gt 0 ]; do
	case "$1" in
		--host-check)
			HOST_CHECK=1
			;;
		--dynamic)
			STATIC=0
			;;
		-h|--help)
			usage
			exit 0
			;;
		-*)
			echo "ERROR: unknown option: $1" >&2
			usage >&2
			exit 2
			;;
		*)
			TARGETS="$TARGETS $1"
			;;
	esac
	shift
done

if [ -z "$TARGETS" ]; then
	TARGETS="$ALL_TOOLS"
fi

MODEM_DIR="$NURA_DIR/sources/begonia-modem"
VPU_DIR="$NURA_DIR/sources/begonia-vpu/driver"
EXTMOD_DIR="$NURA_DIR/sources/extmod"

if [ ! -d "$MODEM_DIR" ] || [ ! -d "$VPU_DIR" ]; then
	echo "ERROR: Nura sources not found under $NURA_DIR" >&2
	exit 1
fi

select_cc() {
	if [ "$HOST_CHECK" -eq 1 ]; then
		if [ -n "${CC:-}" ]; then
			printf '%s\n' "$CC"
			return 0
		fi
		for c in gcc cc clang; do
			if command -v "$c" >/dev/null 2>&1; then
				printf '%s\n' "$c"
				return 0
			fi
		done
		echo "ERROR: no host C compiler found for --host-check" >&2
		return 1
	fi

	if [ -n "${CC:-}" ]; then
		if command -v "$CC" >/dev/null 2>&1 || [ -x "$CC" ]; then
			printf '%s\n' "$CC"
			return 0
		fi
		echo "ERROR: specified CC not found: $CC" >&2
		return 1
	fi

	for c in aarch64-linux-gnu-gcc aarch64-alpine-linux-musl-gcc aarch64-linux-musl-gcc; do
		if command -v "$c" >/dev/null 2>&1; then
			printf '%s\n' "$c"
			return 0
		fi
	done

	cat >&2 <<EOF
ERROR: no aarch64 cross-compiler found in PATH.
Install one of:
  - Ubuntu/Debian: sudo apt-get install gcc-aarch64-linux-gnu
  - Or run inside an Alpine/pmbootstrap aarch64 buildroot with musl-dev + linux-headers
  - Or pass CC=/path/to/aarch64-gcc
For a syntax/compile smoke test on the host architecture only, run:
  $0 --host-check [tool ...]
EOF
	return 1
}

COMPILER="$(select_cc)"

if [ "$HOST_CHECK" -eq 1 ]; then
	DEST_DIR="$OUT_DIR/host-check"
	LINK_FLAGS=""
else
	DEST_DIR="$OUT_DIR"
	if [ "$STATIC" = "1" ]; then
		LINK_FLAGS="-static"
	else
		LINK_FLAGS=""
	fi
fi

mkdir -p "$DEST_DIR"

VPU_INC_TMP=""
cleanup() {
	if [ -n "$VPU_INC_TMP" ] && [ -d "$VPU_INC_TMP" ]; then
		rm -rf "$VPU_INC_TMP"
	fi
}
trap cleanup EXIT INT TERM

prepare_vpu_uapi() {
	if [ -f "$VPU_DIR/mt6785_vpu_uapi.h" ]; then
		printf '%s\n' "$VPU_DIR"
		return 0
	fi

	extmod_tar=""
	for f in "$EXTMOD_DIR"/begonia-extmod-*.tar.xz; do
		if [ -f "$f" ]; then
			extmod_tar="$f"
		fi
	done

	if [ -z "$extmod_tar" ]; then
		echo "ERROR: mt6785_vpu_uapi.h not found in $VPU_DIR and no begonia-extmod-*.tar.xz in $EXTMOD_DIR" >&2
		return 1
	fi

	VPU_INC_TMP="$(mktemp -d "${TMPDIR:-/tmp}/begonia-vpu-uapi.XXXXXX")"
	uapi_member="$(tar -tf "$extmod_tar" | grep '/vpu/mt6785_vpu_uapi\.h$' | head -n 1 || true)"
	if [ -z "$uapi_member" ]; then
		echo "ERROR: mt6785_vpu_uapi.h not found inside $extmod_tar" >&2
		return 1
	fi

	tar -xOf "$extmod_tar" "$uapi_member" > "$VPU_INC_TMP/mt6785_vpu_uapi.h"
	printf '%s\n' "$VPU_INC_TMP"
}

build_one() {
	tool="$1"
	src=""
	extra_inc=""

	case "$tool" in
		ccci_mdinit|md_fsd|md_rpcd|at_chat)
			src="$MODEM_DIR/$tool.c"
			;;
		vpuctl)
			src="$VPU_DIR/vpuctl.c"
			vpu_inc="$(prepare_vpu_uapi)"
			extra_inc="-I$vpu_inc"
			;;
		*)
			echo "ERROR: unknown tool '$tool' (expected one of: $ALL_TOOLS)" >&2
			return 2
			;;
	esac

	if [ ! -f "$src" ]; then
		echo "ERROR: source file missing: $src" >&2
		return 1
	fi

	echo "[CC] $tool -> $DEST_DIR/$tool ($COMPILER${LINK_FLAGS:+ $LINK_FLAGS})"
	# shellcheck disable=SC2086
	"$COMPILER" $CFLAGS $LINK_FLAGS $extra_inc -o "$DEST_DIR/$tool" "$src"
}

for t in $TARGETS; do
	build_one "$t"
done

echo "Done. Built binaries in: $DEST_DIR"
ls -lh "$DEST_DIR"
