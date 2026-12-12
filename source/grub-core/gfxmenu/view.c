#include <grub/file.h>
#include <grub/env.h>
/* view.c - Graphical menu interface MVC view. */
/*
 *  GRUB  --  GRand Unified Bootloader
 *  Copyright (C) 2008  Free Software Foundation, Inc.
 *
 *  GRUB is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  GRUB is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GRUB.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <grub/types.h>
#include <grub/file.h>
#include <grub/misc.h>
#include <grub/mm.h>
#include <grub/err.h>
#include <grub/dl.h>
#include <grub/normal.h>
#include <grub/video.h>
#include <grub/gfxterm.h>
#include <grub/bitmap.h>
#include <grub/bitmap_scale.h>
#include <grub/term.h>
#include <grub/gfxwidgets.h>
#include <grub/time.h>
#include <grub/menu.h>
#include <grub/menu_viewer.h>
#include <grub/gfxmenu_view.h>
#include <grub/gui_string_util.h>
#include <grub/icon_manager.h>
#include <grub/i18n.h>

static void
init_terminal (grub_gfxmenu_view_t view);
static void
init_background (grub_gfxmenu_view_t view);
static grub_gfxmenu_view_t term_view;
void grub_gfxmenu_animation_reset (void *data);
void grub_gfxmenu_animation_tick (void *data);


#include "shitpsec_gif.h"

struct shitpsec_entry
{
  unsigned effect;
  unsigned duration;
  unsigned amplitude;
  unsigned loop;
  char movement[2048];
  char name[256];
  char image[512];
  unsigned frames;
  unsigned delay;
  int sequence;
  int enabled;
};

static int
sp_space (char c)
{
  return c == ' ' || c == '\t' || c == '\r';
}

static char *
sp_trim (char *s)
{
  char *e;

  while (sp_space (*s))
    s++;

  e = s + grub_strlen (s);

  while (e > s && sp_space (e[-1]))
    *--e = 0;

  if (*s == '"' && e > s + 1 && e[-1] == '"')
    {
      e[-1] = 0;
      s++;
    }

  return s;
}

static void
sp_copy (char *dst, const char *src, unsigned capacity)
{
  unsigned n = grub_strlen (src);

  if (n >= capacity)
    {
      dst[0] = 0;
      return;
    }

  grub_memcpy (dst, src, n + 1);
}

static unsigned
sp_number (const char *s, unsigned fallback,
           unsigned minimum, unsigned maximum)
{
  unsigned n = 0;

  if (!*s)
    return fallback;

  while (*s)
    {
      if (*s < '0' || *s > '9')
        return fallback;

      n = n * 10 + (*s++ - '0');

      if (n > maximum)
        return fallback;
    }

  return n >= minimum ? n : fallback;
}

static void
sp_init (struct shitpsec_entry *e)
{
  grub_memset (e, 0, sizeof (*e));
  e->frames = 1;
  e->delay = 33;
  e->enabled = 1;
  e->duration = 800;
  e->amplitude = 40;
  e->loop = 1;
}


static void
sp_motion_space (const char **p)
{
  while (**p == ' ' || **p == '\t')
    (*p)++;
}

static int
sp_motion_uint (const char **p, unsigned *n)
{
  *n = 0;

  if (**p < '0' || **p > '9')
    return 0;

  while (**p >= '0' && **p <= '9')
    {
      *n = *n * 10 + (**p - '0');
      (*p)++;

      if (*n > 10000)
        return 0;
    }

  return 1;
}

static int
sp_motion_parse (grub_gfxmenu_view_t view,
                 const char *p)
{
  unsigned count = 0;
  unsigned total = 0;

  while (*p)
    {
      unsigned x, y, hold = 43;

      sp_motion_space (&p);

      if (count >= 64 || *p++ != 'x')
        return 0;

      if (!sp_motion_uint (&p, &x))
        return 0;

      sp_motion_space (&p);

      if (*p++ != 'y')
        return 0;

      if (!sp_motion_uint (&p, &y))
        return 0;

      sp_motion_space (&p);

      if (*p >= '0' && *p <= '9')
        {
          if (!sp_motion_uint (&p, &hold))
            return 0;

          if (*p != 'm' || p[1] != 's')
            return 0;

          p += 2;

          if (!hold)
            return 0;
        }
      else if (*p)
        return 0;

      view->motion_x[count] = x;
      view->motion_y[count] = y;
      view->motion_hold[count] = hold;

      total += hold;
      count++;

      sp_motion_space (&p);

      if (!*p)
        break;

      if (*p++ != '>')
        return 0;

      sp_motion_space (&p);

      if (!*p)
        return 0;
    }

  view->motion_count = count;
  view->motion_total = total;

  return count != 0;
}

static int
sp_match (grub_gfxmenu_view_t view,
          struct shitpsec_entry *e,
          const char *title)
{
  unsigned n = grub_strlen (e->name);

  if (!n || !e->image[0] || !e->enabled)
    return 0;

  /* Reject absolute paths and directory traversal. */
  if (e->image[0] == '/' ||
      grub_strstr (e->image, "..") ||
      grub_strchr (e->image, '(') ||
      grub_strchr (e->image, ')') ||
      grub_strchr (e->image, '\\'))
    return 0;


  if (grub_strncmp (title, e->name, n))
    return 0;

  if (title[n] && title[n] != ' ' && title[n] != '(')
    return 0;

  sp_copy (view->animation_image, e->image,
           sizeof (view->animation_image));

  view->animation_count = e->sequence ? e->frames : 1;
  view->animation_delay = e->delay;
  view->animation_static = !e->sequence;

  view->motion_type = e->effect;
  view->motion_duration = e->duration;
  view->motion_amplitude = e->amplitude;
  view->motion_loop = e->loop;
  view->motion_count = 0;
  view->motion_total = 0;
  view->motion_last = 0;

  if (view->motion_type == 5 &&
      !sp_motion_parse (view, e->movement))
    view->motion_type = 0;

  return 1;
}

