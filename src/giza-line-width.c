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

#include "giza-private.h"
#include "giza-transforms-private.h"
#include "giza-io-private.h"
#include "giza-line-style-private.h"
#include <giza.h>
#define GIZA_SMALLEST_LW 1.e-6

/**
 * The thickness of a line of the given width on the current device, in its
 * units
 */
double
_giza_line_thickness (double lw)
{
  /* On pixels PGPLOT draws a thicker line as several strokes, each one pixel
   * thick and one unit of width from the next, as in grlin3.f */
  if (Dev[id].page.raster)
    return 1. + MAX (0., lw - 1.) * Dev[id].deviceUnitsPermm * Dev[id].page.line_unit_mm;

  return lw * Dev[id].deviceUnitsPermm * Dev[id].page.line_unit_mm;
}

/**
 * Settings: giza_set_line_width
 *
 * Synopsis: Sets the line width for all subsequent drawing.
 *
 * Input:
 *  -lw :- The new line width. 1 is 1/4 of a millimetre, or 1/200 of an inch
 *         on a device with GIZA_PAGE_STYLE_PGPLOT. If that is a PNG file 1 is
 *         one pixel, and each unit more is 1/200 of an inch.
 */
void
giza_set_line_width (double lw)
{
  if (!_giza_check_device_ready ("giza_set_line_width"))
    {
      return;
    }

  if (lw <= GIZA_SMALLEST_LW) { lw = GIZA_SMALLEST_LW; }

  Dev[id].lw = lw;

  /* adjust the line width so it is uniform across devices and 1 is a good size */
  double lwDevice = _giza_line_thickness (lw);

  int oldTrans = _giza_get_trans ();
  _giza_set_trans(GIZA_TRANS_IDEN);
  cairo_set_line_width (Dev[id].context, lwDevice);
  _giza_set_trans (oldTrans);

  /* the dashes of PGPLOT's pages are longer in thicker lines */
  if (Dev[id].page.units_per_inch > 0.)
    _giza_set_line_style (Dev[id].ls, Dev[id].context);
}

/**
 * Settings: giza_set_line_width_float
 *
 * Synopsis: Same functionality as giza_set_line_width but uses floats
 *
 * See Also: giza_set_line_width
 */
void
giza_set_line_width_float (float lw)
{
  giza_set_line_width ((double) lw);
}

/**
 * Settings: giza_get_line_width
 *
 * Synopsis: Queries the current line width.
 *
 * Input:
 *  -lw :- gets set to the current line width.
 */
void
giza_get_line_width (double *lw)
{
  if (!_giza_check_device_ready ("giza_get_line_width")) {
     *lw = 1;
     return;
  }
  *lw = Dev[id].lw;
}

/**
 * Settings giza_get_line_width_float
 *
 * Synopsis: Same functionality as giza_get_line_width but uses a float.
 *
 * See Also: giza_get_line_width
 */
void
giza_get_line_width_float (float *lw)
{
  if (!_giza_check_device_ready ("giza_get_line_width_float"))
    return;

  double dlw;
  giza_get_line_width(&dlw);
  *lw = (float) dlw;
}

/**
 * cpgslw. On one of PGPLOT's pages the width is from 1 to 201, and as in grslw.f
 * any other becomes 1.
 */
void
_giza_set_pgplot_line_width (int lw)
{
  if (!_giza_check_device_ready ("giza_set_line_width"))
    return;

  if (Dev[id].page.units_per_inch > 0. && (lw < 1 || lw > 201))
    {
      _giza_warning ("giza_set_line_width", "Invalid line width, using 1");
      lw = 1;
    }
  giza_set_line_width (lw);
}

/**
 * PGSLW. On one of PGPLOT's pages it does what cpgslw does. In Giza's own style
 * lines get thicker by half as much.
 */
void
_giza_set_fortran_line_width (int lw)
{
  if (!_giza_check_device_ready ("giza_set_line_width"))
    return;

  if (Dev[id].page.units_per_inch > 0.)
    _giza_set_pgplot_line_width (lw);
  else
    giza_set_line_width (0.5 + 0.5 * lw);
}

/**
 * PGQLW
 */
void
_giza_get_fortran_line_width (int *lw)
{
  double width;

  giza_get_line_width (&width);
  if (id >= 0 && Dev[id].page.units_per_inch > 0.)
    *lw = _giza_nint (width);
  else
    *lw = (int) (2. * width);
}
