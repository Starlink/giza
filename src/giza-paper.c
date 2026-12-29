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
#include "giza-io-private.h"
#include "giza-driver-screen-private.h"
#include "giza-drivers-private.h"
#include "giza-text-private.h"
#include "giza-save-private.h"
#include "giza-viewport-private.h"
#ifdef _GIZA_HAS_SCREEN
#include "giza-screen-protocol-private.h"
#endif
#include <giza.h>

/**
 * Change the paper size (physical size of the view surface)
 *  in a variety of units, after the device has been opened
 *
 * Input:
 *  -width  :- Width of the device surface
 *  -height :- Aspect ratio of the device surface
 *  -units  :- Units in which the width/height are given
 *
 */
void
giza_set_paper_size (int units, double width, double height)
{
  /* which is one of PGPLOT's: in a file of its own, or in a window of the window program */
  const int has_page = Dev[id].paint_page || Dev[id].screen;
  giza_kept_t kept;
  int keeps_size, new_width, new_height;

  if (!_giza_check_device_ready ("giza_set_paper_size"))
    return;

  if (width <= 0.)
    {
      _giza_error("giza_set_paper_size","width <= 0");
      width = 8.;
    }
  if (height <= 0.)
    {
      _giza_error("giza_set_paper_size","height <= 0");
      height = 6.;
    }

  /* what is set on the context has to be set again on that of a new drawing */
  if (has_page)
    _giza_get_kept (&kept);

  _giza_get_specified_size(width, height, units, &new_width, &new_height);

  /* A device that adds to a page has no other one for the new size */
  keeps_size = has_page && _giza_page_keeps_size ();
  if (keeps_size && (new_width != Dev[id].width || new_height != Dev[id].height))
    _giza_warning ("giza_set_paper_size",
                   "The page keeps its size, as the plot is added to what is on it");
#ifdef _GIZA_HAS_SCREEN
  if (Dev[id].screen && !keeps_size && !_giza_is_screen_size (new_width, new_height))
    {
      _giza_warning ("giza_set_paper_size", "A window cannot have a page of %d by %d pixels, "
                     "size not changed", new_width, new_height);
      keeps_size = 1;
    }
  /* what has been drawn belongs to a page of the size that it was drawn with */
  if (Dev[id].screen && !keeps_size)
    _giza_flush_device_screen ();
#endif
  if (!keeps_size)
    {
      Dev[id].width = new_width;
      Dev[id].height = new_height;
    }

  /* reset panel size after paper size change */
  Dev[id].panelwidth  = Dev[id].width/Dev[id].nx;
  Dev[id].panelheight = Dev[id].height/Dev[id].ny;

  Dev[id].resize = 1;

  /* On one of PGPLOT's pages what has been drawn is complete, as in grsets.f,
   * and a new page of the new size starts here */
  if (has_page && !keeps_size)
    _giza_change_paged_device ();

  /* already change the coordinate transform */
  _giza_init_norm();

  if (has_page)
    {
      /* the next page advance is to the first panel, as in pgpap.f */
      giza_set_panel (Dev[id].nx, Dev[id].ny); /* also calls set_viewport */
      _giza_set_kept (&kept);
    }
  else
    {
      /* characters, clipping and the world coordinates follow the size of the panel */
      giza_set_character_height (Dev[id].ch);
      _giza_apply_viewport ();
    }
}
/**
 * Same as giza_get_paper_size but takes floats
 */
void
giza_set_paper_size_float (int units, float width, float height)
{
  giza_set_paper_size(units, (double) width, (double) height);
}

/**
 * PGPAP: change the size of the view surface to a width in inches and an
 * aspect ratio, which is the height divided by the width.
 *
 * For a device with one of PGPLOT's pages this is pgpap.f: a width of 0 gives
 * the largest page of that shape which fits in the default size, the character
 * height is set to 1, and the viewport to the standard one. The limit to the
 * maximum size of the device is left out, as psdriv.f and pndriv.c have none.
 */
void
_giza_set_paper_shape (float width, float aspect)
{
  double page_width = width;
  double page_height = (double) width * aspect;

  if (!_giza_check_device_ready ("PGPAP"))
    return;

  if (!(Dev[id].page.units_per_inch > 0.))
    {
      giza_set_paper_size_float (GIZA_UNITS_INCHES, width, width * aspect);
      return;
    }

  if (width < 0.f || aspect <= 0.f)
    {
      _giza_warning ("PGPAP", "Invalid arguments, page size not changed");
      return;
    }

  if (!(width > 0.f))
    {
      double default_width, default_height;

      _giza_default_page_size (&default_width, &default_height);
      page_width = default_width;
      page_height = default_width * aspect;
      if (page_height > default_height)
        {
          page_width = default_height / aspect;
          page_height = default_height;
        }
    }

  giza_set_paper_size (GIZA_UNITS_INCHES, page_width, page_height);
  giza_set_character_height (1.);
  giza_set_viewport_default ();
}

