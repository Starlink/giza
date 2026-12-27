/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test colors whose components are not between 0 and 1, both when they are
 * asked for and in the pixels of an image */
#include <cairo/cairo.h>
#include <giza.h>
#include <math.h>
#include <stdint.h>

#include "check.h"

#define FILE_NAME "test-colour-limits.png"

/* The color of the pixel in the middle of the file, as 0xAARRGGBB */
static uint32_t
middle_pixel (void)
{
  cairo_surface_t *image = cairo_image_surface_create_from_png (FILE_NAME);
  const unsigned char *data = cairo_image_surface_get_data (image);
  uint32_t pixel = 0;

  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  if (data)
    {
      const int x = cairo_image_surface_get_width (image) / 2;
      const int y = cairo_image_surface_get_height (image) / 2;

      memcpy (&pixel, data + y * cairo_image_surface_get_stride (image) + 4 * x, 4);
      if (cairo_image_surface_get_format (image) == CAIRO_FORMAT_RGB24)
        pixel |= 0xff000000u;
    }
  cairo_surface_destroy (image);
  return pixel;
}

/* Set color 20 and draw an image that has it everywhere. Its components are
 * those given in the last arguments, and so is the pixel in the file */
static void
check_colour (double red, double green, double blue,
              double red_set, double green_set, double blue_set)
{
  const int index[1] = { 20 };
  const uint32_t expected = 0xff000000u
    | (uint32_t) (red_set * 255.) << 16 | (uint32_t) (green_set * 255.) << 8
    | (uint32_t) (blue_set * 255.);
  double r = -1., g = -1., b = -1.;
  uint32_t pixel;

  remove (FILE_NAME);
  CHECK (giza_open_device (FILE_NAME "/png", "unused") > 0);
  giza_set_viewport (0., 1., 0., 1.);
  giza_set_window (0., 1., 0., 1.);
  giza_set_colour_representation (20, 0.2, 0.4, 0.6);
  giza_set_colour_representation (20, red, green, blue);
  giza_get_colour_representation (20, &r, &g, &b);
  giza_draw_pixels (1, 1, index, 0, 0, 0, 0, 0., 1., 0., 1., 0, 0);
  giza_close_device ();

  pixel = middle_pixel ();
  remove (FILE_NAME);
  if (r != red_set || g != green_set || b != blue_set || pixel != expected)
    {
      fprintf (stderr, "color %g %g %g: is %g %g %g and has the pixel %08x, not %08x\n",
               red, green, blue, r, g, b, (unsigned) pixel, (unsigned) expected);
      failures++;
    }
}

int
main (void)
{
  double r, g, b, alpha;

  giza_set_page_style (GIZA_PAGE_STYLE_GIZA);
  check_colour (0., 1., 0.4, 0., 1., 0.4);
  check_colour (1.004, 0.4, 0.4, 1., 0.4, 0.4);
  check_colour (0.4, 1.01, 0.4, 0.4, 1., 0.4);
  check_colour (0.4, 0.4, 1.5, 0.4, 0.4, 1.);
  check_colour (-0.01, -3., 0.4, 0., 0., 0.4);
  check_colour (1.004, 1.004, 1.004, 1., 1., 1.);

  /* the same for the alpha component */
  CHECK (giza_open_device ("/null", "unused") > 0);
  giza_set_colour_representation_alpha (20, 0.2, 0.4, 0.6, 1.004);
  giza_get_colour_representation_alpha (20, &r, &g, &b, &alpha);
  CHECK (alpha == 1.);
  giza_set_colour_representation_alpha (20, 0.2, 0.4, 0.6, -0.1);
  giza_get_colour_representation_alpha (20, &r, &g, &b, &alpha);
  CHECK (alpha == 0.);
  giza_close_device ();

  return failures;
}