static void
sp_config (grub_gfxmenu_view_t view, const char *title)
{
  const char *prefix = grub_env_get ("prefix");
  grub_file_t file;
  char *path, *buf, *p;
  grub_off_t size;
  struct shitpsec_entry entry;
  int active = 0;

  if (!prefix)
    return;

  path = grub_xasprintf ("%s/config.p", prefix);

  if (!path)
    goto done;

  file = grub_file_open (path, GRUB_FILE_TYPE_CONFIG);
  grub_free (path);

  if (!file)
    goto done;

  size = grub_file_size (file);

  if (!size || size > 32768)
    {
      grub_file_close (file);
      goto done;
    }

  buf = grub_malloc ((grub_size_t) size + 1);

  if (!buf)
    {
      grub_file_close (file);
      goto done;
    }

  if (grub_file_read (file, buf, size) != (grub_ssize_t) size)
    {
      grub_file_close (file);
      grub_free (buf);
      goto done;
    }

  grub_file_close (file);
  buf[size] = 0;
  p = buf;

  sp_init (&entry);

  while (*p)
    {
      char *line = p;
      char *eq;

      while (*p && *p != '\n')
        p++;

      if (*p)
        *p++ = 0;

      line = sp_trim (line);

      if (!*line || *line == '#' || *line == ';')
        continue;

      if (*line == '[')
        {
          if (active && sp_match (view, &entry, title))
            goto finish;

          sp_init (&entry);
          active = !grub_strcmp (line, "[distro]");
          continue;
        }

      if (!active)
        continue;

      eq = grub_strchr (line, '=');

      if (!eq)
        continue;

      *eq++ = 0;
      line = sp_trim (line);
      eq = sp_trim (eq);

      if (!grub_strcmp (line, "name"))
        sp_copy (entry.name, eq, sizeof (entry.name));
      else if (!grub_strcmp (line, "image"))
        sp_copy (entry.image, eq, sizeof (entry.image));
      else if (!grub_strcmp (line, "animation"))
        entry.sequence = !grub_strcmp (eq, "sequence");
      else if (!grub_strcmp (line, "effect"))
        {
          if (!grub_strcmp (eq, "bounce"))
            entry.effect = 1;
          else if (!grub_strcmp (eq, "slide"))
            entry.effect = 2;
          else if (!grub_strcmp (eq, "shake"))
            entry.effect = 3;
          else if (!grub_strcmp (eq, "float"))
            entry.effect = 4;
          else if (!grub_strcmp (eq, "custom"))
            entry.effect = 5;
          else
            entry.effect = 0;
        }
      else if (!grub_strcmp (line, "movement"))
        sp_copy (entry.movement, eq,
                 sizeof (entry.movement));
      else if (!grub_strcmp (line, "duration"))
        entry.duration = sp_number (eq, 800, 100, 10000);
      else if (!grub_strcmp (line, "amplitude"))
        entry.amplitude = sp_number (eq, 40, 0, 200);
      else if (!grub_strcmp (line, "effect_loop"))
        entry.loop = grub_strcmp (eq, "false") &&
                     grub_strcmp (eq, "0");
      else if (!grub_strcmp (line, "frames"))
        entry.frames = sp_number (eq, 1, 1, 120);
      else if (!grub_strcmp (line, "delay"))
        entry.delay = sp_number (eq, 33, 16, 5000);
      else if (!grub_strcmp (line, "enabled"))
        entry.enabled = grub_strcmp (eq, "false") &&
                        grub_strcmp (eq, "0");
    }

  if (active)
    sp_match (view, &entry, title);

finish:
  grub_free (buf);
done:
  grub_errno = GRUB_ERR_NONE;
}

