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
#include "giza-drawing-private.h"
#include "giza-line-style-private.h"
#include "giza-set-font-private.h"
#include "giza-transforms-private.h"
#include "giza-stroke-private.h"
#include "giza-viewport-private.h"
#include "giza-io-private.h"
#include "giza-pen-private.h"
#include <giza.h>
#include <math.h>
#include <stdio.h>

/* triangle pointings */
#define GIZA_POINT_DOWN ((int)1)
#define GIZA_POINT_UP   ((int)-1)

/* Internal functions */
static void _giza_point        (double x, double y, double radius);
static void _giza_dot          (double x, double y);
static void _giza_rect         (double x, double y, int fill, double scale);
static void _giza_rect_concave (double x, double y, int fill, double scale, double bulge_fraction);
static void _giza_plus_size    (double x, double y, double size);
static void _giza_fat_plus     (double x, double y, int fill, double scale, double inset_fraction);
static void _giza_triangle     (double x, double y, int fill, int updown, float scale, float offset_fraction, double width);
static void _giza_diamond      (double x, double y, int fill, double scale, double width);
static void _giza_polygon      (double x, double y, int nsides , int fill, double scale);
static void _giza_star         (double x, double y, int npoints, double ratio, int fill, double scale, double width);
static void _giza_star_line    (double x, double y, int npoints, double scale, double width);
static void _giza_circle_size  (double x, double y, double size, int fill);
static void _giza_cross        (double x, double y, double scale);
static void _giza_arrow        (double x, double y, double angle, double scale, double head);
static void _giza_char         (int symbol, double x, double y);
static void _giza_drawchar     (const char *string, double x, double y);
static void _giza_start_draw_symbols (int *oldTrans, int *oldLineStyle, int *oldLineCap,
                                      double *oldLineWidth, double *oldCh);
static void _giza_end_draw_symbols   (int oldTrans, int oldLineStyle, int oldLineCap,
                                      double oldLineWidth, double oldCh);
static void _giza_draw_symbol (double xd, double yd, int symbol);
static void _giza_draw_symbol_in_viewport (double xd, double yd, int symbol);
static void _giza_draw_pgplot_symbol (double x, double y, int symbol);
static void _giza_fill_symbol (void);
static int  _giza_symbol_has_lines (int symbol);

/* Stores the height of the markers. On PGPLOT's pages it is a unit of the grid on
 * which PGPLOT's symbols are digitized. */
static double markerHeight;
/* Stores how lines were joined before the symbols */
static cairo_line_join_t oldLineJoin;
/* Stores the radius of a dot, and of symbol 1, in device units */
static double dotRadius;
static double smallPointRadius;
/* Stores the limits that a point has to be in on PGPLOT's pages. PGPLOT has them
 * and the point in single precision, in which rounding does not put a point on
 * an edge outside it. */
static float pointLeft, pointRight, pointTop, pointBottom;

/**
 * Drawing: giza_points
 *
 * Synopsis: Plot n points at x[n], y[n] in world coords.
 *
 * Input:
 *  -n      :- the number of points
 *  -x      :- the x-coordinates of the points in world coords
 *  -y      :- the y-coordinates of the points in world coords
 *  -symbol :- the type of marker to use
 *
 * Symbols:
 *  -default :- small point (same as 1)
 *  -0       :- square
 *  -1       :- .
 *  -2       :- +
 *  -3       :- *
 *  -4       :- o
 *  -5       :- x
 *  -32 to 127 :- the character of ASCII
 *  ->127   :- with GIZA_PAGE_STYLE_PGPLOT, the symbol with this number in PGPLOT's text
 *
 */
void
giza_points (int n, const double* x, const double* y, int symbol)
{
  if (!_giza_check_device_ready ("giza_points"))
    return;
  if (n < 1) return;

  int oldTrans,oldLineStyle,oldLineCap;
  double oldLineWidth,oldCh;
  const giza_pen_t oldPen = Dev[id].pen;

  /* initialise symbol drawing */
  _giza_start_draw_symbols (&oldTrans,&oldLineStyle,&oldLineCap,&oldLineWidth,&oldCh);

  /* for each point find where to put each marker */
  int i;
  double xd, yd;
  for (i = 0; i < n; i++)
    {
      /* convert world coords to device coords */
      _giza_set_trans (GIZA_TRANS_WORLD);
      xd = x[i];
      yd = y[i];
      cairo_user_to_device (Dev[id].context, &xd, &yd);
      _giza_set_trans (GIZA_TRANS_IDEN);

      /* draw the symbol */
      _giza_draw_symbol_in_viewport(xd, yd, symbol);
    }

  _giza_stroke ();
  giza_flush_device ();

  /* restore old setting */
  _giza_end_draw_symbols (oldTrans,oldLineStyle,oldLineCap,oldLineWidth,oldCh);
  if (_giza_symbol_has_lines (symbol))
    _giza_restart_dashes ();
  _giza_put_pen_after_symbols (oldPen, x[n - 1], y[n - 1], symbol);
}

