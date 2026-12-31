/* giza - a scientific plotting library built on cairo
 *
 * Copyright (c) 2010      James Wetter and Daniel Price
 * Copyright (c) 2010-2012 Daniel Price
 *
 * This library is free software; and you are welcome to redistribute
 * it under the terms of the GNU Lesser General Public License
 * (LGPL, see COPYING.LESSER file for details) and the provision that
 * this notice remains intact. If you modify this file, please
 * note section 2 of the LGPLv3 states that:
 *
 *  a) The work must carry prominent notices stating that you modified
 *  it, and giving a relevant date.
 *
 * This software is distributed "AS IS", with ABSOLUTELY NO WARRANTY.
 * See the LGPL for specific language governing rights and limitations.
 *
 * The Original code is the giza plotting library.
 *
 * Contributor(s):
 *      James Wetter <wetter.j@gmail.com>
 *      Daniel Price <daniel.price@monash.edu> (main contact)
 */

#include "giza-colour-private.h"
#include "giza-private.h"
#include "giza-io-private.h"
#include "giza-drivers-private.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <giza.h>
#include <math.h>

/* The colors of the device that was closed last. They are in use while no
 * device is open. */
static giza_colours_t closedColours;

/**
 * The colors of the current device
 */
giza_colours_t *
_giza_colours (void)
{
  return Dev[id].colours ? Dev[id].colours : &closedColours;
}

/**
 * Gives a device that is about to be opened colors of its own. Until they are
 * set they are the same as those in use now.
 *
 * Returns 0, or -1 if there is no memory for them.
 */
int
_giza_new_colours (int newId)
{
  giza_colours_t *colours = malloc (sizeof (*colours));

  if (!colours)
    {
      _giza_error ("giza_open_device", "Could not allocate memory for the colours");
      return -1;
    }

  *colours = *_giza_colours ();
  Dev[newId].colours = colours;
  return 0;
}

/**
 * Keeps the colors of the current device, which is being closed, for the next one
 */
void
_giza_keep_colours (void)
{
  if (Dev[id].colours)
    closedColours = *Dev[id].colours;
}

/**
 * Frees the colors of the current device, which is being closed
 */
void
_giza_free_colours (void)
{
  free (Dev[id].colours);
  Dev[id].colours = NULL;
}

/**
 * Turns a color into the one that the current device has for it. Every color
 * goes through this on its way into the device's colors.
 *
 * On a monochrome device this is a gray, with the weights of psdriv.f. They add
 * up to 1, so a color that is gray already is the same, and is left alone to
 * keep it free of rounding.
 */
void
_giza_device_rgb (double *red, double *green, double *blue)
{
  if (!Dev[id].page.gray || (*red == *green && *green == *blue))
    return;

  *red = 0.30 * *red + 0.59 * *green + 0.11 * *blue;
  *green = *red;
  *blue = *red;
}

/**
 * Whether the background of the current device is clear while it is drawn on, so
 * that what is drawn in color 0 leaves a hole. This is so on a transparent
 * device, and on a PNG file with PGPLOT's page, where the background is put
 * under the drawing when the page is written.
 */
int
_giza_background_is_clear (void)
{
  return (Dev[id].page.raster && !Dev[id].page.listed)
    || (Dev[id].kind && Dev[id].kind->transparent);
}

/**
 * Sets the source that cairo draws lines, shapes and text with to the color of
 * an index, and on a device whose background is clear also the way it is drawn.
 *
 * It is the index that makes color 0 clear, whatever color it has.
 */
void
_giza_set_source (int ci)
{
  cairo_t *context = Dev[id].context;
  const double *colour = _giza_colours ()->index[ci];

  if (_giza_background_is_clear ())
    {
      if (ci == GIZA_BACKGROUND_COLOUR)
        {
          cairo_set_operator (context, CAIRO_OPERATOR_SOURCE);
          cairo_set_source_rgba (context, 0., 0., 0., 0.);
          return;
        }
      cairo_set_operator (context, CAIRO_OPERATOR_OVER);
    }

  cairo_set_source_rgba (context, colour[0], colour[1], colour[2], colour[3]);
}

