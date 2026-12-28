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

#include "giza-transforms-private.h"
#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-line-style-private.h"
#include "giza-stroke-private.h"
#include <giza.h>
#include <math.h>

/* A line with more pieces than this is drawn square by square, and the length
 * of the side of a square in pixels */
#define LONG_LINE 2000
#define SQUARE_SIZE 64.

/**
 * Whether the line of the current path, in pixels, can be drawn square by
 * square: it is solid, in one opaque color, and has only straight pieces
 */
static int
_giza_can_divide (cairo_t *context, const cairo_path_t *path)
{
  double red, green, blue, alpha;
  int i, npieces = 0;

  if (path->status != CAIRO_STATUS_SUCCESS || path->num_data <= 2 * LONG_LINE)
    return 0;
  for (i = 0; i < path->num_data; i += path->data[i].header.length)
    {
      if (path->data[i].header.type == CAIRO_PATH_LINE_TO)
        npieces++;
      else if (path->data[i].header.type != CAIRO_PATH_MOVE_TO)
        return 0;
    }

  return npieces > LONG_LINE && cairo_get_dash_count (context) == 0
    && cairo_get_line_join (context) == CAIRO_LINE_JOIN_ROUND
    && cairo_get_operator (context) == CAIRO_OPERATOR_OVER
    && cairo_pattern_get_rgba (cairo_get_source (context), &red, &green, &blue,
                               &alpha) == CAIRO_STATUS_SUCCESS
    && alpha == 1.;
}

/**
 * Strokes the part of a line that is in the square of pixels at (left, top)
 */
static void
_giza_stroke_square (cairo_t *context, const cairo_path_t *path,
                     double left, double top)
{
  /* a line, with its ends and corners, is less than its width from the points
   * that it joins */
  const double margin = cairo_get_line_width (context) + 1.;
  const double x1 = left - margin, x2 = left + SQUARE_SIZE + margin;
  const double y1 = top - margin, y2 = top + SQUARE_SIZE + margin;
  double xlast = 0., ylast = 0.;
  int i, joined = 0;

  cairo_save (context);
  cairo_new_path (context);
  cairo_rectangle (context, left, top, SQUARE_SIZE, SQUARE_SIZE);
  cairo_clip (context);

  for (i = 0; i < path->num_data; i += path->data[i].header.length)
    {
      const double x = path->data[i + 1].point.x, y = path->data[i + 1].point.y;

      if (path->data[i].header.type == CAIRO_PATH_MOVE_TO
          || (x < x1 && xlast < x1) || (x > x2 && xlast > x2)
          || (y < y1 && ylast < y1) || (y > y2 && ylast > y2))
        {
          joined = 0;
        }
      else
        {
          if (!joined)
            cairo_move_to (context, xlast, ylast);
          cairo_line_to (context, x, y);
          joined = 1;
        }
      xlast = x;
      ylast = y;
    }

  cairo_stroke (context);
  cairo_restore (context);
}

/**
 * Strokes the current path on pixels, square by square if it is a long line.
 *
 * The time that cairo needs for a line with round corners grows much faster than
 * the number of its pieces that cross a row of pixels. A square is crossed by a
 * few of them. As the squares do not overlap, each pixel is drawn once and has
 * the value that it has if the whole line is stroked, which would not be so if
 * the line were cut into shorter ones.
 */
static void
_giza_stroke_pixels (cairo_t *context)
{
  cairo_path_t *path = cairo_copy_path (context);

  if (_giza_can_divide (context, path))
    {
      double x1, y1, x2, y2, left, top;

      cairo_clip_extents (context, &x1, &y1, &x2, &y2);
      for (top = floor (y1 / SQUARE_SIZE) * SQUARE_SIZE; top < y2; top += SQUARE_SIZE)
        for (left = floor (x1 / SQUARE_SIZE) * SQUARE_SIZE; left < x2; left += SQUARE_SIZE)
          _giza_stroke_square (context, path, left, top);
      cairo_new_path (context);
    }
  else
    {
      cairo_stroke (context);
    }
  cairo_path_destroy (path);
}

/**
 * An internal function to ensure line width
 * is are honoured for all strokes.
 */
void
_giza_stroke (void)
{
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_IDEN);

  /* set the line style in case there has been a change in character
     height or line width */
  int ls;
  giza_get_line_style (&ls);
  giza_set_line_style (ls);

  if (Dev[id].page.raster)
    _giza_stroke_pixels (Dev[id].context);
  else
    _giza_ink_stroke (0);
  _giza_set_trans (oldTrans);
}
