/*
 * VOS System-Wide Mica ("Gương Meca") Backdrop Engine for Mutter
 */

#include "config.h"

#include "compositor/vos-mica.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>
#include <string.h>

#include "core/display-private.h"
#include "core/frame.h"
#include "core/window-private.h"
#include "meta/compositor-mutter.h"
#include "ui/frames.h"

#define VOS_MICA_FALLBACK_WALLPAPER "/usr/share/backgrounds/found/default.svg"
#define VOS_MICA_BLUR_WIDTH 200
#define VOS_MICA_BLUR_RADIUS 7
#define VOS_MICA_BLUR_PASSES 3

static GSettings *mica_bg_settings = NULL;
static GSettings *mica_iface_settings = NULL;
static gboolean mica_initialized = FALSE;
static gboolean mica_enabled = FALSE;

static gchar *mica_cached_uri = NULL;
static int mica_cached_mon_w = 0;
static int mica_cached_mon_h = 0;
static int mica_buf_w = 0;
static int mica_buf_h = 0;

static guchar *mica_rgba_buf = NULL;
static cairo_surface_t *mica_cairo_surface = NULL;
static CoglTexture *mica_cogl_texture = NULL;
static CoglContext *mica_cogl_ctx = NULL;

/* Transient frame geometry set around meta_theme_draw_frame() */
static gboolean mica_cur_frame_valid = FALSE;
static int mica_cur_frame_x = 0;
static int mica_cur_frame_y = 0;
static int mica_cur_mon_x = 0;
static int mica_cur_mon_y = 0;
static int mica_cur_mon_w = 0;
static int mica_cur_mon_h = 0;

static void
vos_mica_invalidate_cache (void)
{
  g_clear_pointer (&mica_cogl_texture, cogl_object_unref);
  mica_cogl_ctx = NULL;
  g_clear_pointer (&mica_cairo_surface, cairo_surface_destroy);
  g_clear_pointer (&mica_rgba_buf, g_free);
  g_clear_pointer (&mica_cached_uri, g_free);
  mica_cached_mon_w = 0;
  mica_cached_mon_h = 0;
  mica_buf_w = 0;
  mica_buf_h = 0;
}

static void
vos_mica_queue_all_redraws (void)
{
  MetaDisplay *display = meta_get_display ();
  if (display == NULL)
    return;

  GSList *windows = meta_display_list_windows (display, META_LIST_DEFAULT);
  for (GSList *l = windows; l != NULL; l = l->next)
    {
      MetaWindow *win = l->data;
      if (win != NULL && win->frame != NULL && win->frame->ui_frame != NULL)
        meta_ui_frame_queue_draw (win->frame->ui_frame);
    }
  g_slist_free (windows);

  ClutterActor *stage = meta_get_stage_for_display (display);
  if (stage != NULL)
    clutter_actor_queue_redraw (stage);
}

static void
vos_mica_update_theme_flag (void)
{
  g_autofree gchar *theme = NULL;

  if (mica_iface_settings != NULL)
    theme = g_settings_get_string (mica_iface_settings, "gtk-theme");

  mica_enabled = (g_strcmp0 (theme, "Found") == 0);
}

static void
on_theme_changed (GSettings  *settings,
                  const char *key,
                  gpointer    user_data)
{
  (void) settings;
  (void) key;
  (void) user_data;

  vos_mica_update_theme_flag ();
  vos_mica_queue_all_redraws ();
}

static void
on_wallpaper_changed (GSettings  *settings,
                      const char *key,
                      gpointer    user_data)
{
  (void) settings;
  (void) key;
  (void) user_data;

  vos_mica_invalidate_cache ();
  vos_mica_queue_all_redraws ();
}

