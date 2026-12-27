/* giza - a scientific plotting library built on cairo
 *
 * Copyright (c) 2010      James Wetter and Daniel Price
 * Copyright (c) 2010-2014 Daniel Price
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
#include "giza-drivers-private.h"
#include "giza-viewport-private.h"
#include "giza-io-private.h"
#include "giza-transforms-private.h"
#include "giza-window-private.h"
#include <giza.h>
#include <stddef.h>
#include <stdio.h>

/* The viewport of the current panel, in normalised coordinates of the whole
 * surface */
static void
_giza_viewport_rectangle (double *x, double *y, double *width, double *height)
{
  const double x0 = (Dev[id].ix - 1)*Dev[id].panelwidth/Dev[id].width;
  const double y0 = (Dev[id].ny - Dev[id].iy)*Dev[id].panelheight/Dev[id].height;
  const double xfac = Dev[id].panelwidth/Dev[id].width;
  const double yfac = Dev[id].panelheight/Dev[id].height;

  *x = Dev[id].VP.xmin*xfac + x0;
  *y = Dev[id].VP.ymin*yfac + y0;
  *width = (Dev[id].VP.xmax - Dev[id].VP.xmin)*xfac;
  *height = (Dev[id].VP.ymax - Dev[id].VP.ymin)*yfac;
}

/**
 * Clips to the viewport as it is stored, and places the window in it. That is needed
 * whenever the place of the viewport on the surface has changed.
 */
void
_giza_apply_viewport (void)
{
  /* defer cairo clipping until an external context is bound */
  if (Dev[id].type == GIZA_DEVICE_CAIRO && Dev[id].context == NULL)
    {
      giza_set_window (Dev[id].Win.xmin, Dev[id].Win.xmax,
                       Dev[id].Win.ymin, Dev[id].Win.ymax);
      return;
    }

  _giza_set_trans (GIZA_TRANS_NORM);
  cairo_reset_clip (Dev[id].context);

  cairo_new_path (Dev[id].context);

  int clip;
  giza_get_clipping(&clip);
  if (clip)
    {
      double x, y, width, height;

      _giza_viewport_rectangle (&x, &y, &width, &height);
      cairo_rectangle (Dev[id].context, x, y, width, height);
      cairo_clip (Dev[id].context);
    }

  giza_set_window(Dev[id].Win.xmin,Dev[id].Win.xmax,
                  Dev[id].Win.ymin,Dev[id].Win.ymax);
}

/**
 * Settings: giza_set_viewport
 *
 * Synopsis: Changes the size and position of the viewport, all arguments are in
 * normalised device coordinates. The viewport is the region of the
 * device that can be drawn to.
 *
 * Input:
 *  -xleft    :- The x coordinate of the left edge of the viewport
 *  -xright   :- The x coordinate of the right edge of the viewport
 *  -ybottom  :- The y coordinate of the bottom edge of the viewport
 *  -ytop     :- The y coordinate of the top edge of the viewport
 */
void
giza_set_viewport (double xleft, double xright, double ybottom, double ytop)
{
  double xmin, xmax, ymin, ymax;
  if (!_giza_check_device_open ("giza_set_viewport"))
    return;

  /* sync interactive window size before viewport math (see giza_get_paper_size) */
  _giza_prepare_interactive_draw ();

  if (_giza_equal(xleft,xright) || _giza_equal(ybottom,ytop))
    {
      printf("giza_viewport: xmin %f xmax %f ymin %f ymax %f \n",xleft,xright,ybottom,ytop);
      _giza_warning ("giza_set_viewport", "Invalid arguments, using default viewport");

      _giza_get_default_viewport(&Dev[id].VP.xmin,&Dev[id].VP.xmax,&Dev[id].VP.ymin,&Dev[id].VP.ymax);

      xmin = Dev[id].VP.xmin;
      xmax = Dev[id].VP.xmax;
      ymin = Dev[id].VP.ymin;
      ymax = Dev[id].VP.ymax;

    } else {

      if (xleft > xright)
        {
          xmin = xright;
          xmax = xleft;
        } else {
          xmin = xleft;
          xmax = xright;
        }

      if (ybottom > ytop)
        {
          ymin = ytop;
          ymax = ybottom;
        } else {
          ymin = ybottom;
          ymax = ytop;
        }

      Dev[id].VP.xmin = xmin;
      Dev[id].VP.xmax = xmax;
      Dev[id].VP.ymin = ymin;
      Dev[id].VP.ymax = ymax;

    }

  _giza_apply_viewport ();
}

