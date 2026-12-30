/* giza - a scientific plotting library built on cairo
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
 * The pen of PGPLOT's interface. In PGPLOT every routine that draws leaves the pen somewhere:
 * GRXPRE and GRYPRE in grpckg1.inc. PGQPOS returns that place, and PGDRAW goes on from there.
 *
 * It is not the current point of cairo, which giza_draw goes on from. That belongs to the
 * current path, and is gone when a line is drawn, a viewport is set or a page begins.
 *
 * The pen has a place on the page and not in the window, so that it stays there when the
 * window or the viewport changes, and each device has a pen of its own.
 */

#include "giza-private.h"
#include "giza-drivers-private.h"
#include "giza-io-private.h"
#include "giza-pen-private.h"
#include "giza-transforms-private.h"
#include <giza.h>
#include <limits.h>
#include <math.h>

#define MM_PER_INCH 25.4

/* Where the pen is on the device. As in PGPLOT it keeps its distance from the lower left corner
 * of the page, where it is when a device is opened, if the page gets another size. The numbers
 * are used as they were stored if it does not, so that lines meet exactly. */
static void
_giza_find_pen (double *x, double *y)
{
  const giza_pen_t *pen = &Dev[id].pen;
  const cairo_matrix_t *page = &Dev[id].Win.normCoords;

  *x = pen->x + (page->x0 - pen->left);
  *y = pen->y + (page->y0 - pen->bottom);
}

void
_giza_put_pen (double x, double y)
{
  cairo_user_to_device (Dev[id].context, &x, &y);
  Dev[id].pen.x = x;
  Dev[id].pen.y = y;
  Dev[id].pen.left = Dev[id].Win.normCoords.x0;
  Dev[id].pen.bottom = Dev[id].Win.normCoords.y0;
}

void
_giza_put_pen_at_end_of_path (void)
{
  double x, y;

  if (!cairo_has_current_point (Dev[id].context))
    return;
  cairo_get_current_point (Dev[id].context, &x, &y);
  _giza_put_pen (x, y);
}

/**
 * Finds where pghtch.f ends the last line with which it hatches a polygon of 4 corners, whose
 * world coordinates are given. The lines are at an angle of da degrees to the current one,
 * and are counted from the one through the origin of the world coordinates.
 *
 * Returns 0 if there are no lines.
 */
static int
_giza_find_end_of_hatching (const double *x, const double *y, double da, double *xend,
                            double *yend)
{
  const cairo_matrix_t *world = &Dev[id].Win.userCoords;
  const double per_inch = Dev[id].deviceUnitsPermm * MM_PER_INCH;
  const double angle = (Dev[id].hatch_angle + da) / 57.29578;
  const double distance = Dev[id].hatch_spacing
    * MIN (Dev[id].panelwidth, Dev[id].panelheight) / per_inch / 100.;
  /* inches to the right and upwards per unit of the world coordinates */
  const double dindx = world->xx / per_inch, dindy = -world->yy / per_inch;
  const double dx = cos (angle), dy = sin (angle);
  const double sx = -distance * dy, sy = distance * dx;
  const double bx = Dev[id].hatch_phase * sx, by = Dev[id].hatch_phase * sy;
  double cmin = INFINITY, cmax = -INFINITY;
  double x1[4], y1[4], ex[4], ey[4], delta[4];  /* the edges that are not along the lines */
  int nedges = 0, i, line;

  if (distance == 0. || dindx == 0. || dindy == 0.)
    return 0;

  for (i = 0; i < 4; i++)
    {
      const int before = (i + 3) % 4;
      const double c = dx * y[i] * dindy - dy * x[i] * dindx;

      cmin = fmin (cmin, c);
      cmax = fmax (cmax, c);

      x1[nedges] = x[before] * dindx;
      y1[nedges] = y[before] * dindy;
      ex[nedges] = (x[i] - x[before]) * dindx;
      ey[nedges] = (y[i] - y[before]) * dindy;
      delta[nedges] = ex[nedges] * dy - ey[nedges] * dx;
      if (fabs (delta[nedges]) >= 1.e-5)
        nedges++;
    }
  if (nedges < 2)
    return 0;
  cmin = ceil ((cmin - (dx * by - dy * bx)) / distance);
  cmax = floor ((cmax - (dx * by - dy * bx)) / distance);
  if (!(cmin > INT_MIN && cmax < INT_MAX))
    return 0;

  /* the last line that crosses the outline */
  for (line = (int) cmax; line >= (int) cmin; line--)
    {
      const double qx = bx + line * sx, qy = by + line * sy;
      double along[4];
      int n = 0;

      for (i = 0; i < nedges; i++)
        {
          const double r = ((qx - x1[i]) * dy - (qy - y1[i]) * dx) / delta[i];
          double place;
          int k;

          if (r <= 0. || r > 1.)
            continue;

          /* in the order in which the pen goes along the line, which is backwards */
          place = fabs (dx) > 0.5 ? (x1[i] + r * ex[i] - qx) / dx : (y1[i] + r * ey[i] - qy) / dy;
          for (k = n++; k > 0 && along[k - 1] < place; k--)
            along[k] = along[k - 1];
          along[k] = place;
        }

      if (n >= 2)
        {
          const double last = along[n / 2 * 2 - 1];

          *xend = (qx + last * dx) / dindx;
          *yend = (qy + last * dy) / dindy;
          return 1;
        }
    }
  return 0;
}