/**
 * Settings: giza_set_colour_index
 *
 * Synopsis: Sets the colour to that represented by the colour index ci.
 * Represented colours can be changed via giza_set_colour_representation.
 *
 * Input:
 *   -ci :- The new colour index, from 0 to GIZA_COLOUR_INDEX_LAST. Any other is taken as 1.
 */
void
giza_set_colour_index (int ci)
{
  if (!_giza_check_device_ready ("giza_set_colour_index"))
    return;

  if (ci < GIZA_COLOUR_INDEX_MIN || ci > GIZA_COLOUR_INDEX_LAST)
    {
      _giza_warning ("giza_set_colour_index",
                   "Invalid colour index, using the foreground colour");
      ci = GIZA_FOREGROUND_COLOUR;
    }

  Dev[id].ci = ci;
  _giza_set_source (ci);
}

/**
 * Settings: giza_get_colour_index
 *
 * Synopsis: Queries the current colour index.
 *
 * Input:
 *   -ci :- gets set to the current colour index.
 */
void
giza_get_colour_index (int *ci)
{
  if (!_giza_check_device_open ("giza_get_colour_index"))
    return;

  *ci = Dev[id].ci;
}

/**
 * Settings: giza_set_colour_representation
 *
 * Synopsis: Allows the user to set the colour represented by the given colour index.
 *
 * The indices from GIZA_COLOUR_INDEX_MAX + 1 to GIZA_COLOUR_INDEX_LAST are spare: no palette
 * or colour table sets them and images by value do not use them. giza_query_device returns
 * which of them is free. One that is not set has the colour that index 1 had when the device
 * was opened.
 *
 * Input:
 *   -ci   :- Which colour index to set.
 *   -red  :- The red component of the colour (between 0 and 1).
 *   -green  :- The green component of the colour (between 0 and 1).
 *   -blue  :- The blue component of the colour (between 0 and 1).
 *
 * A component that is not between 0 and 1 is set to the nearer of the two. On a
 * device with PGPLOT's page there is a warning, and the colour is not set.
 */
void
giza_set_colour_representation (int ci, double red, double green, double blue)
{
  if (!_giza_check_device_open ("giza_set_colour_representation"))
    return;

  giza_set_colour_representation_alpha (ci, red, green, blue, 1.);
}

/**
 * Settings: giza_set_colour_representation_float
 *
 * Synopsis: Same functionality as giza_set_colour_representation but takes floats/
 */
void
giza_set_colour_representation_float (int ci, float red, float green, float blue)
{
  giza_set_colour_representation (ci, (double) red, (double) green, (double) blue);
}

/**
 * Settings: giza_set_colour_representation_alpha
 *
 * Synopsis: Allows the user to set the colour represented by the given colour index, aswell
 * as the alpha.
 *
 * Input:
 *   -ci   :- Which colour index to set.
 *   -red  :- The red component of the colour (between 0 and 1).
 *   -green  :- The green component of the colour (between 0 and 1).
 *   -blue  :- The blue component of the colour (between 0 and 1).
 *   -alpha :- The alpha used when drawing with this colour index (between 0 and 1).
 *
 * A component that is not between 0 and 1 is set to the nearer of the two. On a
 * device with PGPLOT's page there is a warning if one of the first three is
 * not, and the colour is not set.
 */
