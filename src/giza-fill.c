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
#include "giza-drawing-private.h"
#include "giza-io-private.h"
#include "giza-line-style-private.h"
#include "giza-stroke-private.h"
#include "giza-transforms-private.h"
#include "giza-fill-private.h"
#include "giza-colour-private.h"
#include <giza.h>
#include <math.h>

/**
 * Settings: giza_set_fill
 *
 * Synopsis: Sets the current fill style.
 *
 * Input:
 *  -fs :- the new fill style
 *
 * Fill Styles:
 *  -1 or GIZA_FILL_SOLID       :- solid
 *  -2 or GIZA_FILL_HOLLOW      :- hollow
 *  -3 or GIZA_FILL_HATCH       :- hatch
 *  -4 or GIZA_FILL_CROSSHATCH  :- crosshatch
 */
void
giza_set_fill (int fs)
{
  if (!_giza_check_device_ready ("giza_set_fill"))
    return;
  if (fs < 1 || fs > GIZA_MAX_FILL_STYLES)
    {
      _giza_warning ("giza_set_fill", "Invalid fill style, fill style set to hollow");
      fs = GIZA_FILL_HOLLOW;
    }

  Dev[id].fs = fs;
}

/**
 * Settings: giza_get_fill
 *
 * Synopsis: Query the current fill style.
 *
 * Input:
 *  -fs :- gets set to the current fill style.
 */
void
giza_get_fill (int *fs)
{
  if (!_giza_check_device_ready ("giza_get_fill"))
    return;

  *fs = Dev[id].fs;
}

void
_giza_init_fill (void)
{
  Dev[id].fs = GIZA_FILL_SOLID;
  Dev[id].hatch_angle = 45.;
  Dev[id].hatch_spacing = 1.;
  Dev[id].hatch_phase = 0.;
}

/**
 * Adds a family of parallel lines to the current path, which cross all of a rectangle in the
 * units of the device.
 *
 * As in pghtch.f they are counted from a line through the zero of the world coordinates,
 * moved to its left by the phase, so that the lines of shapes next to each other meet.
 */
static void
_giza_add_hatching (double x1, double y1, double x2, double y2, double angle, double spacing)
{
  const double xcorner[] = { x1, x2, x1, x2 }, ycorner[] = { y1, y1, y2, y2 };
  const double dx = cos (angle * GIZA_DEG_TO_RAD), dy = -sin (angle * GIZA_DEG_TO_RAD);
  double xzero = 0., yzero = 0.;
  double left = HUGE_VAL, right = -HUGE_VAL; /* in distances between lines */
  double start = HUGE_VAL, end = -HUGE_VAL;  /* along the lines */
  int i, nlines;

  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_user_to_device (Dev[id].context, &xzero, &yzero);
  _giza_set_trans (GIZA_TRANS_IDEN);

  for (i = 0; i < 4; i++)
    {
      const double x = xcorner[i] - xzero, y = ycorner[i] - yzero;
      const double n = (x * dy - y * dx) / spacing - Dev[id].hatch_phase;

      left = fmin (left, n);
      right = fmax (right, n);
      start = fmin (start, x * dx + y * dy);
      end = fmax (end, x * dx + y * dy);
    }

  left = ceil (left);
  nlines = (int) (floor (right) - left) + 1;
  for (i = 0; i < nlines; i++)
    {
      const double distance = (left + i + Dev[id].hatch_phase) * spacing;
      const double x = xzero + distance * dy, y = yzero - distance * dx;

      cairo_move_to (Dev[id].context, x + start * dx, y + start * dy);
      cairo_line_to (Dev[id].context, x + end * dx, y + end * dy);
    }
}

/**
 * Hatches the current path in the current color. What is between the lines is not drawn,
 * and a negative distance between them gives none, as in pghtch.f.
 */
static void
_giza_hatch (double spacing, double line_width)
{
  double x1, y1, x2, y2;
  cairo_path_t *outline;

  if (spacing <= 0.)
    {
      cairo_new_path (Dev[id].context);
      return;
    }

  cairo_save (Dev[id].context);
  /* the lines go across the fill area, and are only drawn inside of it */
  outline = cairo_copy_path (Dev[id].context);
  _giza_clip_limits_inside_path (&x1, &y1, &x2, &y2);
  cairo_new_path (Dev[id].context);
  _giza_add_hatching (x1, y1, x2, y2, Dev[id].hatch_angle, spacing);
  if (Dev[id].fs == GIZA_FILL_CROSSHATCH)
    _giza_add_hatching (x1, y1, x2, y2, Dev[id].hatch_angle + 90., spacing);

  _giza_set_source (Dev[id].ci);
  cairo_set_line_width (Dev[id].context, line_width);
  _giza_ink_stroke_inside (outline);
  cairo_path_destroy (outline);
  cairo_restore (Dev[id].context);
}

/**
 * Fills the currently drawn path.
 */