/**
 * Drawing: giza_points_float
 *
 * Synopsis: Same functionality as giza_points but takes floats.
 *
 * See Also: giza_points
 */
void
giza_points_float (int n, const float* x, const float* y, int symbol)
{
  if (!_giza_check_device_ready ("giza_points"))
    return;
  if (n < 1) return;

  int oldTrans,oldLineStyle,oldLineCap;
  double oldLineWidth,oldCh;
  const giza_pen_t oldPen = Dev[id].pen;

  /* initialise symbol drawing */
  _giza_start_draw_symbols (&oldTrans,&oldLineStyle,&oldLineCap,&oldLineWidth,&oldCh);

  /* for each point find where to put each marker */
  double xd, yd;
  int i;
  for (i = 0; i < n; i++)
    {
      xd = (double) x[i];
      yd = (double) y[i];

      /* convert world coords to device coords */
      _giza_set_trans (GIZA_TRANS_WORLD);
      cairo_user_to_device (Dev[id].context, &xd, &yd);
      _giza_set_trans (GIZA_TRANS_IDEN);

      /* draw the symbol */
      _giza_draw_symbol_in_viewport(xd, yd, symbol);
    }

  /* in a window of the window program only PGEBUF ends what PGBBUF has begun */
  if (!Dev[id].screen)
    giza_end_buffer ();
  _giza_stroke ();
  giza_flush_device ();

  /* restore old settings */
  _giza_end_draw_symbols (oldTrans,oldLineStyle,oldLineCap,oldLineWidth,oldCh);
  if (_giza_symbol_has_lines (symbol))
    _giza_restart_dashes ();
  _giza_put_pen_after_symbols (oldPen, x[n - 1], y[n - 1], symbol);
}

/**
 * Drawing: giza_single_point
 *
 * Synopsis: Plots a single point at x, y in world coords.
 *
 * Input:
 *  -x      :- the x-coordinate of the point in world coords
 *  -y      :- the y-coordinate of the point in world coords
 *  -symbol :- the type of marker to use
 *
 */
void
giza_single_point (double x, double y, int symbol)
{
  double xpts[1], ypts[1];
  xpts[0] = x;
  ypts[0] = y;
  giza_points (1, xpts, ypts, symbol);
}

/**
 * Drawing: giza_single_point_float
 *
 * Synopsis: Same functionality as giza_single_point,
 * but uses floats.
 *
 * See Also: giza_single_point
 */
void
giza_single_point_float (float x, float y, int symbol)
{
  double xpts[1], ypts[1];
  xpts[0] = (double) x;
  ypts[0] = (double) y;
  giza_points (1, xpts, ypts, symbol);
}

/**
 * Whether grmker.f draws a symbol with lines, for which it changes the line style and
 * sets it again. The first two negative ones are dots.
 */
static int
_giza_symbol_has_lines (int symbol)
{
  return symbol != -1 && symbol != -2 && !_giza_is_symbol_of_driver (symbol);
}

/**
 * DJP: Internal routine to draw symbol at a given position
 *      in device coordinates
 */
void
_giza_draw_symbol_device (double xd, double yd, int symbol)
{
  int oldTrans,oldLineStyle,oldLineCap;
  double oldLineWidth,oldCh;

  /* store existing font matrix */
  cairo_matrix_t mat;
  cairo_get_font_matrix (Dev[id].context, &mat);

  /* initialise symbol drawing */
  _giza_start_draw_symbols (&oldTrans,&oldLineStyle,&oldLineCap,&oldLineWidth,&oldCh);

  /* for each point find where to put each marker */
  _giza_draw_symbol(xd, yd, symbol);

  _giza_stroke ();
  giza_flush_device ();

  /* restore old setting */
  _giza_end_draw_symbols (oldTrans,oldLineStyle,oldLineCap,oldLineWidth,oldCh);

   /* restore font matrix */
   cairo_set_font_matrix (Dev[id].context, &mat);
}


/**
 * DJP: Internal routine to initialise drawing of symbols
 *      (mainly to avoid repeated code in float/double versions)
 */