void
grub_gfxmenu_animation_reset (void *data)
{
  grub_gfxmenu_view_t view = data;
  grub_menu_entry_t entry =
    grub_menu_get_entry (view->menu, view->selected);

  sg_free (view->animation_gif);
  view->animation_gif = 0;

  if (view->animation_bitmap)
    grub_video_bitmap_destroy (view->animation_bitmap);

  view->animation_bitmap = 0;
  view->animation_frame = -1;
  view->animation_count = 0;
  view->animation_delay = 33;
  view->animation_image[0] = 0;
  view->animation_static = 0;
  view->motion_type = 0;
  view->motion_count = 0;
  view->motion_total = 0;
  view->motion_last = 0;
  view->animation_start = grub_get_time_ms ();

  if (!entry || view->nested)
    return;

  sp_config (view, entry->title);

  if (view->animation_count)
    {
      unsigned n = grub_strlen (view->animation_image);

      if (n >= 4 &&
          !grub_strcmp (view->animation_image + n - 4, ".gif"))
        {
          const char *prefix = grub_env_get ("prefix");
          char *path = prefix ?
            grub_xasprintf ("%s/assets/%s", prefix,
                            view->animation_image) : 0;

          view->animation_gif = path ? sg_load (path) : 0;
          grub_free (path);

          if (!view->animation_gif)
            view->animation_count = 0;

          grub_errno = GRUB_ERR_NONE;
        }
    }
}






static void
sp_motion_repaint (grub_gfxmenu_view_t view)
{
  grub_uint64_t now = grub_get_time_ms ();

  if (!view->motion_type ||
      !view->animation_bitmap ||
      now - view->motion_last < 43)
    return;

  view->motion_last = now;

  grub_video_set_area_status (GRUB_VIDEO_AREA_DISABLED);
  grub_gfxmenu_view_redraw (view, &view->screen);
  grub_video_swap_buffers ();

  if (view->double_repaint)
    grub_gfxmenu_view_redraw (view, &view->screen);
}

static void
sp_motion_draw (grub_gfxmenu_view_t view)
{
  struct grub_video_mode_info mode;
  unsigned w, h;
  unsigned t, p, d, a, i;
  int x, y;
  grub_uint64_t elapsed;

  if (!view->animation_bitmap)
    return;

  grub_video_bitmap_get_mode_info (
    view->animation_bitmap, &mode);

  w = mode.width < 180 ? mode.width : 180;
  h = mode.height < 180 ? mode.height : 180;

  if (w > view->screen.width ||
      h > view->screen.height)
    return;

  x = ((int)view->screen.width * 30 / 100 - w) / 2;
  y = ((int)view->screen.height - h) / 2;

  elapsed = grub_get_time_ms () - view->animation_start;

  d = view->motion_duration ?
      view->motion_duration : 800;

  a = view->motion_amplitude;

  t = (!view->motion_loop && elapsed >= d) ?
      d : elapsed % d;

  p = t * 1000 / d;

  switch (view->motion_type)
    {
      case 1: /* Bounce */
        y -= 4U * a * p * (1000U - p) / 1000000U;
        break;

      case 2: /* Slide */
        x -= a * (1000U - p) / 1000U;
        break;

      case 3: /* Shake */
        x += (int)(a *
             (p < 500 ? p : 1000 - p) / 250)
             - (int)a;
        break;

      case 4: /* Float */
        y += (int)(a *
             (p < 500 ? p : 1000 - p) / 250)
             - (int)a;
        break;

      case 5: /* Custom absolute pixel positions */
        if (!view->motion_count || !view->motion_total)
          break;

        if (!view->motion_loop &&
            elapsed >= view->motion_total)
          i = view->motion_count - 1;
        else
          {
            t = elapsed % view->motion_total;

            for (i = 0; i + 1 < view->motion_count; i++)
              {
                if (t < view->motion_hold[i])
                  break;

                t -= view->motion_hold[i];
              }
          }

        x = view->motion_x[i];
        y = view->motion_y[i];
        break;
    }

  /* Keep the bitmap inside the screen. */
  if (x < 0) x = 0;
  if (y < 0) y = 0;

  if ((unsigned)x > view->screen.width - w)
    x = view->screen.width - w;

  if ((unsigned)y > view->screen.height - h)
    y = view->screen.height - h;

  grub_video_blit_bitmap (
    view->animation_bitmap,
    GRUB_VIDEO_BLIT_BLEND,
    x, y, 0, 0, w, h);
}