void
giza_set_colour_representation_alpha (int ci, double red, double green,
                                  double blue, double alpha)
{
  if (!_giza_check_device_open ("giza_set_colour_representation"))
    return;

  if (Dev[id].page.units_per_inch > 0.
      && !(red >= 0. && red <= 1. && green >= 0. && green <= 1.
           && blue >= 0. && blue <= 1.))
    {
      _giza_warning ("giza_set_colour_representation",
                   "Components are not between 0 and 1, colour representation not set");
      return;
    }

  if (ci < GIZA_COLOUR_INDEX_MIN || ci > GIZA_COLOUR_INDEX_LAST)
    {
      _giza_warning ("giza_set_colour_representation",
                   "Invalid colour index, colour representation not set");
      return;
    }

  red = _giza_set_in_range (red, 0., 1.);
  green = _giza_set_in_range (green, 0., 1.);
  blue = _giza_set_in_range (blue, 0., 1.);
  alpha = _giza_set_in_range (alpha, 0., 1.);
  _giza_device_rgb (&red, &green, &blue);

  double *colour = _giza_colours ()->index[ci];
  colour[0] = red;
  colour[1] = green;
  colour[2] = blue;
  colour[3] = alpha;
  if (ci >= GIZA_FIRST_SPARE_COLOUR)
    _giza_colours ()->spare_is_set[ci - GIZA_FIRST_SPARE_COLOUR] = 1;

  /* If we are changing the current colour index
     make the change teke effect immediately
   */
  if (ci == Dev[id].ci) giza_set_colour_index(ci);
}

/**
 * Settings: giza_set_colour_representation_alpha_float
 *
 * Synopsis: Same functionality as giza_set_colour_representation_alpha but takes floats.
 *
 * See Also: giza_set_colour_representation_alpha, giza_set_colour_representation
 */
void
giza_set_colour_representation_alpha_float (int ci, float red, float green,
                                       float blue, float alpha)
{
  giza_set_colour_representation_alpha (ci, (double) red, (double) green,
                                   (double) blue, (double) alpha);
}

/**
 * Settings: giza_set_colour_representation_hls
 *
 * Synopsis: Allows the user to set the colour represented by the given colour index
 *           This routine accepts colours in the Hue, Lightness and Saturation system.
 *
 * Input:
 *   -ci   :- Which colour index to set.
 *   -hue         :- The Hue component of the colour (between 0 and 360 degrees).
 *   -lightness   :- The Lightness component of the colour (between 0 and 1).
 *   -saturation  :- The Saturation component of the colour (between 0 and 1).
 */
void
giza_set_colour_representation_hls (int ci, double hue, double lightness, double saturation)
{
  if (!_giza_check_device_open ("giza_set_colour_representation"))
    return;

  double red, green, blue;
  _giza_hls_to_rgb(hue,lightness,saturation,&red,&green,&blue);
  giza_set_colour_representation_alpha (ci, red, green, blue, 1.);
}

/**
 * Settings: giza_set_colour_representation_hls_float
 *
 * Synopsis: Same functionality as giza_set_colour_representation_hls but takes floats
 */
void
giza_set_colour_representation_hls_float (int ci, float hue, float lightness, float saturation)
{
  double red, green, blue;
  _giza_hls_to_rgb((double) hue,(double) lightness,(double) saturation,&red,&green,&blue);
  giza_set_colour_representation (ci, red, green, blue);
}

/**
 * Settings: giza_set_colour_representation_rgb
 *
 * Synopsis: Same as giza_set_colour_representation but accepts integer 0->255 instead of double 0->1
 *
 * Input:
 *   -ci   :- Which colour index to set.
 *   -red  :- The red component of the colour (between 0 and 255).
 *   -green  :- The green component of the colour (between 0 and 255).
 *   -blue  :- The blue component of the colour (between 0 and 255).
 *
 * See Also: giza_set_colour_representation, giza_set_colour_representation_rgba
 */
void
giza_set_colour_representation_rgb (int ci, int red, int green, int blue)
{
  if (!_giza_check_device_open ("giza_set_colour_representation_rgb"))
    return;

  giza_set_colour_representation_rgba (ci, red, green, blue, 1.);
}

/**
 * Settings: giza_set_colour_representation_rgba
 *
 * Synopsis: Same as giza_set_colour_representation_alpha but accepts 0->255 instead of 0->1
 *
 * Input:
 *   -ci   :- Which colour index to set.
 *   -red  :- The red component of the colour (between 0 and 255).
 *   -green  :- The green component of the colour (between 0 and 255).
 *   -blue  :- The blue component of the colour (between 0 and 255).
 *   -alpha :- The alpha component of the colour (between 0 and 1)
 *
 * See Also: giza_set_colour_representation_alpha, giza_set_colour_representation_rgb
 */