void
_giza_start_draw_symbols (int *oldTrans, int *oldLineStyle, int *oldLineCap,
                          double *oldLineWidth, double *oldCh)
{
  /* store the old trans and line width */
  *oldTrans = _giza_get_trans ();
  giza_get_line_style       (oldLineStyle);
  giza_get_line_cap         (oldLineCap);
  giza_get_line_width       (oldLineWidth);
  giza_get_character_height (oldCh);

  oldLineJoin = cairo_get_line_join (Dev[id].context);

  /* Set the height for manually drawn markers */
  _giza_get_markerheight(&markerHeight);

  if (Dev[id].page.units_per_inch > 0.)
    {
      double left, right, top, bottom;

      _giza_get_clip_limits (&left, &right, &top, &bottom);
      pointLeft = (float) left;
      pointRight = (float) right;
      pointTop = (float) top;
      pointBottom = (float) bottom;

      /* as psdriv.f draws them: a dot is as wide as a line, and symbol 1 has a
       * radius of one unit of the grid */
      dotRadius = 0.5 * _giza_line_thickness (*oldLineWidth);
      smallPointRadius = markerHeight;
      _giza_change_line_style (GIZA_LS_SOLID);
      /* pndriv.c has no symbols, so there grmker.f draws the outline with a line */
      if (Dev[id].page.raster)
        smallPointRadius += dotRadius;
      /* and psdriv.f has a pen for them that is as thick as a unit of the grid,
       * with square ends and pointed corners */
      else
        {
          giza_set_line_cap (2);
          cairo_set_line_join (Dev[id].context, CAIRO_LINE_JOIN_MITER);
          cairo_set_line_width (Dev[id].context, markerHeight);
        }
      /* characters are as large as in text */
      return;
    }
  else
    dotRadius = smallPointRadius = 1.;

  /* Set the line width for manually drawn markers */
  /*_giza_set_trans (GIZA_TRANS_IDEN); */

  giza_set_line_width( 0.75 * *oldLineWidth );
  _giza_change_line_style (GIZA_LS_SOLID);
  giza_set_line_cap(0);

  /* Set the character size to draw the Unicode markers at */
  giza_set_character_height (*oldCh * 0.8);

}

void
_giza_end_draw_symbols (int oldTrans, int oldLineStyle, int oldLineCap,
                        double oldLineWidth, double oldCh)
{
  /* restore old settings */
  _giza_set_trans (oldTrans);
  _giza_change_line_style   (oldLineStyle);
  giza_set_line_cap         (oldLineCap);
  giza_set_line_width       (oldLineWidth);
  giza_set_character_height (oldCh);
  cairo_set_line_join       (Dev[id].context, oldLineJoin);
}
/**
 * DJP: Internal routine to draw a single point,
 * assuming initialisation routines have been called
 * (so cannot be called externally)
 *
 * This is mainly to avoid repeated code in the
 *  float and double routines
 *
 * Input:
 *  -x, y   :- the coordinate of the point in USER coords
 *  -symbol :- the type of marker to use
 */
void
_giza_draw_symbol (double xd, double yd, int symbol)
{

  /* Use Unicode to draw the marker */
  if (symbol > 31)
    {
      _giza_char (symbol, xd, yd);
    }
  else if (Dev[id].page.units_per_inch > 0.)
    {
      _giza_draw_pgplot_symbol (xd, yd, symbol);
    }
  /* Manually draw the marker */
  else
    {
      switch (symbol)
        {
        case 31: /* down arrow */
          _giza_arrow (xd, yd, 0.5*M_PI, 2.5, 0.5);
          break;
        case 30: /* up arrow */
          _giza_arrow (xd, yd, -0.5*M_PI, 2.5, 0.5);
          break;
        case 29: /* right arrow */
          _giza_arrow (xd, yd, 0., 2.5, 0.5);
          break;
        case 28: /* left arrow */
          _giza_arrow (xd, yd, M_PI, 2.5, 0.5);
          break;
        case 27: /* hollow circles of various sizes */
        case 26:
        case 25:
        case 24:
        case 23:
        case 22:
        case 21:
        case 20:
        case 17: /* MV: filled circle that should scale w/ character height too */
          {
              /* It looks the open circles do not follow an exact linear scale 
               * from 19 -> 27. In stead we make scale from 0.3 -> 7 in 8
               * exponentional steps (27 - 19 = 8)
               */
              const double  minScale = 0.3, maxScale = 7, nStep = 27 - 19;
              const double  factor   = pow(maxScale / minScale, 1./nStep);
              _giza_circle_size (xd, yd, /*size:*/(symbol==17) ? Dev[id].ch/2.0 : minScale * pow(factor, symbol-19), /*fill:*/symbol==17 );
          }
          break;
        case 15: /* hollow up+down triangle, where we do slightly different raises on the the up/down triangle */
          _giza_triangle(xd, yd, 0, GIZA_POINT_UP,   1.0, 0.5, 1.);
          _giza_triangle(xd, yd, 0, GIZA_POINT_DOWN, 1.0, 0.5, 1.);
          break;
        case 14: /* open plus sign */
          _giza_fat_plus(xd, yd, 0, 2.0, 0.5);
          break;
        case 13: /* solid triangle */
          _giza_triangle(xd, yd, 1, GIZA_POINT_UP, 0.7, 1, 1.);
          break;
        case 12: /* five-pointed star */
        case 18: /* Filled version of symbol 12 (five-pointed star) */
          _giza_star (xd, yd, 5, 0.4, /*fill:*/symbol==18, /*scale: sym#12 > sym#18*/(symbol==12 ? 2.0 : 1.75), 1.);
          break;
        case 11: /* hollow diamond */
          _giza_diamond (xd, yd, /*fill:*/0, 1.25*Dev[id].ch, 1.);
          break;
        case 10: /* square with concave sides, slightly larger than default rect */
          _giza_rect_concave(xd, yd, 0, 1.8, .3);
          break;
        case 9: /* circle with small dot (like Sun symbol) */
          _giza_circle_size(xd, yd, 0.2*Dev[id].ch,  1);
          _giza_circle_size(xd, yd, Dev[id].ch, 0);
          break;
        case 8: /* circle and plus */
          _giza_circle_size (xd, yd, Dev[id].ch, 0);
          _giza_plus_size (xd, yd, Dev[id].ch);
          break;
        case 7: /* hollow upward-pointing triangle */
          _giza_triangle(xd, yd, 0, GIZA_POINT_UP, 0.7, 1, 1.);
          break;
        case 5: /* cross (x) */
          _giza_cross (xd, yd, 1.25*Dev[id].ch);
          break;
        case 4: /* hollow circle */
          _giza_circle_size (xd, yd, Dev[id].ch, 0);
          break;
        case 3: /* asterisk */
          _giza_star_line(xd, yd, 3/*nsides*/, 1.25 * sqrt(Dev[id].ch), 1.);
          break;
        case 2: /* plus */
          _giza_plus_size (xd, yd, Dev[id].ch);
          break;
        case 1: /* single small point that scales w/ character height */
          /*_giza_circle_size (xd, yd, 0.5, 1);*/
          _giza_point (xd, yd, smallPointRadius);
          break;
        case 19: /* slightly larger open rect (just shy of 3x size of #6 */
        case 16: /* filled square */
        case 6: /* hollow square */
        case 0: /*      id.      */
          _giza_rect (xd, yd, /*fill:*/symbol==16, /*scale:*/((symbol == 19) ? 3.5 : (symbol == 16 ? 1.25 : 1.5)) );
          break;
        case -1: /* single small point */
        case -2:
          _giza_dot (xd, yd);
          break;
        case -3: /* solid polygons */
        case -4:
        case -5:
        case -6:
        case -7:
        case -8:
          /* scale those up a bit compared to original code */
          _giza_polygon (xd, yd, -symbol, 1, 2.5);
          break;
        default:
          _giza_dot (xd, yd);
          break;
        }
    }
}

