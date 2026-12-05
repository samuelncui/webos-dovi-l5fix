/* SPDX-License-Identifier: LGPL-2.1-or-later
 *
 * dovil5fix: GStreamer element that corrects Dolby Vision L5 (active area)
 * metadata left over from the uncropped frame in cropped HEVC encodes.
 *
 * Many encodes crop the letterbox bars (e.g. 3840x2160 -> 3840x1608) but keep
 * the original RPU, whose L5 block still marks ~276 rows at the top and bottom
 * as bars. A Dolby Vision display then treats those rows of the real picture
 * as letterbox and dims them. This element sits where h265parse would (it is
 * registered as a parser with a higher rank), rewrites such RPUs with the
 * offsets reset to 0, and passes everything else through untouched.
 *
 * Settings (environment variable, else KEY=value lines in CONF_PATH, read when
 * the element starts; LG's media pipeline processes get no environment):
 *   DOVIL5FIX_DISABLE=1       pass everything through
 *   DOVIL5FIX_TOLERANCE=n     pixels of slack for "size + offsets == canvas" (default 8)
 *   DOVIL5FIX_LOG=path|0      log file (default LOG_PATH), 0 disables it
 *   DOVIL5FIX_REGISTER=0      do not register the element (read when the registry is built)
 */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <gst/gst.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "l5fix.h"

#ifndef PACKAGE_VERSION
#define PACKAGE_VERSION "0.1.0"
#endif
#ifndef CONF_PATH
#define CONF_PATH "/media/developer/dovil5fix/dovil5fix.conf"
#endif
#ifndef LOG_PATH
#define LOG_PATH "/tmp/dovil5fix.log"
#endif

GST_DEBUG_CATEGORY_STATIC (dovil5fix_debug);
#define GST_CAT_DEFAULT dovil5fix_debug

typedef struct _GstDoviL5Fix
{
  GstElement parent;
  GstPad *sinkpad, *srcpad;

  gint width, height;
  guint nal_len_size;
  gint tolerance;
  gboolean enabled;
  gchar *log_path;

  L5FixStats stats;
  gboolean logged_first, logged_malformed;
} GstDoviL5Fix;

typedef struct _GstDoviL5FixClass
{
  GstElementClass parent_class;
} GstDoviL5FixClass;

GType gst_dovil5fix_get_type (void);
G_DEFINE_TYPE (GstDoviL5Fix, gst_dovil5fix, GST_TYPE_ELEMENT);
#define DOVIL5FIX(o) ((GstDoviL5Fix *) (o))

#define HEVC_CAPS "video/x-h265, stream-format=(string){ hvc1, hev1 }, alignment=(string)au"

static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE ("sink",
    GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS (HEVC_CAPS));
static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE ("src",
    GST_PAD_SRC, GST_PAD_ALWAYS,
    GST_STATIC_CAPS (HEVC_CAPS ", parsed=(boolean)true"));

/* ---- settings and log ---------------------------------------------------- */

static gchar *
cfg_get (const gchar * name)
{
  const gchar *e = g_getenv (name);
  gchar *buf = NULL, **lines, *res = NULL;
  gsize n = strlen (name);
  guint i;

  if (e && *e)
    return g_strdup (e);
  if (!g_file_get_contents (CONF_PATH, &buf, NULL, NULL))
    return NULL;
  lines = g_strsplit (buf, "\n", -1);
  for (i = 0; lines[i]; i++) {
    gchar *l = g_strstrip (lines[i]);
    if (strncmp (l, name, n) == 0 && l[n] == '=') {
      g_free (res);
      res = g_strdup (l + n + 1);
    }
  }
  g_strfreev (lines);
  g_free (buf);
  return res;
}

static gboolean
cfg_bool (const gchar * name, gboolean def)
{
  gchar *v = cfg_get (name);
  gboolean r = def;

  if (v && *v)
    r = !(v[0] == '0' || v[0] == 'n' || v[0] == 'N' || v[0] == 'f' || v[0] == 'F');
  g_free (v);
  return r;
}

static gint
cfg_int (const gchar * name, gint def)
{
  gchar *v = cfg_get (name);
  gint r = (v && *v) ? atoi (v) : def;

  g_free (v);
  return r;
}

static void
l5_log (GstDoviL5Fix * self, const gchar * fmt, ...) G_GNUC_PRINTF (2, 3);

static void
l5_log (GstDoviL5Fix * self, const gchar * fmt, ...)
{
  va_list ap;
  gchar *msg;
  FILE *f;
  time_t t;
  struct tm tm;

  va_start (ap, fmt);
  msg = g_strdup_vprintf (fmt, ap);
  va_end (ap);
  GST_INFO_OBJECT (self, "%s", msg);
  if (self->log_path && (f = fopen (self->log_path, "a"))) {
    t = time (NULL);
    localtime_r (&t, &tm);
    fprintf (f, "%02d:%02d:%02d [%d] %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec,
        (int) getpid (), msg);
    fclose (f);
  }
  g_free (msg);
}

