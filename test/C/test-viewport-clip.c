/* giza - a scientific plotting library built on cairo
 *
 * The viewport with clipping on and off. Setting it leaves nothing in the
 * current path: with clipping off its outline would be drawn with the next
 * line, and would be added to the region of the next viewport to clip.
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

/* Draw a horizontal line across the middle of the surface, after setting a
 * viewport of the middle half of it. Returns the box around what is drawn. */
static box_t
line_box (int clip)
{
  cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, SIZE, SIZE);
  cairo_t *context = cairo_create (surface);
  box_t box;

  CHECK (giza_open_device_size_cairo (SIZE, SIZE, GIZA_UNITS_PIXELS) > 0);
  CHECK (giza_set_cairo_context (context) == 0);

  giza_set_colour_representation (0, 1., 1., 1.);
  giza_set_colour_representation (1, 0., 0., 0.);
  giza_draw_background ();
  giza_set_colour_index (1);

  giza_set_clipping (clip);
  giza_set_viewport (0.25, 0.75, 0.25, 0.75);
  giza_set_window (0., 1., 0., 1.);
  giza_line (2, (double[]) { -0.25, 1.25 }, (double[]) { 0.5, 0.5 });

  giza_release_cairo_context ();
  giza_close_device ();
  box = ink_box (surface);
  cairo_destroy (context);
  cairo_surface_destroy (surface);
  return box;
}

int
main (void)
{
  box_t box = line_box (1);

  CHECK (box.y1 >= SIZE / 2 - 3 && box.y2 <= SIZE / 2 + 3 && box.y1 <= box.y2);
  CHECK (abs (box.x1 - SIZE / 4) <= 1 && abs (box.x2 - 3 * SIZE / 4) <= 1);

  box = line_box (0);
  CHECK (box.y1 >= SIZE / 2 - 3 && box.y2 <= SIZE / 2 + 3 && box.y1 <= box.y2);
  CHECK (abs (box.x1 - SIZE / 8) <= 3 && abs (box.x2 - 7 * SIZE / 8) <= 3);

  return failures;
}
