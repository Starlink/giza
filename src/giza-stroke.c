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
#include "giza-pen-private.h"
#include "giza-stroke-private.h"
#include <giza.h>
#include <math.h>

/* A line with more pieces than this is drawn part by part, in squares or in bands of whole
 * rows. These are the sides of a square, the height of a band, and a width that no picture
 * has, all in pixels. */
#define LONG_LINE 2000
#define SQUARE_SIZE 64.
#define BAND_HEIGHT 16.
#define WHOLE_ROW 65536.

/**
 * Whether the line of a path can be drawn part by part: it is solid, in one opaque
 * color, and has only straight pieces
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

/* The most that a line, with its ends and corners, reaches from the points that it joins, in
 * pixels. The matrix of the context is that of its pen. */
static double
_giza_line_reach (cairo_t *context)
{
  cairo_matrix_t matrix;

  cairo_get_matrix (context, &matrix);
  return cairo_get_line_width (context) / 2.
    * (hypot (matrix.xx, matrix.yx) + hypot (matrix.xy, matrix.yy));
}

/**
 * Strokes the part of a line that is in the rectangle of pixels at (left, top). The path
 * is in pixels, and the matrix of the context is that of the pen.
 */
static void
_giza_stroke_part (cairo_t *context, const cairo_path_t *path, double left, double top,
                   double width, double height)
{
  const double margin = _giza_line_reach (context) + 1.;
  const double x1 = left - margin, x2 = left + width + margin;
  const double y1 = top - margin, y2 = top + height + margin;
  double xlast = 0., ylast = 0.;
  cairo_matrix_t matrix;
  int i, joined = 0;

  cairo_save (context);
  cairo_get_matrix (context, &matrix);
  cairo_identity_matrix (context);
  cairo_new_path (context);
  cairo_rectangle (context, left, top, width, height);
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

  cairo_set_matrix (context, &matrix);
  cairo_stroke (context);
  cairo_restore (context);
}

/**
 * Strokes the current path on the pixels of an image, part by part if it is a long line.
 *
 * The time that cairo needs for a line with round corners grows much faster than
 * the number of its pieces that cross a row of pixels. A part is crossed by a
 * few of them. As the parts do not overlap, each pixel is drawn once, which would not
 * be so if the line were cut into shorter ones.
 */
static void
_giza_stroke_in_parts (cairo_t *context, double width, double height)
{
  cairo_matrix_t matrix;
  cairo_path_t *path;

  cairo_get_matrix (context, &matrix);
  cairo_identity_matrix (context);
  path = cairo_copy_path (context);

  if (_giza_can_divide (context, path))
    {
      double x1, y1, x2, y2, left, top;

      cairo_clip_extents (context, &x1, &y1, &x2, &y2);
      cairo_set_matrix (context, &matrix);
      for (top = floor (y1 / height) * height; top < y2; top += height)
        for (left = floor (x1 / width) * width; left < x2; left += width)
          _giza_stroke_part (context, path, left, top, width, height);
      cairo_new_path (context);
    }
  else
    {
      cairo_set_matrix (context, &matrix);
      cairo_stroke (context);
    }
  cairo_path_destroy (path);
}

/* Strokes the current path on the pixels of an image, square by square if it is a long line */
static void
_giza_stroke_pixels (cairo_t *context)
{
  _giza_stroke_in_parts (context, SQUARE_SIZE, SQUARE_SIZE);
}

/**
 * Strokes the current path on the pixels of an image. The picture is that of cairo_stroke if the
 * clip is one rectangle, but a long line takes much less time.
 *
 * It is equal as a band has whole rows of pixels: what crosses a row decides how cairo rounds
 * the pixels in it. In a square a few of them can differ by 1 or 2 of 255.
 */
void
_giza_stroke_rows (cairo_t *context)
{
  _giza_stroke_in_parts (context, WHOLE_ROW, BAND_HEIGHT);
}

/* Strokes the current path */
static void
_giza_stroke_path (void)
{
  if (Dev[id].page.raster && !Dev[id].page.listed)
    _giza_stroke_pixels (Dev[id].context);
  else
    _giza_ink_stroke (0);
}

/* Where a point is outside of a box, as in grclip.f. 0 is inside. */
#define BEFORE_X1 1
#define AFTER_X2 2
#define BEFORE_Y1 4
#define AFTER_Y2 8

static int
_giza_outside (const giza_box_t *box, double x, double y)
{
  return (x < box->x1 ? BEFORE_X1 : x > box->x2 ? AFTER_X2 : 0)
    + (y < box->y1 ? BEFORE_Y1 : y > box->y2 ? AFTER_Y2 : 0);
}