void
grub_gfxmenu_animation_tick (void *data)
{
  grub_gfxmenu_view_t view = data;
  struct grub_video_bitmap *bitmap = 0;
  char *dir, *path;
  unsigned frame;
  if (!view->animation_count) return;

  if (view->animation_gif)
    {
      sp_gif *g = view->animation_gif;
      unsigned t;

      if (view->animation_frame < 0)
        view->animation_start = grub_get_time_ms ();

      t = (grub_get_time_ms () - view->animation_start)
          % g->duration;

      for (frame = 0; frame + 1 < g->count; frame++)
        {
          if (t < g->delay[frame])
            break;
          t -= g->delay[frame];
        }

      if ((int) frame == view->animation_frame)
        {
          sp_motion_repaint (view);
          return;
        }

      if (!view->animation_bitmap)
        {
          if (grub_video_bitmap_create (
                &view->animation_bitmap,
                SP_GIF_SIDE, SP_GIF_SIDE,
                GRUB_VIDEO_BLIT_FORMAT_RGBA_8888))
            {
              view->animation_count = 0;
              grub_errno = GRUB_ERR_NONE;
              return;
            }
        }

      grub_memcpy (
        grub_video_bitmap_get_data (view->animation_bitmap),
        g->frame[frame], SP_GIF_BYTES);

      view->animation_frame = frame;

      grub_video_set_area_status (GRUB_VIDEO_AREA_DISABLED);
      grub_gfxmenu_view_redraw (view, &view->screen);
      grub_video_swap_buffers ();

      if (view->double_repaint)
        grub_gfxmenu_view_redraw (view, &view->screen);

      return;
    }


  if (view->animation_frame < 0)
    view->animation_start = grub_get_time_ms ();

  frame = (unsigned)
    ((grub_get_time_ms () - view->animation_start)
     / view->animation_delay);

  if (frame >= (unsigned) view->animation_count)
    frame = view->animation_count - 1;
  if ((int) frame == view->animation_frame)
        {
          sp_motion_repaint (view);
          return;
        }
  dir = (char *) grub_env_get ("prefix");

  if (!dir)
    return;

  if (view->animation_static)
    path = grub_xasprintf ("%s/assets/%s",
                          dir, view->animation_image);
  else
    path = grub_xasprintf ("%s/assets/%s/%02u.png",
                          dir, view->animation_image, frame);

  if (!path) { grub_errno = GRUB_ERR_NONE; return; }
  if (grub_video_bitmap_load (&bitmap, path) != GRUB_ERR_NONE)
    {
      grub_free (path);
      view->animation_count = 0;
      grub_errno = GRUB_ERR_NONE;
      return;
    }
  grub_free (path);
  if (view->animation_bitmap) grub_video_bitmap_destroy (view->animation_bitmap);
  view->animation_bitmap = bitmap;
  view->animation_frame = frame;
  grub_video_set_area_status (GRUB_VIDEO_AREA_DISABLED);
  grub_gfxmenu_view_redraw (view, &view->screen);
  grub_video_swap_buffers ();
  if (view->double_repaint)
    grub_gfxmenu_view_redraw (view, &view->screen);
}


/* Create a new view object, loading the theme specified by THEME_PATH and
   associating MODEL with the view.  */
