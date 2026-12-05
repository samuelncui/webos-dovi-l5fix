#!/bin/sh
# SPDX-License-Identifier: LGPL-2.1-or-later
# Build libdovi (third_party/dovi_tool/dolby_vision, pinned submodule) as a
# static library with cargo-c and install it under PREFIX.
#   scripts/build-libdovi.sh PREFIX [RUST_TARGET]
set -eu
PREFIX=$1
TARGET=${2:-}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=$ROOT/third_party/dovi_tool/dolby_vision

[ -f "$SRC/Cargo.toml" ] || { echo "missing $SRC: run git submodule update --init" >&2; exit 1; }
cd "$SRC"
set -- --release --library-type staticlib --prefix "$PREFIX" --libdir lib --includedir include \
	--target-dir "$PREFIX/target"
[ -n "$TARGET" ] && set -- "$@" --target "$TARGET"
cargo cinstall "$@"
ls -l "$PREFIX/lib/libdovi.a" "$PREFIX/include/libdovi/rpu_parser.h"
