#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Integration test: build tiny Dolby Vision profile 8 MKVs (synthetic picture,
# generated RPUs), run them through GStreamer with dovil5fix and check the L5
# metadata and the untouched video data of the result.
# Needs gst-launch-1.0 with the matroska plugin, ffmpeg with libx265, dovi_tool, mkvmerge.
#   tests/integration.sh [BUILD_DIR]
set -eu
BUILD=$(cd "${1:-build/native}" && pwd)
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
export GST_PLUGIN_PATH="$BUILD" GST_REGISTRY_1_0="$W/registry.bin" DOVIL5FIX_LOG="$W/dovil5fix.log"
FAILED=0

ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; FAILED=1; }

# make_mkv NAME WIDTH HEIGHT TOP BOTTOM
make_mkv() {
	ffmpeg -nostdin -hide_banner -loglevel error -f lavfi -i "testsrc2=size=$2x$3:rate=24" -frames:v 3 \
		-c:v libx265 -preset ultrafast -x265-params log-level=error -pix_fmt yuv420p10le -f hevc "$W/$1.hevc"
	cat >"$W/$1.json" <<EOF
{"cm_version":"V40","length":3,"shots":[{"start":0,"duration":3}],
 "level5":{"active_area_left_offset":0,"active_area_right_offset":0,"active_area_top_offset":$4,"active_area_bottom_offset":$5},
 "level6":{"max_display_mastering_luminance":1000,"min_display_mastering_luminance":1,"max_content_light_level":1000,"max_frame_average_light_level":400}}
EOF
	dovi_tool generate -j "$W/$1.json" -o "$W/$1.rpu" >/dev/null
	dovi_tool inject-rpu -i "$W/$1.hevc" --rpu-in "$W/$1.rpu" -o "$W/$1.dv.hevc" >/dev/null
	mkvmerge -q -o "$W/$1.mkv" "$W/$1.dv.hevc"
}

# hevc_of MKV OUT: raw Annex B HEVC of the video track
hevc_of() {
	ffmpeg -nostdin -hide_banner -loglevel error -i "$1" -map 0:v:0 -c copy -bsf:v hevc_mp4toannexb -f hevc "$2"
}

# l5_of HEVC: "left/right/top/bottom" of the first frame's RPU
l5_of() {
	dovi_tool extract-rpu -i "$1" -o "$1.rpu" >/dev/null
	dovi_tool info -i "$1.rpu" -f 0 | tr -d ' \n' |
		grep -o '"active_area_[a-z]*_offset":[0-9]*' | cut -d: -f2 | paste -sd/ -
}

# rpu_count RPU_BIN: number of RPUs in a binary RPU file
rpu_count() {
	dovi_tool info -i "$1" -s 2>/dev/null | grep -i -o 'frames: *[0-9]*' | grep -o '[0-9]*' | head -1
}

# run NAME: explicit pipeline through dovil5fix
run() {
	gst-launch-1.0 -q filesrc location="$W/$1.mkv" ! matroskademux ! dovil5fix ! matroskamux ! \
		filesink location="$W/$1.out.mkv"
}

# case NAME WIDTH HEIGHT TOP BOTTOM EXPECTED_L5
check_case() {
	make_mkv "$1" "$2" "$3" "$4" "$5"
	run "$1"
	hevc_of "$W/$1.mkv" "$W/$1.in.hevc"
	hevc_of "$W/$1.out.mkv" "$W/$1.out.hevc"
	got=$(l5_of "$W/$1.out.hevc")
	if [ "$got" = "$6" ]; then ok "$1: L5 $4/$5 at $2x$3 -> $got"; else bad "$1: expected $6, got $got"; fi
	# everything except the RPU NAL units must be byte-identical
	dovi_tool remove -i "$W/$1.in.hevc" -o "$W/$1.in.norpu.hevc" >/dev/null
	dovi_tool remove -i "$W/$1.out.hevc" -o "$W/$1.out.norpu.hevc" >/dev/null
	if cmp -s "$W/$1.in.norpu.hevc" "$W/$1.out.norpu.hevc"; then ok "$1: video data unchanged"; else bad "$1: video data changed"; fi
	l5_of "$W/$1.in.hevc" >/dev/null   # extracts $1.in.hevc.rpu
	n_in=$(rpu_count "$W/$1.in.hevc.rpu")
	n_out=$(rpu_count "$W/$1.out.hevc.rpu")
	if [ -n "$n_in" ] && [ "$n_in" = "$n_out" ]; then ok "$1: RPU count unchanged ($n_out)"; else bad "$1: RPU count $n_in -> $n_out"; fi
}

check_case cropped 3840 1604 276 277 0/0/0/0
check_case uncropped_bars 3840 2160 276 277 0/0/276/277
check_case cropped_correct 3840 1608 0 0 0/0/0/0
check_case hd_cropped 1920 800 140 140 0/0/0/0

# autoplugging: parsebin must pick dovil5fix over h265parse
if gst-launch-1.0 -v filesrc location="$W/cropped.mkv" ! parsebin ! fakesink 2>&1 | grep -q 'GstDoviL5Fix'; then
	ok "parsebin plugs dovil5fix"
else
	bad "parsebin did not plug dovil5fix"
fi

grep -q 'first rewrite' "$W/dovil5fix.log" && ok "log records the rewrite" || bad "no rewrite in log"
echo "--- log"
cat "$W/dovil5fix.log"
[ "$FAILED" = 0 ] && echo "integration: all passed" || { echo "integration: FAILED"; exit 1; }
