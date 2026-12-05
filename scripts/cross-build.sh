#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Cross-build libgstdovil5fix.so for 32-bit ARM webOS userlands (armel, soft-float
# ABI, e.g. LG webOS 24-26). Run inside the project container from the repo root.
# The plugin links against the TV's own libraries (SYSROOT, see
# scripts/fetch-sysroot.sh) with --no-undefined, so a symbol the TV lacks fails
# here rather than on the TV.
#   scripts/cross-build.sh [SYSROOT]        (default: build/sysroot)
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SYSROOT=$(cd "${1:-$ROOT/build/sysroot}" && pwd)
OUT=$ROOT/build/armv7
DOVI=$OUT/libdovi
TARGET=armv7-unknown-linux-gnueabi
CC=arm-linux-gnueabi-gcc
VERSION=$(sed -n 's/^VERSION *:= *//p' "$ROOT/Makefile")

[ -f "$SYSROOT/lib/libc.so.6" ] || { echo "no sysroot at $SYSROOT (scripts/fetch-sysroot.sh)" >&2; exit 1; }
mkdir -p "$OUT"

[ -f "$DOVI/lib/libdovi.a" ] || "$ROOT/scripts/build-libdovi.sh" "$DOVI" "$TARGET"

W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
mkdir -p "$W/inc" "$W/lib"
cp "$ROOT/cross/glibconfig-armel32.h" "$W/inc/glibconfig.h"
for d in glib-2.0 gstreamer-1.0; do ln -s "/usr/include/$d" "$W/inc/$d"; done
# unversioned link names pointing at the TV's libraries
for f in "$SYSROOT"/lib/* "$SYSROOT"/usr/lib/*; do ln -sf "$f" "$W/lib/$(basename "$f")"; done
for n in gstreamer-1.0 gobject-2.0 glib-2.0; do ln -sf "lib$n.so.0" "$W/lib/lib$n.so"; done

$CC -mcpu=cortex-a7 -mfloat-abi=softfp -mfpu=neon -O2 -fPIC -shared -std=gnu11 \
	-Wall -Wextra -Wno-unused-parameter -DPACKAGE_VERSION="\"$VERSION\"" \
	-DGLIB_VERSION_MIN_REQUIRED=GLIB_VERSION_2_56 -DGLIB_VERSION_MAX_ALLOWED=GLIB_VERSION_2_56 \
	-I"$ROOT/src" -I"$DOVI/include" -I"$W/inc" -I"$W/inc/gstreamer-1.0" -I"$W/inc/glib-2.0" \
	-o "$OUT/libgstdovil5fix.so" "$ROOT/src/gstdovil5fix.c" "$ROOT/src/l5fix.c" \
	-L"$W/lib" -Wl,-rpath-link,"$W/lib" -lgstreamer-1.0 -lgobject-2.0 -lglib-2.0 \
	"$DOVI/lib/libdovi.a" "$W/lib/libm.so.6" "$W/lib/libdl.so.2" "$W/lib/libpthread.so.0" \
	"$W/lib/libc.so.6" "$W/lib/ld-linux.so.3" -static-libgcc \
	-Wl,--no-undefined -Wl,--exclude-libs,ALL -Wl,--as-needed
arm-linux-gnueabi-strip --strip-unneeded "$OUT/libgstdovil5fix.so"

echo "built $OUT/libgstdovil5fix.so"
echo "max glibc symbol: $(arm-linux-gnueabi-objdump -T "$OUT/libgstdovil5fix.so" | grep -oE 'GLIBC_[0-9.]+' | sort -uV | tail -1)"
echo "NEEDED: $(arm-linux-gnueabi-readelf -d "$OUT/libgstdovil5fix.so" | grep NEEDED | grep -oE '\[[^]]+\]' | tr '\n' ' ')"
sha256sum "$OUT/libgstdovil5fix.so"
