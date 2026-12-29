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
#include "giza-drivers-private.h"
#include "giza-band-private.h"
#include "giza-line-style-private.h"
#include <giza.h>
#include <math.h>

/* storage of band settings, this is declared extern in the header file */
giza_band_t Band;

/**
 * Interactive: giza_band
 *
 * Synopsis: Returns the cursor position and character typed by the user
 * relative to an anchor point
 *
 * Input:
 *  -mode     :- selects the type of shape to draw during input
 *  -moveCurs :- if 1 the cursor is moved to (x, y),
 *               if 0 the cursor is not moved.
 *  -xanc     :- the x-coord of the anchor point.
 *  -yanc     :- the y-coord of the anchor point.
 *  -x        :- Gets set to the x position of the cursor.
 *  -y        :- Gets set to the y position of the cursor.
 *  -ch       :- Gets set to the character pressed by the user.
 *
 * Return:
 *  -1 :- The device has no cursor, or the user has closed the window
 *  -0 :- The call was successful
 *
 * Modes:
 *  -0 or GIZA_BAND_NONE      :- None, behaves like giza_get_key_press
 *  -1 or GIZA_BAND_LINE      :- Straight line drawn from anchor point
 *  -2 or GIZA_BAND_RECTANGLE :- Hollow rectangle
 *  -3 or GIZA_BAND_HORZLINES :- Two horizontal lines
 *  -4 or GIZA_BAND_VERTLINES :- Two vertical lines
 *  -5 or GIZA_BAND_HORZLINE  :- Single horizontal line, ignores anchor point
 *  -6 or GIZA_BAND_VERTLINE  :- Single vertical lines, ignores anchor point
 *  -7 or GIZA_BAND_CROSSHAIR :- Cross hair, ignores anchor point
 *  -8 or GIZA_BAND_CIRCLE    :- Circle centred on anchor point
 *
 * See Also: giza_get_key_press
 */
int
giza_band (int mode, int moveCurs, double xanc, double yanc, double *x, double *y, char *ch)
{
  if(!_giza_check_device_ready ("giza_band"))
    return 1;

  if (mode < 0 || mode > GIZA_MAX_BAND_MODES)
    {
      _giza_error("giza_band","Invalid band mode selected");
      return 2;
    }
  double xanca[1],yanca[1];
  xanca[0] = xanc;
  yanca[0] = yanc;
  return _giza_get_key_press (mode, moveCurs, 1, xanca, yanca, x, y, ch);
}

/**
 * Interactive: giza_band_float
 *
 * Synopsis: Same functionality as giza_band, but uses floats.
 *
 * See Also: giza_band
 */
int
giza_band_float (int mode, int moveCurs, float xanc, float yanc, float *x, float *y, char *ch)
{
  int failed;
  double dx = moveCurs ? *x : 0., dy = moveCurs ? *y : 0.;

  failed = giza_band (mode, moveCurs, (double) xanc, (double) yanc, &dx, &dy, ch);
  if (failed)
    return failed;
  *x = (float) dx;
  *y = (float) dy;

  return 0;
}

/* Gets the line width of a context, and the dashes that _giza_set_line_style gave it */
static void
_giza_get_band_pen (cairo_t *context, giza_band_shape_t *shape)
{
  shape->line_width = cairo_get_line_width (context);
  shape->ndashes = cairo_get_dash_count (context);
  cairo_get_dash (context, shape->dashes, &shape->dash_offset);
}

/**
 * Gives a context the line style and the line width of bands
 */
void
_giza_set_band_pen (cairo_t *context)
{
  _giza_set_line_style (Band.ls, context);
  cairo_set_line_width (context, Band.lw * Dev[id].deviceUnitsPermm * 0.25);
}

/* The current foreground colour, as in PGPLOT */
static void
_giza_get_band_colour (giza_band_shape_t *shape)
{
  int colour;

  giza_get_colour_index (&colour);
  giza_get_colour_representation (colour, &shape->colour[0], &shape->colour[1],
                                  &shape->colour[2]);
}

/**
 * Describes a band that another program draws, but for its anchor points and the size of the
 * area
 */
void
_giza_describe_band (int mode, giza_band_shape_t *shape)
{
  cairo_t *context = cairo_create (Dev[id].surface);

  shape->mode = mode;
  _giza_get_band_colour (shape);
  _giza_set_band_pen (context);
  _giza_get_band_pen (context, shape);
  cairo_destroy (context);
}

/* Adds a horizontal line across the area of a band to the path */
static void
_giza_add_horizontal (cairo_t *context, const giza_band_shape_t *shape, double y)
{
  cairo_move_to (context, 0., y);
  cairo_line_to (context, shape->width, y);
}

