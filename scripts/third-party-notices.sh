#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Regenerate THIRD_PARTY_NOTICES.txt: the licenses of the Rust code that the
# plugin binary links statically (libdovi, its dependencies and the Rust
# standard library). Run inside the project container from the repo root.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/THIRD_PARTY_NOTICES.txt
cd "$ROOT/third_party/dovi_tool/dolby_vision"
cargo fetch -q
REG=$(ls -d "${CARGO_HOME:-$HOME/.cargo}"/registry/src/*/ | head -1)

{
	echo "Third-party software in libgstdovil5fix.so"
	echo "==========================================="
	echo
	echo "The plugin binary statically links libdovi and the Rust crates and Rust standard library"
	echo "listed below. Their licenses follow. libgcc parts linked with -static-libgcc are covered by"
	echo "the GCC Runtime Library Exception. Build-time-only crates (procedural macros) are not listed."
	echo
	cargo tree -e normal --features capi --target armv7-unknown-linux-gnueabi --prefix none \
		-f '{p} | {l}' 2>/dev/null | grep -v '(proc-macro)' | grep -v -E '^(proc-macro2|quote|syn|unicode-ident) ' |
		sed 's/ (\*)$//; s/ (\/[^)]*)//' | sort -u | sed 's/^/  /'
	echo "  Rust standard library | MIT OR Apache-2.0"
	echo
	echo "libdovi (dolby_vision)"
	echo "----------------------"
	cat LICENSE
	cargo tree -e normal --features capi --target armv7-unknown-linux-gnueabi --prefix none -f '{p}' 2>/dev/null |
		grep -v '(proc-macro)' | grep -v -E '^(dolby_vision|proc-macro2|quote|syn|unicode-ident) ' |
		sed 's/ (\*)$//' | sort -u | while read -r name ver _; do
		dir=$REG$name-${ver#v}
		lic=$(ls "$dir"/LICENSE-MIT "$dir"/LICENSE-MIT.md "$dir"/LICENSES/MIT.txt "$dir"/LICENSE.txt "$dir"/LICENSE "$dir"/LICENSE.md \
			"$dir"/UNLICENSE "$dir"/COPYING 2>/dev/null | head -1 || true)
		echo
		echo "$name $ver"
		echo "$name $ver" | sed 's/./-/g'
		if [ -n "$lic" ]; then cat "$lic"; else echo "(license file not found in the crate; see https://crates.io/crates/$name)"; fi
	done
	echo
	echo "Rust standard library"
	echo "---------------------"
	echo "Copyright (c) The Rust Project Contributors. Licensed under the MIT license or the Apache"
	echo "License, Version 2.0, at your option: https://github.com/rust-lang/rust/blob/master/COPYRIGHT"
	echo
	sed -n '/^Permission is hereby granted/,$p' LICENSE
} >"$OUT"
echo "wrote $OUT ($(wc -l <"$OUT") lines)"