/**
 * Internal routine returning the specified paper size
 *  in device units. This is called AFTER the device has been opened.
 *
 * Input:
 *  -paperwidth  :- desired width in specified units
 *  -paperheight :- desired height in specified units
 *  -units  :- units in which paperwidth/paperheight are specified
 * Output:
 *  -width  :- Width of the specified surface size in device units
 *  -height :- Height of the specified surface size in device units
 *
 */
void _giza_get_specified_size(double paperwidth, double paperheight, int units,
                              int *width, int *height)
{
  switch(units)
     {
     case GIZA_UNITS_MM:
       *width  = _giza_nint(paperwidth  * Dev[id].deviceUnitsPermm);
       *height = _giza_nint(paperheight * Dev[id].deviceUnitsPermm);
       break;
     case GIZA_UNITS_INCHES:
       *width  = _giza_nint(paperwidth  * Dev[id].deviceUnitsPermm * 25.4);
       *height = _giza_nint(paperheight * Dev[id].deviceUnitsPermm * 25.4);
       break;
     case GIZA_UNITS_PIXELS:
       *width  = _giza_nint(paperwidth  * Dev[id].deviceUnitsPerPixel);
       *height = _giza_nint(paperheight * Dev[id].deviceUnitsPerPixel);
       break;
     case GIZA_UNITS_DEVICE:
       *width  = _giza_nint(paperwidth);
       *height = _giza_nint(paperheight);
       break;
     default:
       *width  = _giza_nint(paperwidth  * Dev[id].deviceUnitsPermm * 10.);
       *height = _giza_nint(paperheight * Dev[id].deviceUnitsPermm * 10.);
       break;
     }
   /*
      printf("size was %f x %f in units %i, actual size = %i x %i \n",
            paperwidth,paperheight,paperunits,*width,*height);
    */
}

/**
 * Query the paper size (physical size of the view surface)
 * in a variety of units
 *
 * Input:
 *  -units  :- Specify the units to return values in
 *  -width  :- Width of the device surface
 *  -height :- Height of the device surface
 *
 * Units:
 *  -0 or GIZA_UNITS_NORMALIZED :- normalised device units
 *  -1 or GIZA_UNITS_INCHES     :- inches
 *  -2 or GIZA_UNITS_MM         :- mm
 *  -3 or GIZA_UNITS_PIXELS     :- pixels
 *  -5 or GIZA_UNITS_DEVICE     :- device units (pixels or points)
 *  -default                    :- cm
 */
void
giza_get_paper_size (int units, double *width, double *height)
{
  if (!_giza_check_device_ready ("giza_get_paper_size"))
    {
      *width  = 1.;
      *height = 1.;
      return;
    }

  /* Interactive drivers sync window size here so paper-size queries (e.g.
   * splash plot_qvsz in setpage2) see the current dimensions. */
  _giza_prepare_interactive_draw ();

  switch(units)
     {
     case GIZA_UNITS_MM:
       *width  = ((double) Dev[id].width ) / Dev[id].deviceUnitsPermm;
       *height = ((double) Dev[id].height) / Dev[id].deviceUnitsPermm;
       break;
     case GIZA_UNITS_INCHES:
       *width  = (((double) Dev[id].width ) / Dev[id].deviceUnitsPermm) / 25.4;
       *height = (((double) Dev[id].height) / Dev[id].deviceUnitsPermm) / 25.4;
       break;
     case GIZA_UNITS_NORMALIZED:
       *width  = 1.;
       *height = 1.;
       break;
     case GIZA_UNITS_PIXELS:
       *width  = ((double) Dev[id].width ) / Dev[id].deviceUnitsPerPixel;
       *height = ((double) Dev[id].height) / Dev[id].deviceUnitsPerPixel;
       break;
     case GIZA_UNITS_DEVICE:
       *width  = (double) Dev[id].width;
       *height = (double) Dev[id].height;
       break;
     default:
       *width  = 0.1 * ((double) Dev[id].width ) / Dev[id].deviceUnitsPermm;
       *height = 0.1 * ((double) Dev[id].height) / Dev[id].deviceUnitsPermm;
       break;
     }
}

void
giza_get_paper_size_float (int units, float *width, float *height)
{
  double dwidth, dheight;
  giza_get_paper_size (units, &dwidth, &dheight);
  *width  = (float) dwidth;
  *height = (float) dheight;
}
