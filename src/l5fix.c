/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "l5fix.h"

#include <stdlib.h>
#include <string.h>

#include <libdovi/rpu_parser.h>

#define HEVC_NAL_UNSPEC62 62

int
l5fix_decide (int width, int height, int tolerance,
    const uint16_t in[4], uint16_t out[4])
{
  int canvas_w, canvas_h, sum;

  memcpy (out, in, 4 * sizeof (uint16_t));
  if (width <= 0 || height <= 0)
    return 0;
  if (tolerance < 0)
    tolerance = 0;

  if (width > 1920 || height > 1080) {
    canvas_w = 3840;
    canvas_h = 2160;
  } else {
    canvas_w = 1920;
    canvas_h = 1080;
  }

  sum = in[L5_TOP] + in[L5_BOTTOM];
  if (sum > 0 && height < canvas_h && abs (height + sum - canvas_h) <= tolerance)
    out[L5_TOP] = out[L5_BOTTOM] = 0;

  sum = in[L5_LEFT] + in[L5_RIGHT];
  if (sum > 0 && width < canvas_w && abs (width + sum - canvas_w) <= tolerance)
    out[L5_LEFT] = out[L5_RIGHT] = 0;

  return memcmp (in, out, 4 * sizeof (uint16_t)) != 0;
}

/* Rewrite one UNSPEC62 NAL unit (0x7C01 header included, escaped payload).
 * Returns a malloc()ed replacement in *repl, or leaves it NULL. */
static void
rewrite_rpu (const uint8_t * nal, size_t len, int width, int height,
    int tolerance, uint8_t ** repl, size_t * repl_len, L5FixStats * stats)
{
  DoviRpuOpaque *rpu;
  const DoviVdrDmData *dm;
  const DoviData *data;
  uint16_t in[4], out[4];

  *repl = NULL;
  *repl_len = 0;

  rpu = dovi_parse_unspec62_nalu (nal, len);
  if (!rpu)
    return;
  if (dovi_rpu_get_error (rpu)) {
    stats->errors++;
    goto done;
  }
  stats->rpus++;

  dm = dovi_rpu_get_vdr_dm_data (rpu);
  if (!dm)
    goto done;                  /* no DM metadata, hence no L5 */
  if (!dm->dm_data.level5) {
    dovi_rpu_free_vdr_dm_data (dm);
    goto done;
  }
  in[L5_LEFT] = dm->dm_data.level5->active_area_left_offset;
  in[L5_RIGHT] = dm->dm_data.level5->active_area_right_offset;
  in[L5_TOP] = dm->dm_data.level5->active_area_top_offset;
  in[L5_BOTTOM] = dm->dm_data.level5->active_area_bottom_offset;
  dovi_rpu_free_vdr_dm_data (dm);

  if (!l5fix_decide (width, height, tolerance, in, out))
    goto done;

  if (dovi_rpu_set_active_area_offsets (rpu, out[L5_LEFT], out[L5_RIGHT],
          out[L5_TOP], out[L5_BOTTOM]) != 0) {
    stats->errors++;
    goto done;
  }
  data = dovi_write_unspec62_nalu (rpu);
  if (!data) {
    stats->errors++;
    goto done;
  }
  *repl = malloc (data->len);
  if (*repl) {
    memcpy (*repl, data->data, data->len);
    *repl_len = data->len;
    if (stats->rewritten == 0) {
      memcpy (stats->first_old, in, sizeof in);
      memcpy (stats->first_new, out, sizeof out);
    }
    stats->rewritten++;
  }
  dovi_data_free (data);

done:
  dovi_rpu_free (rpu);
}

static size_t
read_be (const uint8_t * p, int n)
{
  size_t v = 0;
  int i;

  for (i = 0; i < n; i++)
    v = (v << 8) | p[i];
  return v;
}

static void
write_be (uint8_t * p, size_t v, int n)
{
  int i;

  for (i = n - 1; i >= 0; i--) {
    p[i] = (uint8_t) (v & 0xff);
    v >>= 8;
  }
}

/* Append one length-prefixed NAL unit to the growing output buffer. */
static int
append_nal (uint8_t ** buf, size_t * used, size_t * cap, int n,
    const uint8_t * nal, size_t len)
{
  size_t need = *used + (size_t) n + len;

  if (need > *cap) {
    size_t ncap = need + need / 4;
    uint8_t *nb = realloc (*buf, ncap);
    if (!nb)
      return -1;
    *buf = nb;
    *cap = ncap;
  }
  write_be (*buf + *used, len, n);
  memcpy (*buf + *used + n, nal, len);
  *used = need;
  return 0;
}

int
l5fix_process_au (const uint8_t * au, size_t len, int nal_len_size,
    int width, int height, int tolerance,
    uint8_t ** out, size_t * out_len, L5FixStats * stats)
{
  uint8_t *buf = NULL;
  size_t used = 0, cap = 0, pos = 0;
  int changed = 0;

  if (nal_len_size < 1 || nal_len_size > 4)
    return -1;
  stats->aus++;

  while (pos < len) {
    const uint8_t *nal;
    size_t start = pos, nlen;
    uint8_t *repl = NULL;
    size_t repl_len = 0;

    if (len - pos < (size_t) nal_len_size)
      goto malformed;
    nlen = read_be (au + pos, nal_len_size);
    pos += nal_len_size;
    if (nlen > len - pos)
      goto malformed;
    nal = au + pos;
    pos += nlen;

    if (nlen >= 2 && ((nal[0] >> 1) & 0x3f) == HEVC_NAL_UNSPEC62)
      rewrite_rpu (nal, nlen, width, height, tolerance, &repl, &repl_len, stats);

    /* the new length must fit the stream's NAL length field */
    if (repl && nal_len_size < 4 && (repl_len >> (8 * nal_len_size)) != 0) {
      free (repl);
      repl = NULL;
      stats->errors++;
    }

    if (repl && !changed) {
      cap = len + repl_len + 64;
      buf = malloc (cap);
      if (!buf) {
        free (repl);
        return 0;               /* out of memory: leave the access unit alone */
      }
      memcpy (buf, au, start);
      used = start;
      changed = 1;
    }
    if (changed) {
      int r = repl ? append_nal (&buf, &used, &cap, nal_len_size, repl, repl_len)
          : append_nal (&buf, &used, &cap, nal_len_size, nal, nlen);
      if (r != 0) {
        free (repl);
        free (buf);
        return 0;
      }
    }
    free (repl);
  }

  if (!changed)
    return 0;
  *out = buf;
  *out_len = used;
  return 1;

malformed:
  stats->malformed++;
  free (buf);
  return -1;
}