/* Adds a vertical line across the area of a band to the path */
static void
_giza_add_vertical (cairo_t *context, const giza_band_shape_t *shape, double x)
{
  cairo_move_to (context, x, 0.);
  cairo_line_to (context, x, shape->height);
}

/* Fills the current path, so that what is under it can be seen, and draws its outline. The
 * outline of a line through points has no last side. */
static void
_giza_draw_area (cairo_t *context, const giza_band_shape_t *shape, const double fill[3])
{
  cairo_set_source_rgba (context, fill[0], fill[1], fill[2], 0.2);
  cairo_fill_preserve (context);
  cairo_set_source_rgba (context, shape->colour[0], shape->colour[1], shape->colour[2], 1.);
  cairo_stroke (context);
}

/**
 * Draws a band for a position of the cursor. The context keeps the pen of the band.
 */
void
_giza_draw_band (cairo_t *context, const giza_band_shape_t *shape, double x, double y)
{
  static const double white[3] = { 1., 1., 1. };
  double xanc, yanc;
  int i;

  if (shape->mode <= 0 || shape->mode > GIZA_MAX_BAND_MODES || shape->nanchors <= 0)
    return;
  xanc = shape->x[shape->nanchors - 1];
  yanc = shape->y[shape->nanchors - 1];

  cairo_set_line_width (context, shape->line_width);
  cairo_set_dash (context, shape->dashes, shape->ndashes, shape->dash_offset);
  cairo_set_source_rgba (context, shape->colour[0], shape->colour[1], shape->colour[2], 1.);
  cairo_new_path (context);

  switch (shape->mode)
    {
    case GIZA_BAND_LINE:
      for (i = 0; i < shape->nanchors; i++)
        cairo_line_to (context, shape->x[i], shape->y[i]);
      cairo_line_to (context, x, y);
      _giza_draw_area (context, shape, shape->colour);
      break;
    case GIZA_BAND_RECTANGLE:
      cairo_rectangle (context, xanc, yanc, x - xanc, y - yanc);
      _giza_draw_area (context, shape, white);
      break;
    case GIZA_BAND_HORZLINES:
      _giza_add_horizontal (context, shape, yanc);
      _giza_add_horizontal (context, shape, y);
      cairo_stroke (context);
      break;
    case GIZA_BAND_VERTLINES:
      _giza_add_vertical (context, shape, xanc);
      _giza_add_vertical (context, shape, x);
      cairo_stroke (context);
      break;
    case GIZA_BAND_HORZLINE:
      _giza_add_horizontal (context, shape, y);
      cairo_stroke (context);
      break;
    case GIZA_BAND_VERTLINE:
      _giza_add_vertical (context, shape, x);
      cairo_stroke (context);
      break;
    case GIZA_BAND_CROSSHAIR:
      _giza_add_horizontal (context, shape, y);
      _giza_add_vertical (context, shape, x);
      cairo_stroke (context);
      break;
    case GIZA_BAND_CIRCLE:
      cairo_arc (context, xanc, yanc, sqrt ((x - xanc) * (x - xanc) + (y - yanc) * (y - yanc)),
                 0., 2 * M_PI);
      _giza_draw_area (context, shape, white);
      break;
    }
}

/*
 * Draws over the old band and draws the new one.
 */
void
_giza_refresh_band (int mode, int nanc, const int *xanc, const int *yanc, int x2, int y2)
{
  if (mode <= 0 || mode > GIZA_MAX_BAND_MODES) return;
  if (nanc <= 0) return;

  giza_band_shape_t shape;
  double xanchor[nanc], yanchor[nanc];
  int i;

  for (i = 0; i < nanc; i++)
    {
      xanchor[i] = xanc[i];
      yanchor[i] = yanc[i];
    }
  shape.mode = mode;
  shape.nanchors = nanc;
  shape.x = xanchor;
  shape.y = yanchor;
  _giza_get_band_colour (&shape);
  _giza_get_band_pen (Band.box, &shape);
  shape.width = Band.maxWidth;
  shape.height = Band.maxHeight;

  /* Draw over the old band */
  cairo_paint (Band.restore);
  giza_flush_device();

  _giza_draw_band (Band.box, &shape, x2, y2);
}

/*
 * Cleans up the stuff associated with the band
 */
void
_giza_destroy_band (int mode)
{
  if (mode == 0) return;

  /* Free memory */
  cairo_destroy (Band.restore);
  cairo_destroy (Band.box);
  cairo_surface_destroy (Band.onscreen);

  /* remove the last band */
  giza_flush_device ();
}
