# Changelog

## 0.1.0 (unreleased)

- `dovil5fix` GStreamer element: resets Dolby Vision L5 active-area offsets that describe the bars
  of the uncropped frame in cropped HEVC encodes; passes everything else through unchanged.
- Shared GStreamer registry overlay (`gst-overlay.sh`) with boot hook, installer and uninstaller for
  rooted LG webOS TVs.
- Unit tests, synthetic-media integration tests, cross build for 32-bit ARM webOS userlands.
