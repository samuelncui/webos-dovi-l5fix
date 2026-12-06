# webos-dovi-l5fix

A GStreamer plugin for **rooted LG webOS TVs** that fixes dimmed bands at the top and bottom of
Dolby Vision movies whose encodes were cropped without updating their Dolby Vision metadata. It
corrects the metadata while the video plays; the files are never modified.

## The problem

Many UHD encodes crop the letterbox bars away (3840x2160 becomes, say, 3840x1608) but keep the
original Dolby Vision RPU. Its level 5 (L5) block still says that about 276 rows at the top and
276 at the bottom are letterbox. Once the TV actually renders Dolby Vision, it treats those rows of
the real picture as bars and dims them: two darker bands across the image.

Check a file with [dovi_tool](https://github.com/quietvoid/dovi_tool):

```sh
ffmpeg -ss 600 -i movie.mkv -map 0:v:0 -c copy -bsf:v hevc_mp4toannexb -frames:v 24 -f hevc sample.hevc
dovi_tool extract-rpu -i sample.hevc -o rpu.bin
dovi_tool info -i rpu.bin -f 0 | grep -A5 Level5
```

A 3840x1608 video with `active_area_top_offset: 276` and `active_area_bottom_offset: 276` is
affected; 1608 + 276 + 276 = 2160 is the uncropped frame.

## How it works

The plugin registers one element, `dovil5fix`, as a video parser with a rank above `h265parse`,
so LG's media pipeline plugs it between the Matroska demuxer and the Dolby Vision decoder
(`dvbin`). For every access unit it finds the Dolby Vision RPU (HEVC NAL type 62), parses it with
[libdovi](https://github.com/quietvoid/dovi_tool/tree/main/dolby_vision) and resets the L5 offsets
to 0 only when they describe exactly the bars the encode cropped away:

- the frame is smaller than the 3840x2160 (or 1920x1080) canvas on that axis, and
- frame size + both offsets equals the canvas within 8 pixels.

Everything else passes through byte for byte: other NAL units, RPUs without L5, correct L5, and
real bars in uncropped frames. The caps are forwarded unchanged apart from `parsed=true`. Each
playback logs one line at start, one at the first rewrite and a summary at stop to
`/tmp/dovil5fix.log`.

## Compatibility

| | |
|---|---|
| Tested | LG OLED65G6PSA, webOS 11.2.0 (firmware 43.21.98), Homebrew Channel root, Matroska direct play from Litefin: the bands are gone and Dolby Vision stays on |
| Requires | root; 32-bit ARM userland (soft-float ABI); glibc ≥ 2.34, GLib ≥ 2.56, GStreamer ≥ 1.18 |
| Covers | HEVC from the Matroska demuxer (`stream-format` hvc1/hev1, `alignment` au) |
| Not covered | HLS/MPEG-TS playback (byte-stream HEVC), other L5 errors, dual-layer profile 7 enhancement layers |

Other models and firmware are untested. The cross build links against the TV's own libraries, so
build against yours (see below).

## Install

You need a rooted TV with Homebrew Channel and root SSH. Copy the release directory to the TV and
run the installer as root:

```sh
tar xzf webos-dovi-l5fix-0.1.0-armv7.tar.gz
scp -r webos-dovi-l5fix-0.1.0-armv7 root@TV:/tmp/
ssh root@TV 'sh /tmp/webos-dovi-l5fix-0.1.0-armv7/install.sh'
```

The installer:

- copies the plugin to `/media/developer/dovil5fix/plugins/` and an example configuration to
  `/media/developer/dovil5fix/dovil5fix.conf`;
- adds that directory to `/var/lib/webosbrew/gst-overlay.dirs` and installs
  `/var/lib/webosbrew/gst-overlay.sh` and the boot hook `/var/lib/webosbrew/init.d/30-gst-overlay`;
- builds the registry overlay and mounts it now, then stops idle pre-started media pipelines.

No system partition is written. Start a new playback afterwards and check `/tmp/dovil5fix.log`.

To remove it: `sh uninstall.sh` from the same directory.

### The registry overlay

LG's media pipelines read a fixed GStreamer registry (`/mnt/flash/data/gst_1_0_registry.arm.bin`)
and never rescan it. `gst-overlay.sh` builds a copy in `/tmp` that also scans the directories
listed in `/var/lib/webosbrew/gst-overlay.dirs`, refuses to continue if any stock feature would be
lost, and bind-mounts it over LG's file. A reboot or `gst-overlay.sh remove` undoes it; the boot
hook applies it again at every boot (skip one boot with
`touch /var/lib/webosbrew/gst-overlay.disabled`).

Several plugins can share the overlay: add each plugin directory to `gst-overlay.dirs` instead of
letting each project mount its own registry, which would replace the others. For example, with
[webos-lghd](https://github.com/File48/webos-lghd) add its plugin directory and do not use its own
registry install.

## Configuration

`/media/developer/dovil5fix/dovil5fix.conf`, `KEY=value` per line, read at each playback start
(LG's pipeline processes receive no environment variables; for tests, environment variables of the
same name take precedence):

| Key | Default | Meaning |
|---|---|---|
| `DOVIL5FIX_DISABLE` | `0` | `1` passes everything through |
| `DOVIL5FIX_TOLERANCE` | `8` | pixels of slack in "frame size + offsets = canvas" |
| `DOVIL5FIX_LOG` | `/tmp/dovil5fix.log` | log file, `0` disables it |
| `DOVIL5FIX_REGISTER` | `1` | `0` does not register the element (applies when the overlay is rebuilt) |

## Build

Everything builds in the container described by `Containerfile` (Ubuntu 24.04, Rust with the
`armv7-unknown-linux-gnueabi` target, cargo-c, the ARM cross compiler, and ffmpeg, mkvtoolnix and
dovi_tool for the tests). libdovi is the pinned submodule `third_party/dovi_tool` (tag
`libdovi-3.4.0`).

```sh
git clone --recurse-submodules https://github.com/samuelncui/webos-dovi-l5fix
cd webos-dovi-l5fix
podman build -t webos-dovi-l5fix-build .
alias run='podman run --rm --network host -v "$PWD":/src:Z -w /src webos-dovi-l5fix-build'

run make libdovi && run make check           # native build, unit and integration tests
scripts/fetch-sysroot.sh root@TV             # the TV's libraries, for linking only
run scripts/cross-build.sh                   # build/armv7/libgstdovil5fix.so
run scripts/package.sh                       # build/dist/webos-dovi-l5fix-VERSION-armv7.tar.gz
```

The cross build links with `--no-undefined` against the TV's libraries, so a symbol the TV lacks
fails at build time. GLib API usage is capped at 2.56.

## Tests

- `make test`: unit tests of the offset rule and the access unit rewriting, with RPUs generated by
  libdovi.
- `make integration`: builds small synthetic Dolby Vision profile 8 MKVs (test pattern, generated
  RPUs), runs them through `matroskademux ! dovil5fix ! matroskamux`, and checks the output L5,
  that every non-RPU byte of the video is unchanged, the RPU count, and that `parsebin` picks
  `dovil5fix` over `h265parse`.

No media content is used or stored.

## License

LGPL-2.1-or-later, see `LICENSE`. The plugin binary statically links libdovi (MIT), its Rust
dependencies and the Rust standard library; their licenses are in `THIRD_PARTY_NOTICES.txt`, which
`scripts/third-party-notices.sh` regenerates and every release includes. `cross/glibconfig-armel32.h` is a
generated GLib header (LGPL-2.1-or-later). `tv/gst-overlay.sh` is derived from `tv/lghd.sh` of
[webos-lghd](https://github.com/File48/webos-lghd) (LGPL-2.1-or-later).

## Acknowledgements

- [quietvoid/dovi_tool](https://github.com/quietvoid/dovi_tool) for libdovi, which does all RPU
  parsing and writing.
- [File48/webos-lghd](https://github.com/File48/webos-lghd) for showing how to add GStreamer
  elements to LG's media pipeline on a rooted TV.

Not affiliated with LG Electronics or Dolby Laboratories. This software modifies metadata in the
playback path of a rooted TV; use it at your own risk. It was developed with the help of an AI
assistant.
