/*
 * VOS System-Wide Mica ("Gương Meca") Backdrop Engine for Mutter
 *
 * Maintains a single cached blurred wallpaper surface (200xBH, 3-pass box blur
 * radius 7 + 0.65 bright frosted veil) synchronized with
 * org.cdos.desktop.background (picture-uri) and org.cdos.desktop.interface
 * (gtk-theme == "Found").
 *
 * Exposes both a GPU CoglTexture2D for MetaWindowActorX11 compositing (60fps)
 * and a Cairo painter for Mutter SSD titlebar frames.
 */

#ifndef VOS_MICA_H
#define VOS_MICA_H

#include <cairo.h>
#include <cogl/cogl.h>
#include <glib.h>

gboolean       vos_mica_is_enabled             (void);

CoglTexture   *vos_mica_get_cogl_texture       (CoglContext *ctx,
                                                int          mon_w,
                                                int          mon_h);

gboolean       vos_mica_paint_cairo            (cairo_t     *cr,
                                                int          win_x,
                                                int          win_y,
                                                int          mon_x,
                                                int          mon_y,
                                                int          mon_w,
                                                int          mon_h);

void           vos_mica_set_current_frame_geo  (gboolean     valid,
                                                int          frame_x,
                                                int          frame_y,
                                                int          mon_x,
                                                int          mon_y,
                                                int          mon_w,
                                                int          mon_h);

gboolean       vos_mica_get_current_frame_geo  (int         *frame_x,
                                                int         *frame_y,
                                                int         *mon_x,
                                                int         *mon_y,
                                                int         *mon_w,
                                                int         *mon_h);

#endif /* VOS_MICA_H */
