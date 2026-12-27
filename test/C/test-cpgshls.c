/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test the hues of cpgshls, which has blue at 0, red at 120 and green at 240
 * degrees, and those of giza_set_colour_representation_hls, which has red at 0 */
#include <cpgplot.h>
#include <giza.h>
#include <math.h>

#include "check.h"

typedef struct
{
  float hue, lightness, saturation;
  float red, green, blue;
} colour_t;

static const colour_t colours[] = {
  { 0.f, 0.5f, 1.f, 0.f, 0.f, 1.f },
  { 60.f, 0.5f, 1.f, 1.f, 0.f, 1.f },
  { 120.f, 0.5f, 1.f, 1.f, 0.f, 0.f },
  { 180.f, 0.5f, 1.f, 1.f, 1.f, 0.f },
  { 240.f, 0.5f, 1.f, 0.f, 1.f, 0.f },
  { 300.f, 0.5f, 1.f, 0.f, 1.f, 1.f },
  { 360.f, 0.5f, 1.f, 0.f, 0.f, 1.f },
  { 480.f, 0.5f, 1.f, 1.f, 0.f, 0.f },
  { -240.f, 0.5f, 1.f, 1.f, 0.f, 0.f },
  { -600.f, 0.5f, 1.f, 1.f, 0.f, 0.f },
  { 120.f, 0.7f, 0.8f, 0.94f, 0.46f, 0.46f },
  { 77.f, 0.5f, 0.f, 0.5f, 0.5f, 0.5f }
};

int
main (void)
{
  const int n = sizeof (colours) / sizeof (colours[0]);
  float red, green, blue;
  double r, g, b;
  int i;

  CHECK (cpgopen ("/null") > 0);
  for (i = 0; i < n; i++)
    {
      const colour_t *c = &colours[i];

      cpgshls (20, c->hue, c->lightness, c->saturation);
      cpgqcr (20, &red, &green, &blue);
      if (fabsf (red - c->red) > 1.e-5f || fabsf (green - c->green) > 1.e-5f
          || fabsf (blue - c->blue) > 1.e-5f)
        {
          fprintf (stderr, "hue %g gives %g %g %g\n", c->hue, red, green, blue);
          failures++;
        }
    }

  giza_set_colour_representation_hls (20, 0., 0.5, 1.);
  giza_get_colour_representation (20, &r, &g, &b);
  CHECK (r == 1. && g == 0. && b == 0.);
  giza_set_colour_representation_hls_float (20, 240.f, 0.5f, 1.f);
  giza_get_colour_representation (20, &r, &g, &b);
  CHECK (r == 0. && g == 0. && b == 1.);

  cpgclos ();
  return failures;
}