/**
 * Draws a symbol at a point. In Giza's own style the part of it that is in the
 * viewport is drawn. On PGPLOT's pages all of it is, as far as the page goes, if
 * the point is in the viewport or on its edge, and otherwise none of it.
 */
static void
_giza_draw_symbol_in_viewport (double xd, double yd, int symbol)
{
  /* grmker.f allows for a point that is just outside, and grdot1.f does not */
  const int dot = symbol == -1 || symbol == -2;
  const float margin = dot ? 0.f : 0.01f;
  const float x = (float) xd, y = (float) yd;
  giza_box_t clip;

  if (Dev[id].page.units_per_inch <= 0.)
    {
      _giza_draw_symbol (xd, yd, symbol);
      return;
    }

  if (!(x >= pointLeft - margin && x <= pointRight + margin
        && y >= pointTop - margin && y <= pointBottom + margin))
    return;

  /* pndriv.c has no thick lines, and what grlin3.f draws a large dot with is cut
   * off at the edge */
  if (dot && Dev[id].page.raster && dotRadius > 0.5)
    {
      _giza_draw_symbol (xd, yd, symbol);
      return;
    }

  _giza_save_context (&clip);
  _giza_clip_reset ();
  _giza_draw_symbol (xd, yd, symbol);
  _giza_restore_context (&clip);
}

/**
 * Draws symbol -31 to 31 on one of PGPLOT's pages.
 *
 * The shapes are Giza's. They are as large as the symbols in GRPS03 of psdriv.f,
 * whose coordinates are in units of a grid, which markerHeight is here. The scales
 * are divided by the factors in the functions that draw the shapes.
 *
 * pndriv.c has no symbols, and on its pixels grmker.f draws them from the
 * coordinates in grfont.dat, some of which are different.
 */