/**
 * The part of the current device in which a point has to be for its symbol to be
 * drawn on PGPLOT's pages, in the units of the device with y downwards. It is the
 * viewport, or the whole surface if clipping is off, and never goes beyond the
 * surface, as in PGPLOT's grarea.f.
 */
void
_giza_get_clip_limits (double *left, double *right, double *top, double *bottom)
{
  *left = 0.;
  *right = Dev[id].width;
  *top = 0.;
  *bottom = Dev[id].height;

  if (Dev[id].clip)
    {
      const int oldTrans = _giza_get_trans ();
      double x1, y1, x2, y2, width, height;

      _giza_viewport_rectangle (&x1, &y1, &width, &height);
      x2 = x1 + width;
      y2 = y1 + height;
      _giza_set_trans (GIZA_TRANS_NORM);
      cairo_user_to_device (Dev[id].context, &x1, &y1);
      cairo_user_to_device (Dev[id].context, &x2, &y2);
      _giza_set_trans (oldTrans);

      *left = MAX (*left, x1);
      *right = MIN (*right, x2);
      *top = MAX (*top, y2);
      *bottom = MIN (*bottom, y1);
    }
}

/**
 * Settings: giza_set_viewport_float
 *
 * Synopsis: Same functionality as giza_set_viewport but takes floats
 *
 * See Also: giza_set_viewport
 */
void
giza_set_viewport_float (float xleft, float xright, float ybottom, float ytop)
{
  giza_set_viewport ((double) xleft, (double) xright, (double) ybottom, (double) ytop);
}

/**
 * Settings: giza_get_viewport
 *
 * Synopsis: Returns the viewport size and position.
 *
 * Input:
 *  -units :- specify the units to return values in.
 *  -x1    :- set to x-coord of lower-left corner
 *  -x2    :- set to x-coord of upper-right corner
 *  -y1    :- set to y-coord of lower-left corner
 *  -y2    :- set to y-coord of upper-right corner
 *
 * All units are measured from the lower-left corner of the device.
 *
 * Units:
 *  -0 or GIZA_UNITS_NORMALIZED :- normalised device units
 *  -1 or GIZA_UNITS_INCHES     :- inches
 *  -2 or GIZA_UNITS_MM         :- mm
 *  -3 or GIZA_UNITS_PIXELS     :- pixels
 *  -5 or GIZA_UNITS_DEVICE     :- device units (pixels or points)
 *  -default                    :- normalised device units
 */
void
giza_get_viewport (int units, double *x1, double *x2, double *y1, double *y2)
{
  if(!_giza_check_device_open("giza_get_viewport")) {
     *x1 = 0.; *x2 = 1.; *y1 = 0; *y2 = 1.; /* avoid compiler warning */
     return;
  }

  *x1 = (Dev[id].VP.xmin);
  *x2 = (Dev[id].VP.xmax);
  *y1 = (Dev[id].VP.ymin);
  *y2 = (Dev[id].VP.ymax);
  double ymin = *y1;
  double ymax = *y2;

  int oldTrans = _giza_get_trans ();

  switch (units)
    {
    case GIZA_UNITS_NORMALIZED:
      break;
    case GIZA_UNITS_MM:
    case GIZA_UNITS_INCHES:
    case GIZA_UNITS_DEVICE:
    case GIZA_UNITS_PIXELS:
      _giza_set_trans (GIZA_TRANS_NORM);
      cairo_user_to_device (Dev[id].context, x1, &ymin);
      cairo_user_to_device (Dev[id].context, x2, &ymax);
      /* cairo counts y down from the top of the device, but
         the position is wanted from the bottom left corner */
      *y1 = Dev[id].height - ymin;
      *y2 = Dev[id].height - ymax;
      break;
    default:
      _giza_warning ("giza_get_viewport", "Invalid units, using normalised device units.");
      break;
    }

   /* Now convert to mm/inches */
   switch (units)
   {
   case GIZA_UNITS_PIXELS:
      *x1 = *x1 / Dev[id].deviceUnitsPerPixel;
      *x2 = *x2 / Dev[id].deviceUnitsPerPixel;
      *y1 = *y1 / Dev[id].deviceUnitsPerPixel;
      *y2 = *y2 / Dev[id].deviceUnitsPerPixel;
      break;
   case GIZA_UNITS_MM:
      *x1 = *x1 / Dev[id].deviceUnitsPermm;
      *x2 = *x2 / Dev[id].deviceUnitsPermm;
      *y1 = *y1 / Dev[id].deviceUnitsPermm;
      *y2 = *y2 / Dev[id].deviceUnitsPermm;
      break;
   case GIZA_UNITS_INCHES:
      *x1 = *x1 / Dev[id].deviceUnitsPermm / 25.4;
      *x2 = *x2 / Dev[id].deviceUnitsPermm / 25.4;
      *y1 = *y1 / Dev[id].deviceUnitsPermm / 25.4;
      *y2 = *y2 / Dev[id].deviceUnitsPermm / 25.4;
      break;
   default:
     break;
   }

  _giza_set_trans (oldTrans);
}