/**
 * Cuts a straight line at the edges of a box, as grclpl.f does. Returns whether any of
 * it is inside.
 */
static int
_giza_cut_line (const giza_box_t *box, double *x1, double *y1, double *x2, double *y2)
{
  int outside1 = _giza_outside (box, *x1, *y1);
  int outside2 = _giza_outside (box, *x2, *y2);

  while (outside1 || outside2)
    {
      const int outside = outside1 ? outside1 : outside2;
      double x, y;

      if (outside1 & outside2)
        return 0;

      if (outside & (BEFORE_X1 | AFTER_X2))
        {
          x = outside & BEFORE_X1 ? box->x1 : box->x2;
          y = *y1 + (*y2 - *y1) * (x - *x1) / (*x2 - *x1);
        }
      else
        {
          y = outside & BEFORE_Y1 ? box->y1 : box->y2;
          x = *x1 + (*x2 - *x1) * (y - *y1) / (*y2 - *y1);
        }

      if (outside1)
        {
          *x1 = x;
          *y1 = y;
          outside1 = _giza_outside (box, x, y);
        }
      else
        {
          *x2 = x;
          *y2 = y;
          outside2 = _giza_outside (box, x, y);
        }
    }
  return 1;
}

/* Strokes the current path, which has the given length and no gaps. It goes on in the
 * pattern where the last line stopped, and so does the next one. */
static void
_giza_stroke_connected (double length)
{
  if (length > 0.)
    {
      _giza_stroke_path ();
      _giza_advance_dashes (length);
      _giza_keep_end_of_dashes ();
      _giza_set_line_style ((int) Dev[id].ls, Dev[id].context);
    }
  cairo_new_path (Dev[id].context);
}

/**
 * Strokes the current path with the dashes of PGPLOT's pages.
 *
 * Cairo would start the pattern again at each move of the pen, and would count what is
 * outside of the clip. As in grlin0.f and grlin1.f the pattern goes on over a move, and
 * only what is inside counts. So what is inside is stroked, one connected line at a
 * time.
 *
 * The last side of a rectangle is a line of its own. Cairo would write the whole to
 * PostScript and PDF files as a rectangle, and the dashes would start in the corner that
 * it chooses.
 */
static void
_giza_stroke_dashes (void)
{
  cairo_t *context = Dev[id].context;
  const giza_box_t box = Dev[id].clip_box;
  cairo_path_t *path = cairo_copy_path_flat (context);
  double xstart = 0., ystart = 0., x = 0., y = 0., length = 0.;
  double xfirst = 0., yfirst = 0., xlast = 0., ylast = 0.;
  int i, slanted = 0;

  cairo_new_path (context);
  for (i = 0; i < path->num_data; i += path->data[i].header.length)
    {
      const cairo_path_data_t *data = &path->data[i];
      double x1 = x, y1 = y, x2, y2;

      if (data->header.type == CAIRO_PATH_MOVE_TO)
        {
          xstart = x = data[1].point.x;
          ystart = y = data[1].point.y;
          continue;
        }

      /* a path is closed by a line to where it started */
      x = data->header.type == CAIRO_PATH_CLOSE_PATH ? xstart : data[1].point.x;
      y = data->header.type == CAIRO_PATH_CLOSE_PATH ? ystart : data[1].point.y;
      x2 = x;
      y2 = y;
      if (box.x1 >= box.x2 || box.y1 >= box.y2 || !_giza_cut_line (&box, &x1, &y1, &x2, &y2)
          || (x1 == x2 && y1 == y2))
        continue;

      slanted |= x1 != x2 && y1 != y2;
      if (length <= 0. || x1 != xlast || y1 != ylast
          || (!slanted && x2 == xfirst && y2 == yfirst))
        {
          _giza_stroke_connected (length);
          length = 0.;
          slanted = x1 != x2 && y1 != y2;
          xfirst = x1;
          yfirst = y1;
          cairo_move_to (context, x1, y1);
        }
      cairo_line_to (context, x2, y2);
      length += hypot (x2 - x1, y2 - y1);
      xlast = x2;
      ylast = y2;
    }
  _giza_stroke_connected (length);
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

  /* as in grlin0.f, whatever part of the line is in the viewport */
  _giza_put_pen_at_end_of_path ();

  /* set the line style in case there has been a change in character
     height or line width */
  _giza_set_line_style ((int) Dev[id].ls, Dev[id].context);

  /* after an error there is no path to take apart */
  if (Dev[id].page.units_per_inch > 0. && cairo_get_dash_count (Dev[id].context) > 0
      && cairo_status (Dev[id].context) == CAIRO_STATUS_SUCCESS)
    _giza_stroke_dashes ();
  else
    _giza_stroke_path ();
  _giza_set_trans (oldTrans);
}