void
giza_set_colour_representation_rgba (int ci, int red, int green, int blue, double alpha)
{
  if (!_giza_check_device_open ("giza_set_colour_representation_rgba"))
    return;

  giza_set_colour_representation_alpha (ci, ((double) red)/255., ((double) green)/255., ((double) blue)/255., alpha);
}

/**
 * Settings: giza_set_colour_representation_rgba_float
 *
 * Synopsis: Same functionality as giza_set_colour_representation_rgba but takes floats
 *
 * See Also: giza_set_colour_representation_rgba, giza_set_colour_representation_alpha
 */
void
giza_set_colour_representation_rgba_float (int ci, int red, int green, int blue, float alpha)
{
  giza_set_colour_representation_rgba (ci, red, green, blue, (double) alpha);
}


/**
 * Settings: giza_get_colour_representation
 *
 * Synopsis: Query the RGB at a given colour index.
 *
 * Input:
 *  -ci    :- The index to enquire about
 *  -red   :- Gets set to the red value at ci (range 0->1)
 *  -green :- Gets set to the green value at ci (range 0->1)
 *  -blue  :- Gets set to the blue value at ci (range 0->1)
 */
void
giza_get_colour_representation (int ci, double *red, double *green,
                            double *blue)
{
  if (!_giza_check_device_open ("giza_get_colour_representation"))
    {
      *red = 0.;
      *green = 0.;
      *blue = 0.;
      return;
    }

  if (ci < GIZA_COLOUR_INDEX_MIN || ci > GIZA_COLOUR_INDEX_LAST)
    {
      _giza_warning ("giza_get_colour_representation",
                   "Invalid colour index");
      return;
    }

  const double *colour = _giza_colours ()->index[ci];
  *red = colour[0];
  *green = colour[1];
  *blue = colour[2];
}

/**
 * Settings giza_set_colour_representation_float
 *
 * Synopsis: Same functionality as giza_get_colour_representation but takes floats.
 */
void
giza_get_colour_representation_float (int ci, float *red, float *green,
                                  float *blue)
{
  if (!_giza_check_device_open ("giza_get_colour_representation_float"))
    return;

  if (ci < GIZA_COLOUR_INDEX_MIN || ci > GIZA_COLOUR_INDEX_LAST)
    {
      _giza_error ("giza_get_colour_representation_float",
                 "Invalid colour index");
      return;
    }

  double dred, dgreen, dblue;
  giza_get_colour_representation (ci, &dred, &dgreen, &dblue);
  *red = (float) dred;
  *green = (float) dgreen;
  *blue = (float) dblue;
}

/**
 * Settings: giza_get_colour_representation_alpha
 *
 * Synopsis: Query the RGB and alpha at a given colour index.
 *
 * Input:
 *  -ci    :- The index to enquire about
 *  -red   :- Gets set to the red value at ci
 *  -green :- Gets set to the green value at ci
 *  -blue  :- Gets set to the blue value at ci
 *  -alpha :- Gets set to the alpha at ci
 */
void
giza_get_colour_representation_alpha (int ci, double *red, double *green,
                                  double *blue, double *alpha)
{
  if (!_giza_check_device_open ("giza_get_colour_representation"))
    {
      *red = 0.;
      *green = 0.;
      *blue = 0.;
      *alpha = 0.;
      return;
    }

  if (ci < GIZA_COLOUR_INDEX_MIN || ci > GIZA_COLOUR_INDEX_LAST)
    {
      _giza_warning ("giza_get_colour_representation",
                   "Invalid colour index");
      return;
    }

  const double *colour = _giza_colours ()->index[ci];
  *red = colour[0];
  *green = colour[1];
  *blue = colour[2];
  *alpha = colour[3];
}