static void
_giza_draw_pgplot_symbol (double x, double y, int symbol)
{
  /* the radii of circles 20 to 27 */
  static const double radii[] = { 2., 4., 5., 7., 11., 17., 22., 41. };
  /* half the width of a star of radius 1 with five points, and of six lines */
  const double starWidth = sin (0.4 * M_PI), asteriskWidth = cos (M_PI / 6.);
  const int raster = Dev[id].page.raster;

  switch (symbol)
    {
    case 0:
    case 6:
      _giza_rect (x, y, 0, 12.);
      break;
    case 1:
      _giza_point (x, y, smallPointRadius);
      break;
    case 2:
      _giza_plus_size (x, y, 7. / 0.8);
      break;
    case 3:
      _giza_star_line (x, y, 3, 6. / 0.5, 5. / (6. * asteriskWidth));
      break;
    case 4:
      _giza_circle_size (x, y, 7. / 0.8, 0);
      break;
    case 5:
      _giza_cross (x, y, 10. * sqrt (2.));
      break;
    case 7:
      _giza_triangle (x, y, 0, GIZA_POINT_UP, 8., 0.5, 7. / 8.);
      break;
    case 8:
      if (raster)
        y -= markerHeight;
      _giza_circle_size (x, y, (raster ? 11. : 7.) / 0.8, 0);
      _giza_plus_size (x, y, (raster ? 11. : 7.) / 0.8);
      break;
    case 9:
      if (raster)
        {
          x += 0.5 * markerHeight;
          y -= 1.5 * markerHeight;
        }
      _giza_circle_size (x, y, 1. / 0.8, 1);
      _giza_circle_size (x, y, (raster ? 10.5 : 7.) / 0.8, 0);
      break;
    case 10:
      _giza_rect_concave (x, y, 0, 9. / 0.8, .3);
      break;
    case 11:
      _giza_diamond (x, y, 0, 10. / 0.75, (6. / 0.4) / (10. / 0.75));
      break;
    case 12:
      _giza_star (x, y, 5, 0.4, 0, 9. / 0.8, 8. / (9. * starWidth));
      break;
    case 13:
      if (raster)
        _giza_triangle (x, y, 1, GIZA_POINT_UP, 6., 0.5, 5. / 6.);
      else
        _giza_triangle (x, y, 1, GIZA_POINT_UP, 8., 0.5, 7. / 8.);
      break;
    case 14:
      /* the shape is 1.5 times as wide as its side, and reaches further to the left */
      _giza_fat_plus (x + 2. * markerHeight, y, 0, 8. / 0.6, 0.5);
      break;
    case 15:
      _giza_triangle (x, y, 0, GIZA_POINT_UP, 8., 0.5, 7. / 8.);
      _giza_triangle (x, y, 0, GIZA_POINT_DOWN, 8., 0.5, 7. / 8.);
      break;
    case 16:
      _giza_rect (x, y, 1, 8.);
      break;
    case 17:
      _giza_circle_size (x, y, (raster ? 4. : 4.5) / 0.8, 1);
      break;
    case 18:
      if (raster)
        _giza_star (x, y, 5, 0.4, 1, 6. / 0.8, 1. / starWidth);
      else
        _giza_star (x, y, 5, 0.4, 1, 9. / 0.8, 8. / (9. * starWidth));
      break;
    case 19:
      _giza_rect (x, y, 0, 24.);
      break;
    case 20:
    case 21:
    case 22:
    case 23:
    case 24:
    case 25:
    case 26:
    case 27:
      _giza_circle_size (x, y, radii[symbol - 20] / 0.8, 0);
      break;
    case 28: /* left arrow */
      _giza_arrow (x, y, M_PI, 9. / 0.5, 5. / 9.);
      break;
    case 29: /* right arrow */
      _giza_arrow (x, y, 0., 9. / 0.5, 5. / 9.);
      break;
    case 30: /* up arrow */
      _giza_arrow (x, y, -0.5*M_PI, 9. / 0.5, 5. / 9.);
      break;
    case 31: /* down arrow */
      _giza_arrow (x, y, 0.5*M_PI, 9. / 0.5, 5. / 9.);
      break;
    default:
      if (symbol <= -3)
        {
          /* grfa.f fills it with lines of width 1, whatever the line width is */
          if (raster)
            cairo_set_line_width (Dev[id].context, _giza_line_thickness (1.));
          _giza_polygon (x, y, MIN (-symbol, 31), 1, 8. / 0.5);
        }
      else
        _giza_dot (x, y);
      break;
    }
}

/**
 * Fills the outline of a symbol. On PGPLOT's pixels the outline is drawn as well,
 * as lines are what symbols are filled with there.
 */
static void
_giza_fill_symbol (void)
{
  if (Dev[id].page.raster)
    _giza_ink_fill (1);
  else
    _giza_ink_fill (0);
}

/**
 * Draws a small circle at x, y
 */
static void
_giza_point (double x, double y, double radius)
{
  cairo_new_sub_path (Dev[id].context);
  cairo_arc (Dev[id].context, x, y, radius, 0., 2.* M_PI);
  _giza_ink_fill (0);
  _giza_stroke();
}

/**
 * Draws a dot at x, y
 *
 * On PGPLOT's pixels, where the point is on or inside the limits, the dot is the
 * whole pixel that the point is in, unless lines are thicker than that.
 */
static void
_giza_dot (double x, double y)
{
  if (Dev[id].page.raster && dotRadius <= 0.5)
    {
      /* on the right and bottom edges it is the last pixel inside them */
      const double column = MIN (floor ((float) x), ceil (pointRight) - 1.);
      const double row = MIN (floor ((float) y), ceil (pointBottom) - 1.);

      cairo_rectangle (Dev[id].context, column, row, 1., 1.);
      _giza_ink_fill (0);
      return;
    }

  _giza_point (x, y, dotRadius);
}

/**
 * Draw a rectangle centred at x, y
 */
static void
_giza_rect (double x, double y, int fill, double scale)
{
  const double size = scale * markerHeight;

  cairo_new_sub_path (Dev[id].context);
  cairo_rectangle (Dev[id].context, x - 0.5 * size, y - 0.5 * size, size, size );
  if (fill) { _giza_fill_symbol (); }
  _giza_ink_stroke (0);
}

/**
 * Draw a rectangle with concave sides centred at x, y. 
 * The principle size of of the rect is "0.5 * markerHeight * scale"
 * The 'dent' is bulge_fraction * the size of the square
 */