static void
vos_mica_ensure_init (void)
{
  if (mica_initialized)
    return;

  mica_initialized = TRUE;

  GSettingsSchemaSource *src = g_settings_schema_source_get_default ();
  if (src == NULL)
    return;

  g_autoptr (GSettingsSchema) bg_schema =
    g_settings_schema_source_lookup (src, "org.cdos.desktop.background", TRUE);
  if (bg_schema != NULL)
    {
      mica_bg_settings = g_settings_new_full (bg_schema, NULL, NULL);
      g_signal_connect (mica_bg_settings, "changed::picture-uri",
                        G_CALLBACK (on_wallpaper_changed), NULL);
    }

  g_autoptr (GSettingsSchema) iface_schema =
    g_settings_schema_source_lookup (src, "org.cdos.desktop.interface", TRUE);
  if (iface_schema != NULL)
    {
      mica_iface_settings = g_settings_new_full (iface_schema, NULL, NULL);
      g_signal_connect (mica_iface_settings, "changed::gtk-theme",
                        G_CALLBACK (on_theme_changed), NULL);
    }

  vos_mica_update_theme_flag ();
}

gboolean
vos_mica_is_enabled (void)
{
  vos_mica_ensure_init ();
  return mica_enabled;
}

static void
vos_mica_box_blur_rgba (guchar *src,
                        guchar *tmp,
                        int     w,
                        int     h,
                        int     radius)
{
  int x, y;
  gsize c;
  int div = radius * 2 + 1;

  if (w <= 0 || h <= 0 || radius <= 0)
    return;

  gsize wu = (gsize) w;

  /* Horizontal pass */
  for (y = 0; y < h; y++)
    {
      gsize row = (gsize) y * wu * 4;
      for (c = 0; c < 4; c++)
        {
          int sum = 0;
          for (int k = -radius; k <= radius; k++)
            {
              gsize sx = (gsize) CLAMP (k, 0, w - 1);
              sum += src[row + sx * 4 + c];
            }
          for (x = 0; x < w; x++)
            {
              tmp[row + (gsize) x * 4 + c] = (guchar) (sum / div);
              gsize x_out = (gsize) CLAMP (x - radius, 0, w - 1);
              gsize x_in  = (gsize) CLAMP (x + radius + 1, 0, w - 1);
              sum += src[row + x_in * 4 + c] - src[row + x_out * 4 + c];
            }
        }
    }

  /* Vertical pass */
  for (x = 0; x < w; x++)
    {
      gsize xu = (gsize) x;
      for (c = 0; c < 4; c++)
        {
          int sum = 0;
          for (int k = -radius; k <= radius; k++)
            {
              gsize sy = (gsize) CLAMP (k, 0, h - 1);
              sum += tmp[(sy * wu + xu) * 4 + c];
            }
          for (y = 0; y < h; y++)
            {
              src[((gsize) y * wu + xu) * 4 + c] = (guchar) (sum / div);
              gsize y_out = (gsize) CLAMP (y - radius, 0, h - 1);
              gsize y_in  = (gsize) CLAMP (y + radius + 1, 0, h - 1);
              sum += tmp[(y_in * wu + xu) * 4 + c] - tmp[(y_out * wu + xu) * 4 + c];
            }
        }
    }
}