/**
 * Settings giza_set_colour_representation_alpha_float
 *
 * Synopsis: Same functionality as giza_get_colour_representation_alpha but takes floats.
 *
 * See Also: giza_get_colour_representation_alpha
 */
void
giza_get_colour_representation_alpha_float (int ci, float *red, float *green,
                                       float *blue, float *alpha)
{
  if (!_giza_check_device_open ("giza_get_colour_representation_float"))
    return;

  if (ci < GIZA_COLOUR_INDEX_MIN || ci > GIZA_COLOUR_INDEX_LAST)
    {
      _giza_error ("giza_get_colour_representation_float",
                 "Invalid colour index");
      return;
    }

  double dred, dgreen, dblue, dalpha;
  giza_get_colour_representation_alpha (ci, &dred, &dgreen, &dblue, &dalpha);
  *red = (float) dred;
  *green = (float) dgreen;
  *blue = (float) dblue;
  *alpha = (float) dalpha;
}

void
_giza_init_colour_index (void)
{
  /* a device with PGPLOT's page has PGPLOT's colors */
  giza_set_colour_palette(Dev[id].page.units_per_inch > 0. ? GIZA_COLOUR_PALETTE_PGPLOT
                                                           : GIZA_COLOUR_PALETTE_DEFAULT);

  /* All alpha default to 1 */
  giza_colours_t *colours = _giza_colours ();
  colours->index[0][3] = Dev[id].defaultBackgroundAlpha;
  int i;
  for (i = GIZA_COLOUR_INDEX_MIN + 1; i <= GIZA_COLOUR_INDEX_MAX; ++i)
    {
      colours->index[i][3] = 1.;
    }
  _giza_set_screen_colours ();
  _giza_init_spare_colours ();

  giza_set_colour_index (1);
}

/**
 * Makes all spare indices of the current device unset. Until one is set it has the
 * color of index 1, which PGPLOT draws with for an index that there is not.
 */
void
_giza_init_spare_colours (void)
{
  giza_colours_t *colours = _giza_colours ();
  int ci;

  memset (colours->spare_is_set, 0, sizeof (colours->spare_is_set));
  for (ci = GIZA_FIRST_SPARE_COLOUR; ci <= GIZA_COLOUR_INDEX_LAST; ci++)
    memcpy (colours->index[ci], colours->index[GIZA_FOREGROUND_COLOUR],
            sizeof (colours->index[ci]));
}

/**
 * The first spare index of the current device that has not been set, or
 * GIZA_COLOUR_INDEX_LAST + 1 if all of them have
 */
int
_giza_next_spare_colour (void)
{
  const giza_colours_t *colours = _giza_colours ();
  int ci = GIZA_FIRST_SPARE_COLOUR;

  while (ci <= GIZA_COLOUR_INDEX_LAST && colours->spare_is_set[ci - GIZA_FIRST_SPARE_COLOUR])
    ci++;
  return ci;
}

/**
 * Settings: giza_set_colour_index_range
 *
 * Synopsis: Set the range of colour indices that are affected by giza_set_colour_table
 *
 * Input:
 *  -cimin  :- lowest colour index in range
 *  -cimax  :- highest colour index in range. If it is less than cimin, the range is empty with
 *             PGPLOT's page, so that images are not drawn, and otherwise it is only this index.
 */
void
giza_set_colour_index_range (int cimin, int cimax)
{
  giza_colours_t *colours = _giza_colours ();

  /* constrain both colour indices to be within GIZA_COLOUR_INDEX_MIN, GIZA_COLOUR_INDEX_MAX */
  colours->index_min = MAX(GIZA_COLOUR_INDEX_MIN, MIN(cimin, GIZA_COLOUR_INDEX_MAX));
  colours->index_max = MIN(GIZA_COLOUR_INDEX_MAX, MAX(cimax, GIZA_COLOUR_INDEX_MIN));
  /* Now make sure that index_min <= index_max. PGSCIR does not */
  if (Dev[id].page.units_per_inch <= 0.)
    colours->index_min = MIN(colours->index_min, colours->index_max);
}

