/* giza - a scientific plotting library built on cairo
 *
 * The viewport with clipping on and off. Setting it leaves nothing in the
 * current path: with clipping off its outline would be drawn with the next
 * line, and would be added to the region of the next viewport to clip.
 *
 * When the size of the paper or of a cairo device changes, the viewport is the same
 * part of the new size, for the lines and for where they are clipped, without another
 * call that sets it.
 */
#include "check.h"

#include <giza.h>
#include <cairo/cairo.h>

#define SIZE 200

/* The columns and rows of the surface that are not white */
typedef struct
{
  int x1, y1, x2, y2;
} box_t;

static box_t
ink_box (cairo_surface_t *surface)
{
  box_t box = { SIZE, SIZE, -1, -1 };
  const unsigned char *data;
  int stride, x, y;

  cairo_surface_flush (surface);
  data = cairo_image_surface_get_data (surface);
  stride = cairo_image_surface_get_stride (surface);
  for (y = 0; y < SIZE; y++)
    for (x = 0; x < SIZE; x++)
      if (data[y * stride + 4 * x + 1] < 250)
        {
          box.x1 = x < box.x1 ? x : box.x1;
          box.y1 = y < box.y1 ? y : box.y1;
          box.x2 = x > box.x2 ? x : box.x2;
          box.y2 = y > box.y2 ? y : box.y2;
        }
  return box;
}

/* What changes the size after the viewport was set, or before the first context is
 * bound. For the next frame the caller has a new context, which is not clipped until the
 * viewport is set again. */
enum { NOTHING, PAPER, RESIZE, NEXT_FRAME, FIRST_FRAME };

static const char *const change_names[] = {
  "nothing", "paper", "device", "device between two frames", "device before the first frame"
};

static void
set_viewport (int clip)
{
  giza_set_clipping (clip);
  giza_set_viewport (0.25, 0.75, 0.25, 0.75);
  giza_set_window (0., 1., 0., 1.);
}

/* Draw a horizontal line across the middle of the surface, after setting a
 * viewport of the middle half of it. Returns the box around what is drawn.
 * The size can be changed to a new one before the line is drawn. */
static box_t
line_box (int clip, int change, int new_size)
{
  cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, SIZE, SIZE);
  cairo_t *context = cairo_create (surface);
  box_t box;

  CHECK (giza_open_device_size_cairo (SIZE, SIZE, GIZA_UNITS_PIXELS) > 0);
  if (change == FIRST_FRAME)
    CHECK (giza_resize_device_cairo (new_size, new_size, GIZA_UNITS_PIXELS) == 0);
  CHECK (giza_set_cairo_context (context) == 0);

  giza_set_colour_representation (0, 1., 1., 1.);
  giza_set_colour_representation (1, 0., 0., 0.);
  giza_draw_background ();
  giza_set_colour_index (1);

  set_viewport (clip);
  if (change == PAPER)
    giza_set_paper_size (GIZA_UNITS_PIXELS, new_size, new_size);
  if (change == RESIZE)
    CHECK (giza_resize_device_cairo (new_size, new_size, GIZA_UNITS_PIXELS) == 0);
  if (change == NEXT_FRAME)
    {
      giza_release_cairo_context ();
      cairo_destroy (context);
      CHECK (giza_resize_device_cairo (new_size, new_size, GIZA_UNITS_PIXELS) == 0);
      context = cairo_create (surface);
      CHECK (giza_set_cairo_context (context) == 0);
      if (clip)
        set_viewport (clip);
    }
  giza_line (2, (double[]) { -0.25, 1.25 }, (double[]) { 0.5, 0.5 });

  giza_release_cairo_context ();
  giza_close_device ();
  box = ink_box (surface);
  cairo_destroy (context);
  cairo_surface_destroy (surface);
  return box;
}

/* The line after a change of the size, on a surface that is not changed */
static void
check_change (int change, int new_size)
{
  int clip;

  for (clip = 0; clip < 2; clip++)
    {
      const box_t box = line_box (clip, change, new_size);
      const int x1 = clip ? new_size / 4 : new_size / 8, x2 = new_size - x1;

      if (abs (box.x1 - x1) > 3 || abs (box.x2 - x2) > 3
          || abs (box.y1 - new_size / 2) > 3 || abs (box.y2 - new_size / 2) > 3)
        {
          fprintf (stderr, "%s, new size %d, clipping %s: the line is in columns %d to"
                   " %d and rows %d to %d, instead of %d to %d in row %d\n",
                   change_names[change], new_size, clip ? "on" : "off", box.x1, box.x2,
                   box.y1, box.y2, x1, x2, new_size / 2);
          failures++;
        }
    }
}

int
main (void)
{
  box_t box = line_box (1, NOTHING, SIZE);
  int change;

  CHECK (box.y1 >= SIZE / 2 - 3 && box.y2 <= SIZE / 2 + 3 && box.y1 <= box.y2);
  CHECK (abs (box.x1 - SIZE / 4) <= 1 && abs (box.x2 - 3 * SIZE / 4) <= 1);

  box = line_box (0, NOTHING, SIZE);
  CHECK (box.y1 >= SIZE / 2 - 3 && box.y2 <= SIZE / 2 + 3 && box.y1 <= box.y2);
  CHECK (abs (box.x1 - SIZE / 8) <= 3 && abs (box.x2 - 7 * SIZE / 8) <= 3);

  for (change = PAPER; change <= FIRST_FRAME; change++)
    {
      check_change (change, 160);
      check_change (change, 120);
    }
  return failures;
}