/**
 * Settings: giza_get_viewport_float
 *
 * Synopsis: Same functionality as giza_get_viewport but uses floats
 *
 * See Also: giza_get_viewport
 */
void
giza_get_viewport_float (int units, float *x1, float *x2, float *y1, float *y2)
{
  double dx1, dx2, dy1,dy2;
  giza_get_viewport (units, &dx1, &dx2, &dy1, &dy2);
  *x1 = (float) dx1;
  *x2 = (float) dx2;
  *y1 = (float) dy1;
  *y2 = (float) dy2;
}

/**
 * Settings: giza_set_viewport_default
 *
 * Synopsis: Sets the viewport to the default settings
 *
 * See Also: giza_set_viewport
 * 
 */
void
giza_set_viewport_default (void)
{
  if(!_giza_check_device_open("giza_set_viewport_default")) return;

  double xmin, xmax, ymin, ymax;
  _giza_get_default_viewport(&xmin,&xmax,&ymin,&ymax);
  giza_set_viewport(xmin,xmax,ymin,ymax);
}

/**
 * Internal routine returning the default viewport size
 */
void
_giza_get_default_viewport (double *xmin, double *xmax, double *ymin, double *ymax)
{
  double xch, ych;
  giza_get_character_size(GIZA_UNITS_NORMALIZED, &xch, &ych);
  /* the margins are equally wide on PGPLOT's pages, as in pgvstd.f */
  if (Dev[id].page.units_per_inch <= 0.)
    xch = ych;
  *xmin = 4.*xch;
  *xmax = *xmin + (1. - 8.*xch);
  *ymin = 4.*ych;
  *ymax = *ymin + (1. - 8.*ych);

}

/**
 * Settings: giza_set_viewport_inches
 *
 * Synopsis: Sets the viewport size in inches
 *
 * See Also: giza_set_viewport
 * 
 */
void
giza_set_viewport_inches (double xleftin, double xrightin, double ybottomin, double ytopin)
{
  double xleft,xright,ybottom,ytop;
  double widthmm, heightmm;
  
  widthmm  = Dev[id].width  / Dev[id].deviceUnitsPermm;
  heightmm = Dev[id].height / Dev[id].deviceUnitsPermm;
  
  xleft   = xleftin   * 25.4 / widthmm;
  xright  = xrightin  * 25.4 / widthmm;
  ybottom = ybottomin * 25.4 / heightmm;
  ytop    = ytopin    * 25.4 / heightmm;

  giza_set_viewport(xleft,xright,ybottom,ytop);

}

/**
 * Settings: giza_set_viewport_inches_float
 *
 * Synopsis: Same as giza_set_viewport_inches but takes floats
 *
 * See Also: giza_set_viewport_inches
 * 
 */
void
giza_set_viewport_inches_float (float xleftin, float xrightin, float ybottomin, float ytopin)
{
  giza_set_viewport_inches ((double) xleftin, (double) xrightin, (double) ybottomin, (double) ytopin);
}