static void
_giza_rect_concave (double x, double y, int fill, double scale, double bulge_fraction)
{
  /* compute radius of circle, start/end angles and center */
  const double dx = scale * 0.8 * markerHeight;
  const double dy = bulge_fraction * dx;
  const double beta = atan( dy/dx ), two_beta = 2 * beta;
  const double one_over_tan2beta = 1. / tan(2*beta);
  const double R      = dy + dx * one_over_tan2beta;
  const double center = dx * (1 + one_over_tan2beta);

  cairo_new_sub_path (Dev[id].context);
  cairo_arc(Dev[id].context, x + center, y, R, M_PI     - two_beta, M_PI     + two_beta);
  cairo_new_sub_path(Dev[id].context);
  cairo_arc(Dev[id].context, x - center, y, R, 2*M_PI   - two_beta, 2*M_PI   + two_beta);
  cairo_new_sub_path(Dev[id].context);
  cairo_arc(Dev[id].context, x, y - center, R, M_PI_2   - two_beta, M_PI_2   + two_beta);
  cairo_new_sub_path(Dev[id].context);
  cairo_arc(Dev[id].context, x, y + center, R, 3*M_PI_2 - two_beta, 3*M_PI_2 + two_beta);
  if (fill) { _giza_fill_symbol (); }
  _giza_ink_stroke (0);
}

/**
 * Draw a plus centred at x, y
 */
static void
_giza_plus_size (double x, double y, double size)
{
  cairo_new_sub_path (Dev[id].context);
  cairo_move_to (Dev[id].context, x - markerHeight * 0.8 * size, y);
  cairo_line_to (Dev[id].context, x + markerHeight * 0.8 * size, y);
  cairo_move_to (Dev[id].context, x, y - markerHeight * 0.8 * size);
  cairo_line_to (Dev[id].context, x, y + markerHeight * 0.8 * size);
  _giza_stroke ();
}

/**
 * Draw a 'fat' plus centred at x, y
 * principal size = 0.5 * markerHeigth,
 * this symbol's real size = principal size scaled by 'scale'
 * The insets are inset_fraction * real size
 */
static void
_giza_fat_plus (double x, double y, int fill, double scale, double inset_fraction)
{
  const double side  = 0.6 * markerHeight * scale;
  const double inset = inset_fraction * side, outset = side - inset;

  cairo_new_sub_path (Dev[id].context);
  cairo_move_to     (Dev[id].context, x - side, y - outset/2);
  cairo_rel_line_to (Dev[id].context, 0       , outset); /* up */
  cairo_rel_line_to (Dev[id].context, inset   , 0);      /* right */
  cairo_rel_line_to (Dev[id].context, 0       , inset);  /* up */
  cairo_rel_line_to (Dev[id].context, outset  , 0);      /* right */
  cairo_rel_line_to (Dev[id].context, 0       , -inset); /* down */
  cairo_rel_line_to (Dev[id].context, inset   , 0);      /* right */
  cairo_rel_line_to (Dev[id].context, 0       , -outset);/* down */
  cairo_rel_line_to (Dev[id].context, -inset  , 0);      /* left */
  cairo_rel_line_to (Dev[id].context, 0       , -inset); /* down */
  cairo_rel_line_to (Dev[id].context, -outset , 0);      /* left */
  cairo_rel_line_to (Dev[id].context, 0       , inset);  /* up */
  cairo_rel_line_to (Dev[id].context, -inset  , 0);      /* left */
  if (fill) { _giza_fill_symbol (); }
  _giza_ink_stroke (0);
}

/**
 * Draws a hollow circle at x, y, with size and fill arguments
 * size is in units of 'canonical symbol size' (== 0.5 * markerHeight)
 */
static void
_giza_circle_size (double x, double y, double size, int fill)
{
  cairo_new_sub_path (Dev[id].context);
  cairo_arc (Dev[id].context, x, y, size * markerHeight * 0.8, 0., 2. * M_PI);
  if (fill) { _giza_fill_symbol (); }
  _giza_ink_stroke (0);
}

/**
 * Draws a downward pointing triangle at x, y, either hollow or solid,
 * pointing UP (updown=-1) or DOWN (updown=+1), with isosceles sides 
 * of size scale * markerHeight, with the baseline offset scaled
 * by offset_fraction (offset_fraction = 1 => isosceles triangle
 * with center x,y, otherwise the triangle is displaced by offset_fraction
 * in the y direction). The width is multiplied by the last argument.
 */
static void
_giza_triangle(double x, double y, int fill, int updown, float scale, float offset_fraction, double width)
{
  cairo_new_sub_path (Dev[id].context);
  cairo_move_to (Dev[id].context, x - width * markerHeight * scale, y - (double)offset_fraction * (double)updown * markerHeight * scale);
  cairo_line_to (Dev[id].context, x + width * markerHeight * scale, y - (double)offset_fraction * (double)updown * markerHeight * scale);
  cairo_line_to (Dev[id].context, x, y + updown * markerHeight * scale);
  cairo_close_path (Dev[id].context);
  if (fill) { _giza_fill_symbol (); }
  _giza_ink_stroke (0);
}