grub_gfxmenu_view_t
grub_gfxmenu_view_new (const char *theme_path,
		       int width, int height)
{
  grub_gfxmenu_view_t view;
  grub_font_t default_font;
  grub_video_rgba_color_t default_fg_color;
  grub_video_rgba_color_t default_bg_color;

  view = grub_zalloc (sizeof (*view));
  if (! view)
    return 0;

  while (grub_gfxmenu_timeout_notifications)
    {
      struct grub_gfxmenu_timeout_notify *p;
      p = grub_gfxmenu_timeout_notifications;
      grub_gfxmenu_timeout_notifications = grub_gfxmenu_timeout_notifications->next;
      grub_free (p);
    }

  view->screen.x = 0;
  view->screen.y = 0;
  view->screen.width = width;
  view->screen.height = height;

  view->need_to_check_sanity = 1;
  view->terminal_border = 3;
  view->terminal_rect.width = view->screen.width * 7 / 10;
  view->terminal_rect.height = view->screen.height * 7 / 10;
  view->terminal_rect.x = view->screen.x + (view->screen.width
                                            - view->terminal_rect.width) / 2;
  view->terminal_rect.y = view->screen.y + (view->screen.height
                                            - view->terminal_rect.height) / 2;

  default_font = grub_font_get ("Unknown Regular 16");
  default_fg_color = grub_video_rgba_color_rgb (0, 0, 0);
  default_bg_color = grub_video_rgba_color_rgb (255, 255, 255);

  view->canvas = 0;

  view->title_font = default_font;
  view->message_font = default_font;
  view->terminal_font_name = grub_strdup ("Fixed 10");
  view->title_color = default_fg_color;
  view->message_color = default_bg_color;
  view->message_bg_color = default_fg_color;
  view->raw_desktop_image = 0;
  view->scaled_desktop_image = 0;
  view->desktop_image_scale_method = GRUB_VIDEO_BITMAP_SELECTION_METHOD_STRETCH;
  view->desktop_image_h_align = GRUB_VIDEO_BITMAP_H_ALIGN_CENTER;
  view->desktop_image_v_align = GRUB_VIDEO_BITMAP_V_ALIGN_CENTER;
  view->desktop_color = default_bg_color;
  view->terminal_box = grub_gfxmenu_create_box (0, 0);
  view->title_text = grub_strdup (_("GRUB Boot Menu"));
  view->progress_message_text = 0;
  view->theme_path = 0;

  /* Set the timeout bar's frame.  */
  view->progress_message_frame.width = view->screen.width * 4 / 5;
  view->progress_message_frame.height = 50;
  view->progress_message_frame.x = view->screen.x
    + (view->screen.width - view->progress_message_frame.width) / 2;
  view->progress_message_frame.y = view->screen.y
    + view->screen.height - 90 - 20 - view->progress_message_frame.height;

  if (grub_gfxmenu_view_load_theme (view, theme_path) != 0)
    {
      grub_gfxmenu_view_destroy (view);
      return 0;
    }

  return view;
}

/* Destroy the view object.  All used memory is freed.  */
void
grub_gfxmenu_view_destroy (grub_gfxmenu_view_t view)
{
  if (!view)
    return;
  while (grub_gfxmenu_timeout_notifications)
    {
      struct grub_gfxmenu_timeout_notify *p;
      p = grub_gfxmenu_timeout_notifications;
      grub_gfxmenu_timeout_notifications = grub_gfxmenu_timeout_notifications->next;
      grub_free (p);
    }
  grub_video_bitmap_destroy (view->raw_desktop_image);
  grub_video_bitmap_destroy (view->scaled_desktop_image);
  if (view->terminal_box)
    view->terminal_box->destroy (view->terminal_box);
  grub_free (view->terminal_font_name);
  grub_free (view->title_text);
  grub_free (view->progress_message_text);
  grub_free (view->theme_path);
  if (view->canvas)
    view->canvas->component.ops->destroy (view->canvas);
  grub_free (view);
}

static void
redraw_background (grub_gfxmenu_view_t view,
		   const grub_video_rect_t *bounds)
{
  if (view->scaled_desktop_image)
    {
      struct grub_video_bitmap *img = view->scaled_desktop_image;
      grub_video_blit_bitmap (img, GRUB_VIDEO_BLIT_REPLACE,
                              bounds->x, bounds->y,
			      bounds->x - view->screen.x,
			      bounds->y - view->screen.y,
			      bounds->width, bounds->height);
    }
  else
    {
      grub_video_fill_rect (grub_video_map_rgba_color (view->desktop_color),
                            bounds->x, bounds->y,
                            bounds->width, bounds->height);
    }
}

static void
draw_title (grub_gfxmenu_view_t view)
{
  if (! view->title_text)
    return;

  /* Center the title. */
  int title_width = grub_font_get_string_width (view->title_font,
                                                view->title_text);
  int x = (view->screen.width - title_width) / 2;
  int y = 40 + grub_font_get_ascent (view->title_font);
  grub_font_draw_string (view->title_text,
                         view->title_font,
                         grub_video_map_rgba_color (view->title_color),
                         x, y);
}

struct progress_value_data
{
  int visible;
  int start;
  int end;
  int value;
};

struct grub_gfxmenu_timeout_notify *grub_gfxmenu_timeout_notifications;

static void
update_timeouts (int visible, int start, int value, int end)
{
  struct grub_gfxmenu_timeout_notify *cur;

  for (cur = grub_gfxmenu_timeout_notifications; cur; cur = cur->next)
    cur->set_state (cur->self, visible, start, value, end);
}

static void
redraw_timeouts (struct grub_gfxmenu_view *view)
{
  struct grub_gfxmenu_timeout_notify *cur;

  for (cur = grub_gfxmenu_timeout_notifications; cur; cur = cur->next)
    {
      grub_video_rect_t bounds;
      cur->self->ops->get_bounds (cur->self, &bounds);
      grub_video_set_area_status (GRUB_VIDEO_AREA_ENABLED);
      grub_gfxmenu_view_redraw (view, &bounds);
    }
}

