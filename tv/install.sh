#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Install dovil5fix on a rooted LG webOS TV. Run as root from the unpacked
# release directory:  sh install.sh
# Copies the plugin to /media/developer/dovil5fix, adds its directory to the
# shared GStreamer registry overlay, applies the overlay now and installs the
# boot hook. Nothing is written to system partitions; uninstall.sh undoes it.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
D=/media/developer/dovil5fix
B=/var/lib/webosbrew

[ "$(id -u)" = 0 ] || { echo "run as root" >&2; exit 1; }
[ -f "$HERE/libgstdovil5fix.so" ] || { echo "missing libgstdovil5fix.so next to install.sh" >&2; exit 1; }

mkdir -p "$D/plugins" "$B/init.d"
cp "$HERE/libgstdovil5fix.so" "$D/plugins/libgstdovil5fix.so.tmp"
mv "$D/plugins/libgstdovil5fix.so.tmp" "$D/plugins/libgstdovil5fix.so"
[ -f "$D/dovil5fix.conf" ] || cp "$HERE/dovil5fix.conf" "$D/dovil5fix.conf"
cp "$HERE/gst-overlay.sh" "$B/gst-overlay.sh"
grep -qx "$D/plugins" "$B/gst-overlay.dirs" 2>/dev/null || echo "$D/plugins" >>"$B/gst-overlay.dirs"
cp "$HERE/gst-overlay-boot" "$B/init.d/30-gst-overlay"
chmod 755 "$B/init.d/30-gst-overlay"

sh "$B/gst-overlay.sh" remove >/dev/null
sh "$B/gst-overlay.sh" install
for p in $(pidof starfish-media-pipeline); do
	n=$(for t in /proc/$p/task/*; do cat "$t/comm" 2>/dev/null; done | grep -vxE 'starfish-media-|tLibSystrim|tFragmentation' | wc -l)
	[ "$n" -eq 0 ] && kill "$p" && echo "stopped idle pipeline $p"
done
echo "done: start a new playback (log: /tmp/dovil5fix.log)"