/**
 * Draws a diamond at x, y, either hollow or solid, whose width is multiplied by
 * the last argument
 */
static void
_giza_diamond(double x, double y, int fill, double scale, double width)
{
  cairo_new_sub_path (Dev[id].context);
  cairo_move_to (Dev[id].context, x - width*scale*markerHeight*0.4/*0.5*/, y );
  cairo_line_to (Dev[id].context, x, y + scale*markerHeight * 0.75/*0.625*/ );
  cairo_line_to (Dev[id].context, x + width*scale*markerHeight*0.4/*0.5*/, y );
  cairo_line_to (Dev[id].context, x, y - scale*markerHeight * 0.75/*0.625*/ );
  cairo_close_path (Dev[id].context);
  if (fill) { _giza_fill_symbol (); }
  _giza_stroke ();
}


/**
 * Draws a cross at x, y
 */
static void
_giza_cross (double x, double y, double scale)
{
  const double dx = (1./sqrt(2.))*markerHeight*scale;
  cairo_new_sub_path (Dev[id].context);
  cairo_move_to (Dev[id].context, x, y);
  cairo_rel_move_to (Dev[id].context, -dx * 0.5, -dx * 0.5);
  cairo_rel_line_to (Dev[id].context, dx, dx);
  cairo_rel_move_to (Dev[id].context, -dx, 0);
  cairo_rel_line_to (Dev[id].context, dx, -dx);
  _giza_stroke ();
}

/**
 * Draws an arrow at x, y at scale 'scale'.
 * Unit of scale is '0.5 * markerHeight' for the
 * length of the arrow. The head is wide on each side
 * by a fraction 'head' of that length.
 */
static void
_giza_arrow (double x, double y, double angle, double scale, double head)
{
  const double r = scale * 0.5 * markerHeight;
  const double headwidth  = head * r;
  const double headlength = 0.5 * r;
  const double cosa = cos(angle), sina = sin(angle);
  cairo_move_to (Dev[id].context, x - r*cosa, y - r*sina);
  cairo_line_to (Dev[id].context, x + r*cosa, y + r*sina);
  cairo_rel_line_to (Dev[id].context, - headlength*cosa + headwidth*sina, headwidth*cosa - headlength*sina);
  cairo_move_to (Dev[id].context, x + r*cosa, y + r*sina);
  cairo_rel_line_to (Dev[id].context, - headlength*cosa - headwidth*sina, -headwidth*cosa - headlength*sina);
  _giza_stroke ();
}


/**
 * Draws a general polygon at x, y with nsides sides at scale scale.
 * Units of scale are 'normalized symbol size' = 0.5 * markerHeight
 */
static void
_giza_polygon (double x, double y, int nsides, int fill, double scale)
{
 /* Define radius */
 double r = scale * 0.5 * markerHeight;

 /* Set first vertex above marker position */
 double alpha = 1.5 * M_PI;
 double cosalpha = cos(alpha);
 double sinalpha = sin(alpha);
 cairo_new_sub_path (Dev[id].context);
 cairo_move_to (Dev[id].context, x + r * cosalpha, y + r * sinalpha);

 /* Define other vertexes */
 double alpha_step = 2. * M_PI / ((double) nsides);
 int i;
 for (i = 1; i < nsides; i++)
 {
  alpha += alpha_step;
  cosalpha = cos(alpha);
  sinalpha = sin(alpha);
  cairo_line_to (Dev[id].context, x + r * cosalpha, y + r * sinalpha);
 }
 cairo_close_path(Dev[id].context);
 if (fill) { _giza_fill_symbol (); }
 _giza_stroke ();

}

/**
 * Draws an n-pointed star at x,y whose width is multiplied by the last argument
 */
static void
_giza_star (double x, double y, int npoints, double ratio, int fill, double scale, double width)
{
 /* Define outer and inner radius */
 double r = 0.8 * markerHeight * scale;
 double ri = ratio * r;

 /* Set first vertex so that shape appears flat-bottomed */
 double alpha = (0.5 + 1./npoints)* M_PI;
 double cosalpha = cos(alpha);
 double sinalpha = sin(alpha);
 /* Define other vertexes */
 double alpha_step = 2 * M_PI / npoints;
 int i;

 cairo_new_sub_path (Dev[id].context);
 cairo_move_to (Dev[id].context, x + width * r * cosalpha, y + r * sinalpha);

 for (i = 1; i < npoints; i++)
 {
  alpha += 0.5*alpha_step;
  cosalpha = cos(alpha);
  sinalpha = sin(alpha);
  cairo_line_to (Dev[id].context, x + width * ri * cosalpha, y + ri * sinalpha);
  alpha += 0.5*alpha_step;
  cosalpha = cos(alpha);
  sinalpha = sin(alpha);
  cairo_line_to (Dev[id].context, x + width * r * cosalpha, y + r * sinalpha);
 }
 alpha += 0.5*alpha_step;
 cosalpha = cos(alpha);
 sinalpha = sin(alpha);
 cairo_line_to (Dev[id].context, x + width * ri * cosalpha, y + ri * sinalpha);
 cairo_close_path(Dev[id].context);
 if (fill) { _giza_fill_symbol (); }

 _giza_ink_stroke (0);
}