void
grub_gfxmenu_print_timeout (int timeout, void *data)
{
  struct grub_gfxmenu_view *view = data;

  if (view->first_timeout == -1)
    view->first_timeout = timeout;

  update_timeouts (1, -view->first_timeout, -timeout, 0);
  redraw_timeouts (view);
  grub_video_swap_buffers ();
  if (view->double_repaint)
    redraw_timeouts (view);
}

void
grub_gfxmenu_clear_timeout (void *data)
{
  struct grub_gfxmenu_view *view = data;

  update_timeouts (0, 1, 0, 0);
  redraw_timeouts (view);
  grub_video_swap_buffers ();
  if (view->double_repaint)
    redraw_timeouts (view);
}

static void
update_menu_visit (grub_gui_component_t component,
                   void *userdata)
{
  grub_gfxmenu_view_t view;
  view = userdata;
  if (component->ops->is_instance (component, "list"))
    {
      grub_gui_list_t list = (grub_gui_list_t) component;
      list->ops->set_view_info (list, view);
    }
}

/* Update any boot menu components with the current menu model and
   theme path.  */
static void
update_menu_components (grub_gfxmenu_view_t view)
{
  grub_gui_iterate_recursively ((grub_gui_component_t) view->canvas,
                                update_menu_visit, view);
}

static void
refresh_menu_visit (grub_gui_component_t component,
              void *userdata)
{
  grub_gfxmenu_view_t view;
  view = userdata;
  if (component->ops->is_instance (component, "list"))
    {
      grub_gui_list_t list = (grub_gui_list_t) component;
      list->ops->refresh_list (list, view);
    }
}

/* Refresh list information (useful for submenus) */
static void
refresh_menu_components (grub_gfxmenu_view_t view)
{
  grub_gui_iterate_recursively ((grub_gui_component_t) view->canvas,
                                refresh_menu_visit, view);
}

static void
draw_message (grub_gfxmenu_view_t view)
{
  char *text = view->progress_message_text;
  grub_video_rect_t f = view->progress_message_frame;
  if (! text)
    return;

  grub_font_t font = view->message_font;
  grub_video_color_t color = grub_video_map_rgba_color (view->message_color);

  /* Border.  */
  grub_video_fill_rect (color,
                        f.x-1, f.y-1, f.width+2, f.height+2);
  /* Fill.  */
  grub_video_fill_rect (grub_video_map_rgba_color (view->message_bg_color),
                        f.x, f.y, f.width, f.height);

  /* Center the text. */
  int text_width = grub_font_get_string_width (font, text);
  int x = f.x + (f.width - text_width) / 2;
  int y = (f.y + (f.height - grub_font_get_descent (font)) / 2
           + grub_font_get_ascent (font) / 2);
  grub_font_draw_string (text, font, color, x, y);
}

void
grub_gfxmenu_view_redraw (grub_gfxmenu_view_t view,
			  const grub_video_rect_t *region)
{
  if (grub_video_have_common_points (&view->terminal_rect, region))
    grub_gfxterm_schedule_repaint ();

  grub_video_set_active_render_target (GRUB_VIDEO_RENDER_TARGET_DISPLAY);
  grub_video_area_status_t area_status;
  grub_video_get_area_status (&area_status);
  if (area_status == GRUB_VIDEO_AREA_ENABLED)
    grub_video_set_region (region->x, region->y,
                           region->width, region->height);

  redraw_background (view, region);
  if (view->canvas)
    view->canvas->component.ops->paint (view->canvas, region);
  draw_title (view);
  if (view->animation_bitmap && view->screen.width >= 640 && view->screen.height >= 360)
    sp_motion_draw (view);
  if (grub_video_have_common_points (&view->progress_message_frame, region))
    draw_message (view);

  if (area_status == GRUB_VIDEO_AREA_ENABLED)
    grub_video_set_area_status (GRUB_VIDEO_AREA_ENABLED);
}

void
grub_gfxmenu_view_draw (grub_gfxmenu_view_t view)
{
  init_terminal (view);

  init_background (view);

  /* Clear the screen; there may be garbage left over in video memory. */
  grub_video_fill_rect (grub_video_map_rgb (0, 0, 0),
                        view->screen.x, view->screen.y,
                        view->screen.width, view->screen.height);
  grub_video_swap_buffers ();
  if (view->double_repaint)
    grub_video_fill_rect (grub_video_map_rgb (0, 0, 0),
			  view->screen.x, view->screen.y,
			  view->screen.width, view->screen.height);

  refresh_menu_components (view);
  update_menu_components (view);

  grub_video_set_area_status (GRUB_VIDEO_AREA_DISABLED);
  grub_gfxmenu_view_redraw (view, &view->screen);
  grub_video_swap_buffers ();
  if (view->double_repaint)
    {
      grub_video_set_area_status (GRUB_VIDEO_AREA_DISABLED);
      grub_gfxmenu_view_redraw (view, &view->screen);
    }

}