static gboolean
vos_mica_ensure_buffers (int mon_w,
                         int mon_h)
{
  g_autofree gchar *uri = NULL;
  g_autofree gchar *path = NULL;
  g_autoptr (GdkPixbuf) small_pb = NULL;

  vos_mica_ensure_init ();
  if (!mica_enabled)
    return FALSE;

  if (mon_w <= 0)
    mon_w = 1280;
  if (mon_h <= 0)
    mon_h = 800;

  if (mica_bg_settings != NULL)
    uri = g_settings_get_string (mica_bg_settings, "picture-uri");
  if (uri == NULL || *uri == '\0')
    uri = g_strdup (VOS_MICA_FALLBACK_WALLPAPER);

  if (mica_rgba_buf != NULL &&
      mica_cairo_surface != NULL &&
      mica_cached_mon_w == mon_w &&
      mica_cached_mon_h == mon_h &&
      g_strcmp0 (mica_cached_uri, uri) == 0)
    return TRUE;

  vos_mica_invalidate_cache ();

  if (g_str_has_prefix (uri, "file://"))
    path = g_filename_from_uri (uri, NULL, NULL);
  else
    path = g_strdup (uri);

  if (path == NULL || !g_file_test (path, G_FILE_TEST_IS_REGULAR))
    return FALSE;

  const int bw = VOS_MICA_BLUR_WIDTH;
  const int bh = MAX (64, (int) ((double) bw * mon_h / MAX (1, mon_w)));

  /* Load preserving aspect ratio and center-crop (cover) to monitor aspect */
  g_autoptr (GdkPixbuf) raw_pb =
    gdk_pixbuf_new_from_file_at_scale (path, bw * 2, bh * 2, TRUE, NULL);
  if (raw_pb == NULL)
    return FALSE;

  {
    int rw = gdk_pixbuf_get_width (raw_pb);
    int rh = gdk_pixbuf_get_height (raw_pb);
    if (rw <= 0 || rh <= 0)
      return FALSE;

    double target_aspect = (double) mon_w / MAX (1, mon_h);
    double src_aspect = (double) rw / rh;
    int cx = 0, cy = 0, cw = rw, ch = rh;

    if (src_aspect > target_aspect)
      {
        cw = MAX (1, (int) (rh * target_aspect + 0.5));
        cx = (rw - cw) / 2;
      }
    else if (src_aspect < target_aspect)
      {
        ch = MAX (1, (int) (rw / target_aspect + 0.5));
        cy = (rh - ch) / 2;
      }

    g_autoptr (GdkPixbuf) cropped =
      gdk_pixbuf_new_subpixbuf (raw_pb, cx, cy, cw, ch);
    small_pb = gdk_pixbuf_scale_simple (cropped, bw, bh, GDK_INTERP_BILINEAR);
    if (small_pb == NULL)
      return FALSE;
  }

  if (!gdk_pixbuf_get_has_alpha (small_pb))
    {
      GdkPixbuf *with_alpha = gdk_pixbuf_add_alpha (small_pb, FALSE, 0, 0, 0);
      g_object_unref (small_pb);
      small_pb = with_alpha;
    }

  int w = gdk_pixbuf_get_width (small_pb);
  int h = gdk_pixbuf_get_height (small_pb);
  if (w <= 0 || h <= 0)
    return FALSE;

  int stride = gdk_pixbuf_get_rowstride (small_pb);
  guchar *pixels = gdk_pixbuf_get_pixels (small_pb);
  g_autofree guchar *buf = g_malloc ((gsize) w * h * 4);
  g_autofree guchar *tmp = g_malloc ((gsize) w * h * 4);

  for (int y = 0; y < h; y++)
    memcpy (buf + (gsize) y * w * 4, pixels + (gsize) y * stride, (gsize) w * 4);

  for (int pass = 0; pass < VOS_MICA_BLUR_PASSES; pass++)
    vos_mica_box_blur_rgba (buf, tmp, w, h, VOS_MICA_BLUR_RADIUS);

  /* Pre-bake bright frosted veil (0.65 of rgb(248, 252, 255)) matching Nemo */
  mica_rgba_buf = g_malloc ((gsize) w * h * 4);
  mica_cairo_surface = cairo_image_surface_create (CAIRO_FORMAT_RGB24, w, h);
  guchar *dst_cairo = cairo_image_surface_get_data (mica_cairo_surface);
  int dst_stride = cairo_image_surface_get_stride (mica_cairo_surface);

  for (int y = 0; y < h; y++)
    {
      guint32 *drow = (guint32 *) (dst_cairo + (gsize) y * dst_stride);
      const guchar *srow = buf + (gsize) y * w * 4;
      guchar *rrow = mica_rgba_buf + (gsize) y * w * 4;

      for (int x = 0; x < w; x++)
        {
          guint32 r = (guint32) (srow[x * 4 + 0] * 0.35 + 248.0 * 0.65);
          guint32 g = (guint32) (srow[x * 4 + 1] * 0.35 + 252.0 * 0.65);
          guint32 b = (guint32) (srow[x * 4 + 2] * 0.35 + 255.0 * 0.65);
          drow[x] = (r << 16) | (g << 8) | b;
          rrow[x * 4 + 0] = (guchar) r;
          rrow[x * 4 + 1] = (guchar) g;
          rrow[x * 4 + 2] = (guchar) b;
          rrow[x * 4 + 3] = 255;
        }
    }
  cairo_surface_mark_dirty (mica_cairo_surface);

  mica_cached_uri = g_strdup (uri);
  mica_cached_mon_w = mon_w;
  mica_cached_mon_h = mon_h;
  mica_buf_w = w;
  mica_buf_h = h;

  return TRUE;
}

