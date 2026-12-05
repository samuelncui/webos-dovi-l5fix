/* SPDX-License-Identifier: LGPL-2.1-or-later
 *
 * l5fix: correct Dolby Vision L5 (active area) offsets that still describe the
 * letterbox bars of an uncropped frame after the encode was cropped.
 *
 * Independent of GStreamer so it can be unit tested on the build host.
 */
#ifndef L5FIX_H
#define L5FIX_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Default tolerance, in pixels, between "coded size + offsets" and the canvas. */
#define L5FIX_DEFAULT_TOLERANCE 8

enum { L5_LEFT = 0, L5_RIGHT = 1, L5_TOP = 2, L5_BOTTOM = 3 };

typedef struct {
  uint64_t aus;           /* access units seen */
  uint64_t rpus;          /* RPU NAL units parsed */
  uint64_t rewritten;     /* RPU NAL units rewritten */
  uint64_t errors;        /* RPU parse/write errors (left untouched) */
  uint64_t malformed;     /* access units with invalid NAL lengths (left untouched) */
  uint16_t first_old[4];  /* offsets of the first rewritten RPU */
  uint16_t first_new[4];
} L5FixStats;

/* Decide the corrected offsets for one frame.
 *
 * The canvas is 3840x2160 for frames larger than 1920x1080, else 1920x1080.
 * For each axis, offsets are reset to 0 only when the coded size is smaller
 * than the canvas and coded size + both offsets equals the canvas within
 * `tolerance` pixels, i.e. the offsets describe exactly the bars that the
 * encode cropped away. Anything else is left as it is.
 *
 * in/out are indexed with L5_LEFT..L5_BOTTOM. Returns 1 if out differs from in. */
int l5fix_decide (int width, int height, int tolerance,
    const uint16_t in[4], uint16_t out[4]);

/* Process one access unit of length-prefixed NAL units (hvc1/hev1 framing).
 *
 * Returns 0 when nothing changed (*out untouched), 1 when an RPU was rewritten
 * (*out is a malloc()ed copy of the access unit with the new RPU, *out_len its
 * size; free() it), or -1 when the NAL lengths are invalid. */
int l5fix_process_au (const uint8_t * au, size_t len, int nal_len_size,
    int width, int height, int tolerance,
    uint8_t ** out, size_t * out_len, L5FixStats * stats);

#ifdef __cplusplus
}
#endif
#endif /* L5FIX_H */