static void
redraw_menu_visit (grub_gui_component_t component,
                   void *userdata)
{
  grub_gfxmenu_view_t view;
  view = userdata;
  if (component->ops->is_instance (component, "list"))
    {
      grub_video_rect_t bounds;

      component->ops->get_bounds (component, &bounds);
      grub_video_set_area_status (GRUB_VIDEO_AREA_ENABLED);
      grub_gfxmenu_view_redraw (view, &bounds);
    }
}

void
grub_gfxmenu_redraw_menu (grub_gfxmenu_view_t view)
{
  update_menu_components (view);

  grub_gui_iterate_recursively ((grub_gui_component_t) view->canvas,
                                redraw_menu_visit, view);
  grub_video_swap_buffers ();
  if (view->double_repaint)
    {
      grub_gui_iterate_recursively ((grub_gui_component_t) view->canvas,
				    redraw_menu_visit, view);
    }
}

void
grub_gfxmenu_set_chosen_entry (int entry, void *data)
{
  grub_gfxmenu_view_t view = data;

  if (view->selected != entry)
    {
      view->selected = entry;
      grub_gfxmenu_animation_reset (view);
      grub_video_set_area_status (GRUB_VIDEO_AREA_DISABLED);
      grub_gfxmenu_view_redraw (view, &view->screen);
      grub_video_swap_buffers ();
      if (view->double_repaint)
        grub_gfxmenu_view_redraw (view, &view->screen);
    }
  grub_gfxmenu_redraw_menu (view);
}

static void
grub_gfxmenu_draw_terminal_box (void)
{
  grub_gfxmenu_box_t term_box;

  term_box = term_view->terminal_box;
  if (!term_box)
    return;

  grub_video_set_area_status (GRUB_VIDEO_AREA_DISABLED);

  term_box->set_content_size (term_box, term_view->terminal_rect.width,
			      term_view->terminal_rect.height);

  term_box->draw (term_box,
		  term_view->terminal_rect.x - term_box->get_left_pad (term_box),
		  term_view->terminal_rect.y - term_box->get_top_pad (term_box));
}

static void
get_min_terminal (grub_font_t terminal_font,
                  unsigned int border_width,
                  unsigned int *min_terminal_width,
                  unsigned int *min_terminal_height)
{
  struct grub_font_glyph *glyph;
  glyph = grub_font_get_glyph (terminal_font, 'M');
  *min_terminal_width = (glyph? glyph->device_width : 8) * 80
                        + 2 * border_width;
  *min_terminal_height = grub_font_get_max_char_height (terminal_font) * 24
                         + 2 * border_width;
}

static void
terminal_sanity_check (grub_gfxmenu_view_t view)
{
  if (!view->need_to_check_sanity)
    return;

  /* terminal_font was checked before in the init_terminal function. */
  grub_font_t terminal_font = grub_font_get (view->terminal_font_name);

  /* Non-negative numbers below. */
  int scr_x = view->screen.x;
  int scr_y = view->screen.y;
  int scr_width = view->screen.width;
  int scr_height = view->screen.height;
  int term_x = view->terminal_rect.x;
  int term_y = view->terminal_rect.y;
  int term_width = view->terminal_rect.width;
  int term_height = view->terminal_rect.height;

  /* Check that border_width isn't too big. */
  unsigned int border_width = view->terminal_border;
  unsigned int min_terminal_width;
  unsigned int min_terminal_height;
  get_min_terminal (terminal_font, border_width,
                    &min_terminal_width, &min_terminal_height);
  if (border_width > 3 && ((int) min_terminal_width >= scr_width
                           || (int) min_terminal_height >= scr_height))
    {
      border_width = 3;
      get_min_terminal (terminal_font, border_width,
                        &min_terminal_width, &min_terminal_height);
    }

  /* Sanity checks. */
  if (term_width > scr_width)
    term_width = scr_width;
  if (term_height > scr_height)
    term_height = scr_height;

  if (scr_width <= (int) min_terminal_width
      || scr_height <= (int) min_terminal_height)
    {
      /* The screen resulution is too low. Use all space, except a small border
         to show the user, that it is a window. Then center the window. */
      term_width = scr_width - 6 * border_width;
      term_height = scr_height - 6 * border_width;
      term_x = scr_x + (scr_width - term_width) / 2;
      term_y = scr_y + (scr_height - term_height) / 2;
    }
  else if (term_width < (int) min_terminal_width
           || term_height < (int) min_terminal_height)
    {
      /* The screen resolution is big enough. Make sure, that terminal screen
         dimensions aren't less than minimal values. Then center the window. */
      term_width = (int) min_terminal_width;
      term_height = (int) min_terminal_height;
      term_x = scr_x + (scr_width - term_width) / 2;
      term_y = scr_y + (scr_height - term_height) / 2;
    }

  /* At this point w and h are satisfying. */
  if (term_x + term_width > scr_width)
    term_x = scr_width - term_width;
  if (term_y + term_height > scr_height)
    term_y = scr_height - term_height;

  /* Write down corrected data. */
  view->terminal_rect.x = (unsigned int) term_x;
  view->terminal_rect.y = (unsigned int) term_y;
  view->terminal_rect.width = (unsigned int) term_width;
  view->terminal_rect.height = (unsigned int) term_height;
  view->terminal_border = border_width;

  view->need_to_check_sanity = 0;
}