CoglTexture *
vos_mica_get_cogl_texture (CoglContext *ctx,
                           int          mon_w,
                           int          mon_h)
{
  if (ctx == NULL)
    return NULL;

  if (!vos_mica_ensure_buffers (mon_w, mon_h))
    return NULL;

  if (mica_cogl_texture != NULL && mica_cogl_ctx == ctx)
    return mica_cogl_texture;

  g_clear_pointer (&mica_cogl_texture, cogl_object_unref);
  mica_cogl_ctx = NULL;

  CoglTexture2D *tex =
    cogl_texture_2d_new_from_data (ctx,
                                   mica_buf_w,
                                   mica_buf_h,
                                   COGL_PIXEL_FORMAT_RGBA_8888,
                                   mica_buf_w * 4,
                                   mica_rgba_buf,
                                   NULL);
  if (tex != NULL)
    {
      mica_cogl_texture = COGL_TEXTURE (tex);
      mica_cogl_ctx = ctx;
    }

  return mica_cogl_texture;
}

gboolean
vos_mica_paint_cairo (cairo_t *cr,
                      int      win_x,
                      int      win_y,
                      int      mon_x,
                      int      mon_y,
                      int      mon_w,
                      int      mon_h)
{
  if (cr == NULL)
    return FALSE;

  if (!vos_mica_ensure_buffers (mon_w, mon_h))
    return FALSE;

  if (mica_cairo_surface == NULL || mica_buf_w <= 0 || mica_buf_h <= 0)
    return FALSE;

  cairo_save (cr);
  cairo_translate (cr, -(double) (win_x - mon_x), -(double) (win_y - mon_y));
  cairo_scale (cr,
               (double) MAX (1, mon_w) / (double) mica_buf_w,
               (double) MAX (1, mon_h) / (double) mica_buf_h);
  cairo_set_source_surface (cr, mica_cairo_surface, 0, 0);
  cairo_pattern_set_extend (cairo_get_source (cr), CAIRO_EXTEND_PAD);
  cairo_pattern_set_filter (cairo_get_source (cr), CAIRO_FILTER_BILINEAR);
  cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
  cairo_paint (cr);
  cairo_restore (cr);

  return TRUE;
}

void
vos_mica_set_current_frame_geo (gboolean valid,
                                int      frame_x,
                                int      frame_y,
                                int      mon_x,
                                int      mon_y,
                                int      mon_w,
                                int      mon_h)
{
  mica_cur_frame_valid = valid;
  mica_cur_frame_x = frame_x;
  mica_cur_frame_y = frame_y;
  mica_cur_mon_x = mon_x;
  mica_cur_mon_y = mon_y;
  mica_cur_mon_w = mon_w;
  mica_cur_mon_h = mon_h;
}

gboolean
vos_mica_get_current_frame_geo (int *frame_x,
                                int *frame_y,
                                int *mon_x,
                                int *mon_y,
                                int *mon_w,
                                int *mon_h)
{
  if (!mica_cur_frame_valid)
    return FALSE;

  if (frame_x) *frame_x = mica_cur_frame_x;
  if (frame_y) *frame_y = mica_cur_frame_y;
  if (mon_x)   *mon_x   = mica_cur_mon_x;
  if (mon_y)   *mon_y   = mica_cur_mon_y;
  if (mon_w)   *mon_w   = mica_cur_mon_w;
  if (mon_h)   *mon_h   = mica_cur_mon_h;
  return TRUE;
}