/**
 * The first corner, or with hatching where that ends
 */
void
_giza_put_pen_after_rectangle (double x1, double x2, double y1, double y2)
{
  const double x[4] = { x1, x1, x2, x2 }, y[4] = { y1, y2, y2, y1 };
  const int fill = Dev[id].fs;
  double xend = x1, yend = y1;

  if (fill == GIZA_FILL_HATCH || fill == GIZA_FILL_CROSSHATCH)
    {
      int found = 0;

      /* the lines across the others are the last ones */
      if (fill == GIZA_FILL_CROSSHATCH)
        found = _giza_find_end_of_hatching (x, y, 90., &xend, &yend);
      if (!found)
        found = _giza_find_end_of_hatching (x, y, 0., &xend, &yend);
      if (!found)
        return;
    }

  const int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);
  _giza_put_pen (xend, yend);
  _giza_set_trans (oldTrans);
}

/**
 * Whether the driver of PGPLOT draws a symbol by itself and not with the lines of grmker.f.
 * psdriv.f does that with the first 32, and the devices without pixels are like it. Those with
 * pixels are like pndriv.c and xwdriv.c, which have no symbols.
 */
int
_giza_is_symbol_of_driver (int symbol)
{
  if (symbol < 0 || symbol > 31)
    return 0;

  switch (Dev[id].type)
    {
    case GIZA_DEVICE_PS:
    case GIZA_DEVICE_VPS:
    case GIZA_DEVICE_EPS:
    case GIZA_DEVICE_PDF:
    case GIZA_DEVICE_VPDF:
    case GIZA_DEVICE_SVG:
    case GIZA_DEVICE_VSVG:
    case GIZA_DEVICE_NULL:
      return 1;
    default:
      return 0;
    }
}

/**
 * The first point of the polygon with which PGPLOT draws the circle. The number of its points
 * depends on the size in pixels, which are the units of PGQVP(3).
 */
void
_giza_put_pen_after_circle (double x, double y, double r)
{
  const cairo_matrix_t *world = &Dev[id].Win.userCoords;
  const double radius = r * fmax (world->xx, -world->yy) / Dev[id].deviceUnitsPerPixel;
  const double npoints = fmax (8., fmin (72., floor (radius + 0.5)));
  const double angle = 360. / npoints / 57.3;
  const int oldTrans = _giza_get_trans ();

  _giza_set_trans (GIZA_TRANS_WORLD);
  _giza_put_pen (x + r * cos (angle), y + r * sin (angle));
  _giza_set_trans (oldTrans);
}

/**
 * The last symbol, whether it is in the viewport or not. If the driver draws the symbol the pen
 * stays where it was before.
 */
void
_giza_put_pen_after_symbols (giza_pen_t before, double x, double y, int symbol)
{
  if (_giza_is_symbol_of_driver (symbol))
    {
      Dev[id].pen = before;
      return;
    }

  const int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);
  _giza_put_pen (x, y);
  _giza_set_trans (oldTrans);
}

/**
 * PGQPOS: the world coordinates of the pen
 */
void
_giza_get_pen (float *x, float *y)
{
  double xpen, ypen;

  if (!_giza_check_device_ready ("PGQPOS"))
    return;

  const int oldTrans = _giza_get_trans ();
  _giza_find_pen (&xpen, &ypen);
  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_device_to_user (Dev[id].context, &xpen, &ypen);
  _giza_set_trans (oldTrans);
  *x = (float) xpen;
  *y = (float) ypen;
}

/**
 * PGDRAW: draws a line from the pen to a point
 */
void
_giza_draw_from_pen (float x, float y)
{
  double xpen, ypen;

  if (!_giza_check_device_ready ("PGDRAW"))
    return;

  const int oldTrans = _giza_get_trans ();
  _giza_find_pen (&xpen, &ypen);
  _giza_set_trans (GIZA_TRANS_IDEN);
  cairo_move_to (Dev[id].context, xpen, ypen);
  _giza_set_trans (oldTrans);
  giza_draw (x, y);
}