void
_giza_fill (void)
{
  if(!_giza_check_device_ready ("_giza_fill"))
     return;

  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_IDEN);

  double hatch_size;
  double lw;

  switch (Dev[id].fs)
    {
    case GIZA_FILL_CROSSHATCH:
    case GIZA_FILL_HATCH:
      /* For hatched pattern we must initialise
       * the pattern every time fill is called,
       * because the hatching needs to be done
       * with the current colour index
       */
      if (Dev[id].page.units_per_inch > 0.)
        {
          /* as pghtch.f: a spacing of 1 is 1/100 of the smaller side of the
           * view surface, and the lines have the current width */
          hatch_size = 0.01 * Dev[id].hatch_spacing
            * MIN (Dev[id].panelwidth, Dev[id].panelheight);
          lw = _giza_line_thickness (Dev[id].lw);
        }
      else
        {
          hatch_size = (int) (8.*Dev[id].hatch_spacing);
          if (hatch_size < 1. && Dev[id].hatch_spacing > 0.)
            hatch_size = 1.;
          lw = 1.5;
        }
      _giza_hatch (hatch_size, lw);
      break;
    case GIZA_FILL_SOLID:
      _giza_ink_fill (0);
      break;
    case GIZA_FILL_HOLLOW:
      _giza_stroke ();
      break;
    default:
      _giza_warning ("_giza_fill", "Invalid fill style");
      _giza_stroke ();
      break;
    }

  _giza_set_trans (oldTrans);
}

/**
 * Fills the current path with the current color, whatever the fill style is. The path
 * is made of polygons, and is not a rectangle.
 *
 * pndriv.c cannot fill them. If any part of them is in the viewport, grfa.f does it with
 * lines, for which it changes the line style and sets it again.
 */
void
_giza_fill_solid_polygon (void)
{
  double x1 = 0., y1 = 0., x2 = 0., y2 = 0.;

  if (Dev[id].page.raster && Dev[id].ls != GIZA_LS_SOLID)
    _giza_clip_limits_inside_path (&x1, &y1, &x2, &y2);
  _giza_ink_fill (0);
  if (x1 < x2 && y1 < y2)
    _giza_restart_dashes ();
}

/**
 * Fills the current path, which is a polygon and not a rectangle, in the current fill
 * style
 */
void
_giza_fill_polygon (void)
{
  if (Dev[id].fs == GIZA_FILL_SOLID)
    _giza_fill_solid_polygon ();
  else
    _giza_fill ();
}

/**
 * Settings: giza_set_hatching_style
 *
 * Synopsis: Sets the hatching style when using GIZA_FILL_HATCH
 *
 * Input:
 *  -angle   :- the angle of the hatching pattern with respect to the horizontal
 *  -spacing :- the line spacing, in units of the default (1.0)
 *  -phase   :- a number between 0.0 and 1.0: how far the lines are moved to their left,
 *              as a fraction of the line spacing. With a phase of 0 one of them goes
 *              through the zero of the world coordinates.
 *
 * See Also: giza_fill, giza_get_hatching_style
 */
void
giza_set_hatching_style (double angle, double spacing, double phase)
{
  if(!_giza_check_device_ready ("giza_set_hatching_style"))
     return;

  /* pgshs.f */
  if (_giza_equal (spacing, 0.))
    {
      _giza_warning ("giza_set_hatching_style", "The line spacing is zero, using 1");
      spacing = 1.;
    }
  if (phase < 0. || phase > 1.)
    _giza_warning ("giza_set_hatching_style", "The phase is not between 0 and 1");

  Dev[id].hatch_angle   = angle;
  Dev[id].hatch_spacing = spacing;
  Dev[id].hatch_phase   = phase;
}

/**
 * Settings: giza_set_hatching_style_float
 *
 * Synopsis: Same as giza_set_hatching_style, but takes floats
 *
 */
void
giza_set_hatching_style_float (float angle, float spacing, float phase)
{
  giza_set_hatching_style((double) angle, (double) spacing, (double) phase);
}

/**
 * Settings: giza_get_hatching_style
 *
 * Synopsis: Queries the current hatching style wgen using GIZA_FILL_HATCH
 *
 * Output:
 *  -angle   :- the angle of the hatching pattern with respect to the horizontal
 *  -spacing :- the line spacing, in units of the default (1.0)
 *  -phase   :- how far the lines are moved to their left, as a fraction of the line
 *              spacing
 *
 * See Also: giza_fill, giza_set_hatching_style
 */
void
giza_get_hatching_style (double *angle, double *spacing, double *phase)
{
  if(!_giza_check_device_ready ("giza_get_hatching_style"))
     return;

  *angle   = Dev[id].hatch_angle;
  *spacing = Dev[id].hatch_spacing;
  *phase   = Dev[id].hatch_phase;
}

/**
 * Settings: giza_get_hatching_style_float
 *
 * Synopsis: Same as giza_get_hatching_style, but takes floats
 *
 */
void
giza_get_hatching_style_float (float *angle, float *spacing, float *phase)
{
  double dangle,dspacing,dphase;
  giza_get_hatching_style(&dangle, &dspacing, &dphase);
  *angle   = (float) dangle;
  *spacing = (float) dspacing;
  *phase   = (float) dphase;
}