static void
init_terminal (grub_gfxmenu_view_t view)
{
  grub_font_t terminal_font;

  terminal_font = grub_font_get (view->terminal_font_name);
  if (!terminal_font)
    {
      grub_error (GRUB_ERR_BAD_FONT, "no font loaded");
      return;
    }

  /* Check that terminal window size and position are sane. */
  terminal_sanity_check (view);

  term_view = view;

  /* Note: currently there is no API for changing the gfxterm font
     on the fly, so whatever font the initially loaded theme specifies
     will be permanent.  */
  grub_gfxterm_set_window (GRUB_VIDEO_RENDER_TARGET_DISPLAY,
                           view->terminal_rect.x,
                           view->terminal_rect.y,
                           view->terminal_rect.width,
                           view->terminal_rect.height,
                           view->double_repaint,
                           terminal_font,
                           view->terminal_border);
  grub_gfxterm_decorator_hook = grub_gfxmenu_draw_terminal_box;
}

static void
init_background (grub_gfxmenu_view_t view)
{
  if (view->scaled_desktop_image)
    return;

  struct grub_video_bitmap *scaled_bitmap;
  if (view->desktop_image_scale_method ==
      GRUB_VIDEO_BITMAP_SELECTION_METHOD_STRETCH)
    grub_video_bitmap_create_scaled (&scaled_bitmap,
                                     view->screen.width,
                                     view->screen.height,
                                     view->raw_desktop_image,
                                     GRUB_VIDEO_BITMAP_SCALE_METHOD_BEST);
  else
    grub_video_bitmap_scale_proportional (&scaled_bitmap,
                                          view->screen.width,
                                          view->screen.height,
                                          view->raw_desktop_image,
                                          GRUB_VIDEO_BITMAP_SCALE_METHOD_BEST,
                                          view->desktop_image_scale_method,
                                          view->desktop_image_v_align,
                                          view->desktop_image_h_align);
  if (! scaled_bitmap)
    return;
  view->scaled_desktop_image = scaled_bitmap;

}

/* FIXME: previously notifications were displayed in special case.
   Is it necessary?
 */
#if 0
/* Sets MESSAGE as the progress message for the view.
   MESSAGE can be 0, in which case no message is displayed.  */
static void
set_progress_message (grub_gfxmenu_view_t view, const char *message)
{
  grub_free (view->progress_message_text);
  if (message)
    view->progress_message_text = grub_strdup (message);
  else
    view->progress_message_text = 0;
}

static void
notify_booting (grub_menu_entry_t entry, void *userdata)
{
  grub_gfxmenu_view_t view = (grub_gfxmenu_view_t) userdata;

  char *s = grub_malloc (100 + grub_strlen (entry->title));
  if (!s)
    return;

  grub_sprintf (s, "Booting '%s'", entry->title);
  set_progress_message (view, s);
  grub_free (s);
  grub_gfxmenu_view_redraw (view, &view->progress_message_frame);
  grub_video_swap_buffers ();
  if (view->double_repaint)
    grub_gfxmenu_view_redraw (view, &view->progress_message_frame);
}

static void
notify_fallback (grub_menu_entry_t entry, void *userdata)
{
  grub_gfxmenu_view_t view = (grub_gfxmenu_view_t) userdata;

  char *s = grub_malloc (100 + grub_strlen (entry->title));
  if (!s)
    return;

  grub_sprintf (s, "Falling back to '%s'", entry->title);
  set_progress_message (view, s);
  grub_free (s);
  grub_gfxmenu_view_redraw (view, &view->progress_message_frame);
  grub_video_swap_buffers ();
  if (view->double_repaint)
    grub_gfxmenu_view_redraw (view, &view->progress_message_frame);
}

static void
notify_execution_failure (void *userdata __attribute__ ((unused)))
{
}


static struct grub_menu_execute_callback execute_callback =
{
  .notify_booting = notify_booting,
  .notify_fallback = notify_fallback,
  .notify_failure = notify_execution_failure
};

#endif