static void
load_settings (GstDoviL5Fix * self)
{
  gchar *log = cfg_get ("DOVIL5FIX_LOG");

  self->enabled = !cfg_bool ("DOVIL5FIX_DISABLE", FALSE);
  self->tolerance = cfg_int ("DOVIL5FIX_TOLERANCE", L5FIX_DEFAULT_TOLERANCE);
  g_free (self->log_path);
  if (log && strcmp (log, "0") == 0)
    self->log_path = NULL;
  else
    self->log_path = g_strdup (log && *log ? log : LOG_PATH);
  g_free (log);
}

/* ---- caps ---------------------------------------------------------------- */

static void
read_caps (GstDoviL5Fix * self, GstCaps * caps)
{
  GstStructure *s = gst_caps_get_structure (caps, 0);
  const GValue *v;
  GstMapInfo m;

  self->width = self->height = 0;
  gst_structure_get_int (s, "width", &self->width);
  gst_structure_get_int (s, "height", &self->height);

  /* lengthSizeMinusOne lives in byte 21 of the hvcC record */
  self->nal_len_size = 4;
  v = gst_structure_get_value (s, "codec_data");
  if (v && GST_VALUE_HOLDS_BUFFER (v)) {
    GstBuffer *b = gst_value_get_buffer (v);
    if (gst_buffer_map (b, &m, GST_MAP_READ)) {
      if (m.size > 21)
        self->nal_len_size = (m.data[21] & 3) + 1;
      gst_buffer_unmap (b, &m);
    }
  }
}

static GstCaps *
make_src_caps (GstCaps * in)
{
  GstCaps *c = gst_caps_copy (in);
  guint i;

  for (i = 0; i < gst_caps_get_size (c); i++)
    gst_structure_set (gst_caps_get_structure (c, i), "parsed", G_TYPE_BOOLEAN,
        TRUE, NULL);
  return c;
}

/* ---- data flow ----------------------------------------------------------- */

static GstFlowReturn
gst_dovil5fix_chain (GstPad * pad, GstObject * parent, GstBuffer * buf)
{
  GstDoviL5Fix *self = DOVIL5FIX (parent);
  GstMapInfo m;
  uint8_t *out = NULL;
  size_t out_len = 0;
  int r;
  GstBuffer *nb;

  if (!self->enabled || self->height <= 0)
    return gst_pad_push (self->srcpad, buf);
  if (!gst_buffer_map (buf, &m, GST_MAP_READ))
    return gst_pad_push (self->srcpad, buf);

  r = l5fix_process_au (m.data, m.size, (int) self->nal_len_size, self->width,
      self->height, self->tolerance, &out, &out_len, &self->stats);
  gst_buffer_unmap (buf, &m);

  if (r < 0 && !self->logged_malformed) {
    self->logged_malformed = TRUE;
    l5_log (self, "invalid NAL lengths (nal_len_size=%u); passing through",
        self->nal_len_size);
  }
  if (r != 1)
    return gst_pad_push (self->srcpad, buf);

  if (!self->logged_first) {
    const uint16_t *o = self->stats.first_old, *n = self->stats.first_new;
    self->logged_first = TRUE;
    l5_log (self, "%dx%d: L5 l/r/t/b %u/%u/%u/%u -> %u/%u/%u/%u (first rewrite)",
        self->width, self->height, o[0], o[1], o[2], o[3], n[0], n[1], n[2], n[3]);
  }
  nb = gst_buffer_new_wrapped (out, out_len);
  gst_buffer_copy_into (nb, buf, GST_BUFFER_COPY_METADATA, 0, -1);
  gst_buffer_unref (buf);
  return gst_pad_push (self->srcpad, nb);
}

static gboolean
gst_dovil5fix_sink_event (GstPad * pad, GstObject * parent, GstEvent * ev)
{
  GstDoviL5Fix *self = DOVIL5FIX (parent);

  if (GST_EVENT_TYPE (ev) == GST_EVENT_CAPS) {
    GstCaps *c, *out;
    gboolean ok;

    gst_event_parse_caps (ev, &c);
    read_caps (self, c);
    l5_log (self, "caps %dx%d nal_len_size=%u enabled=%d tolerance=%d",
        self->width, self->height, self->nal_len_size, self->enabled,
        self->tolerance);
    out = make_src_caps (c);
    ok = gst_pad_push_event (self->srcpad, gst_event_new_caps (out));
    gst_caps_unref (out);
    gst_event_unref (ev);
    return ok;
  }
  return gst_pad_event_default (pad, parent, ev);
}

