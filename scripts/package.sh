#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Package the cross-built plugin and the TV scripts into a release tarball:
#   build/dist/webos-dovi-l5fix-VERSION-armv7.tar.gz (+ .sha256)
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VERSION=$(sed -n 's/^VERSION *:= *//p' "$ROOT/Makefile")
NAME=webos-dovi-l5fix-$VERSION-armv7
SO=$ROOT/build/armv7/libgstdovil5fix.so
[ -f "$SO" ] || { echo "missing $SO: run scripts/cross-build.sh" >&2; exit 1; }

DIST=$ROOT/build/dist
rm -rf "$DIST/$NAME"
mkdir -p "$DIST/$NAME"
cp "$SO" "$ROOT/tv/install.sh" "$ROOT/tv/uninstall.sh" "$ROOT/tv/gst-overlay.sh" \
	"$ROOT/tv/gst-overlay-boot" "$ROOT/tv/dovil5fix.conf" "$ROOT/README.md" "$ROOT/LICENSE" \
	"$ROOT/THIRD_PARTY_NOTICES.txt" "$DIST/$NAME/"
chmod 755 "$DIST/$NAME"/*.sh "$DIST/$NAME/gst-overlay-boot"
(cd "$DIST" && tar czf "$NAME.tar.gz" "$NAME" && sha256sum "$NAME.tar.gz" >"$NAME.tar.gz.sha256")
cat "$DIST/$NAME.tar.gz.sha256"