/**
 * Settings: giza_get_colour_index_range
 *
 * Synopsis: Queries the current range of colour indices affected by giza_set_colour_table,
 *           as set by giza_set_colour_index_range
 *
 * Output:
 *  -cimin  :- lowest colour index in range
 *  -cimax  :- highest colour index in range
 */
void
giza_get_colour_index_range (int *cimin, int *cimax)
{
  const giza_colours_t *colours = _giza_colours ();

  *cimin = colours->index_min;
  *cimax = colours->index_max;
}

/**
 * Settings: giza_set_range_as_colour_table
 *
 * Synopsis: Can be used in place of giza_set_colour_table to install
 *           the colour table from a predefined set of colour indices
 *
 * See Also: giza_set_colour_table
 */
/*void
giza_set_range_as_colour_table (int *cimin, int *cimax)
{
  *cimin = _giza_colours ()->index_min;
  *cimax = _giza_colours ()->index_max;
}
*/

/**
 * Converts hls to rgb colour representation
 * See: http://en.wikipedia.org/wiki/HSL_and_HSV#From_HSL
 */
void _giza_hls_to_rgb (double hue, double lightness, double saturation,
                       double *red, double *green, double *blue)
{
  hue = fmod(hue,360.); /* wrap to 0->360 degrees */

  double Chroma,Hdash,X,R1,G1,B1,m;
  Chroma = (1. - fabs(2.*lightness - 1.))*saturation;
  Hdash = hue/60.;
  X = Chroma*(1. - fabs( fmod(Hdash,2.) - 1.));

  if (Hdash >= 0. && Hdash < 1.)
    {
      R1 = Chroma;
      G1 = X;
      B1 = 0.;
    }
  else if (Hdash < 2.)
    {
      R1 = X;
      G1 = Chroma;
      B1 = 0.;
    }
  else if (Hdash < 3.)
    {
      R1 = 0.;
      G1 = Chroma;
      B1 = X;
    }
  else if (Hdash < 4.)
    {
      R1 = 0.;
      G1 = X;
      B1 = Chroma;
    }
  else if (Hdash < 5.)
    {
      R1 = X;
      G1 = 0.;
      B1 = Chroma;
    }
  else if (Hdash < 6.)
    {
      R1 = Chroma;
      G1 = 0.;
      B1 = X;
    }
  else /* H undefined */
    {
      R1 = 0.;
      G1 = 0.;
      B1 = 0.;
    }

  /* Now get RGB by matching lightness */
  m = lightness - 0.5*Chroma;

  *red   = _giza_set_in_range(R1 + m,0.,1.);
  *green = _giza_set_in_range(G1 + m,0.,1.);
  *blue  = _giza_set_in_range(B1 + m,0.,1.);
}

/**
 * Ensures value of the input variable falls in the range
 * given by val1 and val2
 */
double _giza_set_in_range (double val, double val1, double val2)
{
  double valmin, valmax;
  if (val1 < val2)
    {
      valmin = val1;
      valmax = val2;
    }
  else
    {
      valmin = val2;
      valmax = val1;
    }

  if (val < valmin)
    return valmin;
  else if (val > valmax)
    return valmax;
  else
    return val;
}

/**
 * Internal routine to temporarily set alpha to a particular value
 * Note that this only affects the current colour index
 * and should be RESET to 1.0 after finishing
 */
void _giza_set_alpha (double alpha)
{
  int ci;
  double r,g,b,a;
  giza_get_colour_index(&ci);
  giza_get_colour_representation_alpha(ci,&r,&g,&b,&a);
  giza_set_colour_representation_alpha(ci,r,g,b,alpha);
}

void _giza_get_alpha (double *alpha)
{
  int ci;
  double r,g,b;
  giza_get_colour_index(&ci);
  giza_get_colour_representation_alpha(ci,&r,&g,&b,alpha);
}