static gboolean
gst_dovil5fix_sink_query (GstPad * pad, GstObject * parent, GstQuery * q)
{
  switch (GST_QUERY_TYPE (q)) {
    case GST_QUERY_CAPS:{
      GstCaps *filter, *tmpl = gst_pad_get_pad_template_caps (pad), *res;

      gst_query_parse_caps (q, &filter);
      res = filter ? gst_caps_intersect_full (filter, tmpl,
          GST_CAPS_INTERSECT_FIRST) : gst_caps_ref (tmpl);
      gst_query_set_caps_result (q, res);
      gst_caps_unref (res);
      gst_caps_unref (tmpl);
      return TRUE;
    }
    case GST_QUERY_ACCEPT_CAPS:{
      GstCaps *c, *tmpl = gst_pad_get_pad_template_caps (pad);

      gst_query_parse_accept_caps (q, &c);
      gst_query_set_accept_caps_result (q, gst_caps_can_intersect (c, tmpl));
      gst_caps_unref (tmpl);
      return TRUE;
    }
    default:
      return gst_pad_query_default (pad, parent, q);
  }
}

/* ---- lifecycle ----------------------------------------------------------- */

static GstStateChangeReturn
gst_dovil5fix_change_state (GstElement * e, GstStateChange t)
{
  GstDoviL5Fix *self = DOVIL5FIX (e);
  GstStateChangeReturn r;

  if (t == GST_STATE_CHANGE_READY_TO_PAUSED) {
    load_settings (self);
    memset (&self->stats, 0, sizeof self->stats);
    self->logged_first = self->logged_malformed = FALSE;
  }
  r = GST_ELEMENT_CLASS (gst_dovil5fix_parent_class)->change_state (e, t);
  if (t == GST_STATE_CHANGE_PAUSED_TO_READY && self->stats.aus > 0)
    l5_log (self, "stop: aus=%" G_GUINT64_FORMAT " rpus=%" G_GUINT64_FORMAT
        " rewritten=%" G_GUINT64_FORMAT " errors=%" G_GUINT64_FORMAT
        " malformed=%" G_GUINT64_FORMAT, self->stats.aus, self->stats.rpus,
        self->stats.rewritten, self->stats.errors, self->stats.malformed);
  return r;
}

static void
gst_dovil5fix_finalize (GObject * o)
{
  g_free (DOVIL5FIX (o)->log_path);
  G_OBJECT_CLASS (gst_dovil5fix_parent_class)->finalize (o);
}

static void
gst_dovil5fix_class_init (GstDoviL5FixClass * klass)
{
  GstElementClass *ec = GST_ELEMENT_CLASS (klass);

  G_OBJECT_CLASS (klass)->finalize = gst_dovil5fix_finalize;
  ec->change_state = gst_dovil5fix_change_state;
  gst_element_class_add_static_pad_template (ec, &sink_template);
  gst_element_class_add_static_pad_template (ec, &src_template);
  gst_element_class_set_static_metadata (ec, "Dolby Vision L5 fixer",
      "Codec/Parser/Converter/Video",
      "Resets Dolby Vision L5 active-area offsets that describe bars an encode cropped away",
      "webos-dovi-l5fix contributors");
}

static void
gst_dovil5fix_init (GstDoviL5Fix * self)
{
  self->sinkpad = gst_pad_new_from_static_template (&sink_template, "sink");
  gst_pad_set_chain_function (self->sinkpad, gst_dovil5fix_chain);
  gst_pad_set_event_function (self->sinkpad, gst_dovil5fix_sink_event);
  gst_pad_set_query_function (self->sinkpad, gst_dovil5fix_sink_query);
  gst_element_add_pad (GST_ELEMENT (self), self->sinkpad);

  self->srcpad = gst_pad_new_from_static_template (&src_template, "src");
  gst_pad_use_fixed_caps (self->srcpad);
  gst_element_add_pad (GST_ELEMENT (self), self->srcpad);

  self->nal_len_size = 4;
  self->tolerance = L5FIX_DEFAULT_TOLERANCE;
  self->enabled = TRUE;
}

static gboolean
plugin_init (GstPlugin * plugin)
{
  GST_DEBUG_CATEGORY_INIT (dovil5fix_debug, "dovil5fix", 0,
      "Dolby Vision L5 fixer");
  if (!cfg_bool ("DOVIL5FIX_REGISTER", TRUE))
    return TRUE;
  return gst_element_register (plugin, "dovil5fix", GST_RANK_PRIMARY + 10,
      gst_dovil5fix_get_type ());
}

#define PACKAGE "dovil5fix"
/* Built against 1.18 API only, so the plugin also loads on older webOS GStreamer. */
GST_PLUGIN_DEFINE (GST_VERSION_MAJOR, 18, dovil5fix,
    "Dolby Vision L5 active-area fixer for cropped HEVC encodes", plugin_init,
    PACKAGE_VERSION, "LGPL", "webos-dovi-l5fix",
    "https://github.com/samuelncui/webos-dovi-l5fix")