/*
 * draw an n-line star (like polygon, only not drawing the edges but the
 * connections to points half a circle away. The width is multiplied by the last
 * argument.
 */
static void
_giza_star_line (double x, double y, int nsides, double scale, double width)
{
 /* Define radius */
 double r = scale * 0.5 * markerHeight;

 /* Set first vertex above marker position */
 double alpha = 1.5 * M_PI, alpha_step = M_PI / ((double)nsides);
 double dx = width * r * cos(alpha);
 double dy = r * sin(alpha);

 cairo_new_sub_path (Dev[id].context);
 cairo_move_to (Dev[id].context, x + dx, y + dy);

 /* Define other vertices */
 int i;
 for (i = 0; i < nsides; i++)
 {
   /* first line to other vertex */
   cairo_line_to(Dev[id].context, x - dx, y - dy);
   alpha += alpha_step;
   dx     = width * r * cos(alpha);
   dy     = r * sin(alpha);
   cairo_move_to (Dev[id].context, x + dx, y + dy);
 }
 _giza_stroke ();
}

/**
 * Draws one of PGPLOT's symbols by its number, as in a string, with the point 9 units of the
 * grid above the baseline
 */
static void
_giza_draw_numbered_symbol (int symbol, double x, double y)
{
  /* text can have a marker in it, which keeps the lines of its own caller here */
  const cairo_line_join_t join = oldLineJoin;
  const int background = Dev[id].text_background, oldTrans = _giza_get_trans ();
  char text[20];

  if (symbol > 9999)
    return;
  snprintf (text, sizeof (text), "\\(%04d)", symbol);
  y += 9. * markerHeight;
  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_device_to_user (Dev[id].context, &x, &y);
  Dev[id].text_background = -1;
  giza_ptext (x, y, 0., 0.5, text);
  Dev[id].text_background = background;
  _giza_set_trans (oldTrans);
  oldLineJoin = join;
}

/**
 * Draws a character at x, y: the one of ASCII with this number, or above 127 on one of
 * PGPLOT's pages the symbol that has the number in text. In Giza's own style that is an A.
 */
static void
_giza_char (int symbol, double x, double y)
{
  char str[4];
/*  cairo_text_extents_t extents; */
  if (symbol == 127 && Dev[id].page.units_per_inch > 0.)
    return; /* PGPLOT has no such character */
  else if (symbol > 127 && Dev[id].page.units_per_inch > 0.)
    {
      _giza_draw_numbered_symbol (symbol, x, y);
      return;
    }
  else if (symbol <= 127)
    {
      str[0] = (char) symbol;
      str[1] = '\0';
    }
  else
    {
      str[0] = 'A';
      str[1] = '\0';
    }
  _giza_drawchar(str,x,y);
}

/**
 * Draws a character at x, y.
 */
static void
_giza_drawchar (const char *str, double x, double y)
{
  cairo_text_extents_t extents;
  cairo_text_extents (Dev[id].context, str, &extents);

  /*
   * grmker.f puts the origin of the character's grid on the point: the center of
   * the space that the character takes, 9 units above the baseline
   */
  if (Dev[id].page.units_per_inch > 0.)
    {
      cairo_move_to (Dev[id].context, x - 0.5*extents.x_advance, y + 9.*markerHeight);
      _giza_ink_text (str);
      return;
    }

  /*
   * use information about the glyph to centre
   * the character on the x, y position
   */
  cairo_new_sub_path (Dev[id].context);
  cairo_move_to (Dev[id].context, x - 0.5*extents.width  - extents.x_bearing,
                          y - 0.5*extents.height - extents.y_bearing);
  _giza_ink_text (str);
}

void
_giza_get_markerheight (double *mheight)
{
  if (Dev[id].page.units_per_inch > 0.)
    {
      /* a capital letter, which may be in a superscript, is 21 units high */
      cairo_matrix_t mat;

      cairo_get_font_matrix (Dev[id].context, &mat);
      *mheight = hypot (mat.xx, mat.yx) * _giza_font_capital () / 21.;
      return;
    }

  *mheight = Dev[id].fontExtents.max_x_advance * 0.2;
  return;
}

/**
 * The space that symbol 0 to 31 takes in a string on one of PGPLOT's pages, in units
 * of the grid: the width that it has in grfont.dat
 */
double
_giza_symbol_width (int symbol)
{
  static const double widths[] = {
    12., 2., 14., 10., 14., 10., 12., 14., 28., 27., 22., 12., 16., 10., 12., 14.,
    8., 8., 12., 28., 4., 8., 10., 14., 22., 34., 44., 82., 26., 26., 16., 16.
  };

  return symbol >= 0 && symbol <= 31 ? widths[symbol] : 0.;
}
