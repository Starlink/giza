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

/*
 * The guts of this routine were taken from conrec.c
 * as written by Paul Bourke.
 */

#include "giza-private.h"
#include "giza-fill-private.h"
#include "giza-io-private.h"
#include "giza-line-style-private.h"
#include "giza-stroke-private.h"
#include "giza-pen-private.h"
#include "giza-transforms-private.h"
#include "giza-contour-trace-private.h"
#include <giza.h>
#include <stdlib.h> /* for abs() */
#include <math.h>


/**
 * Checks the range of grid points to contour. As in PGPLOT, it has to be inside
 * the array and to have at least two points in each direction. If it is not
 * valid, prints a warning from source, unless source is NULL.
 *
 * Returns true if the range is valid
 */
static int
_giza_check_contour_range (const char *source, int sizex, int sizey,
                           int i1, int i2, int j1, int j2)
{
  if (i1 >= 0 && i1 < i2 && i2 < sizex && j1 >= 0 && j1 < j2 && j2 < sizey)
    return 1;

  if (source)
    _giza_warning (source, "invalid range i1:i2, j1:j2");
  return 0;
}

/**
 * Finds where a contour crosses the line between points p1 and p2 of a cell, which
 * are on opposite sides of it. h, xh and yh are the heights of the points of the
 * cell above the level and their coordinates. mat transforms the place, unless it
 * is NULL.
 */
static void
_giza_find_crossing (const double *h, const double *xh, const double *yh, int p1,
                     int p2, const cairo_matrix_t *mat, double *x, double *y)
{
  /* exactly 0 or 1 if the value at an end is the level */
  const double t = h[p1] / (h[p1] - h[p2]);

  *x = xh[p1] + t*(xh[p2] - xh[p1]);
  *y = yh[p1] + t*(yh[p2] - yh[p1]);
  if (mat)
    cairo_matrix_transform_point (mat, x, y);
}

/**
 * Whether the two low corners of cell (i, j) are connected if a contour crosses all
 * four sides of it. Otherwise the two high ones are.
 *
 * As in pgcons.f and pgconb.f, this depends on the grid points beside the sides of
 * the cell. There are eight, without those that are outside the range or blank. The
 * low corners are connected if fewer than half of them, rounded down, are low.
 */
static int
_giza_is_low_connected (int sizex, const double *data, int i1, int i2, int j1,
                        int j2, double level, const double *blank, int i, int j)
{
  const int di[8] = { -1, -1, 0, 0, 1, 1, 2, 2 };
  const int dj[8] = { 1, 0, -1, 2, -1, 2, 0, 1 };
  int k, n = 0, nlow = 0;

  for (k = 0; k < 8; k++)
    {
      const int in = i + di[k], jn = j + dj[k];
      double value;

      if (in < i1 || in > i2 || jn < j1 || jn > j2)
        continue;
      value = data[(long) jn*sizex + in];
      if (blank && value == *blank)
        continue;
      n++;
      if (value < level)
        nlow++;
    }

  return nlow < n / 2;
}

/**
 * Adds the pieces of the contour of data at one level to a trace.
 *
 * If straight is true, a contour goes straight from side to side of a cell of the
 * grid, as in PGCONS and PGCONB. Otherwise each cell is divided into four triangles
 * that meet at its center, where the data value is the mean of the four corners. A
 * contour crosses each triangle in a straight line.
 *
 * As in PGPLOT, a value that is equal to the level counts as above it. Every
 * grid point is then on one side of the contour, which crosses the lines
 * between points on opposite sides, and an area that is exactly at the level
 * has a contour only where it borders on lower values.
 *
 * If blank is not NULL, cells that have that value at a corner are left out.
 * The points are transformed with mat, or if it is NULL they are in grid units.
 *
 * Returns 0 if successful, or 1 if there is no memory for the pieces
 */
static int
_giza_contour_level (giza_trace_t *trace, int sizex, const double *data,
                     int i1, int i2, int j1, int j2, double level,
                     const double *blank, int straight, const cairo_matrix_t *mat)
{
  const int im[4] = { 0, 1, 1, 0 };
  const int jm[4] = { 0, 0, 1, 1 };
  int i, j, m;

  for (j = (j2 - 1); j >= j1; j--)
    {
      for (i = i1; i < i2; i++)
       {
         const long v = (long) j*sizex + i;
         const double d00 = data[v];
         const double d10 = data[v + 1];
         const double d01 = data[v + sizex];
         const double d11 = data[v + sizex + 1];
         double h[5];
         double xh[5], yh[5];
         int high[5];

         /* skip cells where any corner is blanked */
         if (blank && (d00 == *blank || d10 == *blank
                       || d01 == *blank || d11 == *blank))
           continue;

         /* skip cells that are entirely on one side of the level */
         if (MAX (MAX (d00, d01), MAX (d10, d11)) < level
             || MIN (MIN (d00, d01), MIN (d10, d11)) >= level)
           continue;

         /* calculate the relative height and the grid coordinates of the four
          * corners and the center of the cell */
         /* 1: (i, j)   2: (i+1, j)   3: (i+1, j+1)   4: (i, j+1)   0: center */
         h[1] = d00 - level;
         h[2] = d10 - level;
         h[3] = d11 - level;
         h[4] = d01 - level;
         h[0] = 0.25 * (h[1] + h[2] + h[3] + h[4]);

         /* a contour has no position next to an infinity or a NaN */
         if (!isfinite (h[0]))
           continue;

         xh[0] = i + 1.;
         yh[0] = j + 1.;
         for (m = 1; m <= 4; m++)
           {
             xh[m] = i + im[m - 1] + 0.5;
             yh[m] = j + jm[m - 1] + 0.5;
           }
         for (m = 0; m <= 4; m++)
           high[m] = (h[m] >= 0.);

         /* The sides of the triangles have keys, which are the same in both of
          * the triangles, or cells, that share a side. The grid point with index v
          * has 6*v for the side of the cell to its right, 6*v + 1 for the one above
          * it, and 6*v + 2 to 6*v + 5 for the lines from corners 1 to 4 of the
          * cell to its upper right to the center of that cell */
         const long cell_side_key[5] = { 0, 6*v, 6*(v + 1) + 1, 6*(v + sizex), 6*v + 1 };

         if (straight)
           {
             double x[4], y[4];
             long key[4];
             int k, n = 0, first = 0;

             /* side m goes from corner m to the next one */
             for (m = 1; m <= 4; m++)
               if (high[m] != high[m % 4 + 1])
                 {
                   _giza_find_crossing (h, xh, yh, m, m % 4 + 1, mat, &x[n], &y[n]);
                   key[n++] = cell_side_key[m];
                 }

             /* Pieces that join sides 1 and 2, and 3 and 4, separate corners 2 and
              * 4 from the others. Those that join 2 and 3, and 4 and 1, separate
              * corners 1 and 3 */
             if (n == 4
                 && high[1] == _giza_is_low_connected (sizex, data, i1, i2, j1, j2,
                                                       level, blank, i, j))
               first = 1;

             for (k = first; k < first + n; k += 2)
               {
                 const int next = (k + 1) % n;

                 if (_giza_trace_add (trace, key[k], x[k], y[k],
                                      key[next], x[next], y[next]))
                   return 1;
               }
             continue;
           }

         for (m = 1; m <= 4; ++m)
           {
             /* The triangle between corner m, the next corner and the center. A
              * contour crosses two of its sides or none */
             const int next = m % 4 + 1;
             const int ends[3][2] = { {m, next}, {m, 0}, {next, 0} };
             const long side_key[3] = { cell_side_key[m], 6*v + 1 + m, 6*v + 1 + next };
             double x[2], y[2];
             long key[2];
             int side, n = 0;

             for (side = 0; side < 3; side++)
               {
                 const int p1 = ends[side][0], p2 = ends[side][1];

                 if (high[p1] != high[p2])
                   {
                     _giza_find_crossing (h, xh, yh, p1, p2, mat, &x[n], &y[n]);
                     key[n++] = side_key[side];
                   }
               }

             if (n == 2 && _giza_trace_add (trace, key[0], x[0], y[0],
                                            key[1], x[1], y[1]))
               return 1;
           }
       }
    }

  return 0;
}

/**
 * Draws contours of data at each of the levels, as lines that are as long as
 * possible. If blank is not NULL, cells that have that value at a corner are
 * left out. If straight is true, the lines go straight from side to side of a cell.
 * source is the name of the calling function for error messages.
 *
 * If ncont_in is positive, contours at negative levels are dashed and the
 * others are solid. If it is negative, there are -ncont_in levels and they are
 * all drawn in the current line style.
 *
 * Nothing is drawn if the range is not valid. There is a warning only if blank
 * is NULL, because PGCONT has one and PGCONB does not. PGCONS, which has none
 * either, checks the range before.
 */
static void
_giza_draw_contours (const char *source, int sizex, int sizey,
                     const double *data, int i1, int i2, int j1, int j2,
                     int ncont_in, const double *cont, const double *affine,
                     const double *blank, int straight)
{
  /* sizey is the row count. Cells are addressed with stride sizex. */
  if (!_giza_check_contour_range (blank ? NULL : source, sizex, sizey,
                                  i1, i2, j1, j2) || ncont_in == 0)
    return;

  giza_trace_t *trace = _giza_trace_new (sizex, sizey);
  if (!trace)
    {
      _giza_error (source, "memory allocation failed");
      return;
    }

  /* start buffering */
  int oldBuf;
  giza_get_buffering(&oldBuf);
  giza_begin_buffer ();

  /* Get the affine matrix ready */
  cairo_matrix_t mat;
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_matrix_init (&mat, affine[0], affine[1], affine[2], affine[3],
                   affine[4], affine[5]);
  cairo_transform (Dev[id].context, &mat);
  cairo_get_matrix (Dev[id].context, &mat);
  _giza_set_trans (GIZA_TRANS_IDEN);

  const int ncont      = abs(ncont_in);
  const int auto_style = (ncont_in > 0);
  int k, ls;
  giza_get_line_style (&ls);

  for (k = 0; k < ncont; ++k)
    {
      if (_giza_contour_level (trace, sizex, data, i1, i2, j1, j2, cont[k],
                               blank, straight, &mat))
        {
          _giza_error (source, "memory allocation failed");
          break;
        }

      /* compute what the line style should be */
      if (auto_style)
        giza_set_line_style (cont[k] < 0. ? GIZA_LS_SHORT_DASH : GIZA_LS_SOLID);
      _giza_trace_stroke (trace);
    }

  _giza_trace_free (trace);

  /* restore the transformation */
  _giza_set_trans (oldTrans);

  /* make sure line style returned to previous value */
  if (auto_style)
    giza_set_line_style (ls);

  /* restore buffering and stroke */
  if (!oldBuf)
    giza_end_buffer ();

  giza_flush_device ();
}

void
giza_contour (int sizex, int sizey, const double* data, int i1,
             int i2, int j1, int j2, int ncont_in, const double* cont,
             const double *affine)
{
  if (!_giza_check_device_ready ("giza_contour"))
    return;

  _giza_draw_contours ("giza_contour", sizex, sizey, data, i1, i2, j1, j2,
                       ncont_in, cont, affine, NULL, 0);
}

void
giza_contour_float (int sizex, int sizey, const float* data, int i1,
             int i2, int j1, int j2, int ncont, const float* cont, const float *affine)
{
  if (!_giza_check_contour_range ("giza_contour_float", sizex, sizey,
                                  i1, i2, j1, j2) || ncont == 0)
    return;

  double *ddata = malloc(sizeof(double) * sizex * sizey);
  double *dcont = malloc(sizeof(double) * abs(ncont));
  double daffine[6];
  int i, j;

  if (!ddata || !dcont) {
    _giza_error("giza_contour_float", "memory allocation failed");
    free(ddata);
    free(dcont);
    return;
  }

  for (j=j1; j<=j2; j++) {
      for (i=i1; i<=i2; i++) {
          ddata[j*sizex+i] = (double) data[j*sizex+i];
      }
  }

  for (i=0; i<abs(ncont); i++) {
      dcont[i] = (double) cont[i];
  }

  for (i=0; i<6; i++) {
     daffine[i] = (double) affine[i];
  }

  giza_contour (sizex, sizey, ddata, i1, i2, j1, j2, ncont, dcont, daffine);
  free(ddata);
  free(dcont);
}

/*
 * giza_contour_blanked -- contour with blanking
 *
 * Same as giza_contour but skips cells where any corner value equals blank.
 */
void
giza_contour_blanked (int sizex, int sizey, const double* data, int i1,
             int i2, int j1, int j2, int ncont_in, const double* cont,
             const double *affine, double blank)
{
  if (!_giza_check_device_ready ("giza_contour_blanked"))
    return;

  _giza_draw_contours ("giza_contour_blanked", sizex, sizey, data, i1, i2, j1,
                       j2, ncont_in, cont, affine, &blank, 0);
}

void
giza_contour_blanked_float (int sizex, int sizey, const float* data, int i1,
             int i2, int j1, int j2, int ncont, const float* cont,
             const float *affine, float blank)
{
  if (!_giza_check_contour_range (NULL, sizex, sizey, i1, i2, j1, j2)
      || ncont == 0)
    return;

  double *ddata = malloc(sizeof(double) * sizex * sizey);
  double *dcont = malloc(sizeof(double) * abs(ncont));
  double daffine[6];
  int i, j;

  if (!ddata || !dcont) {
    _giza_warning("giza_contour_blanked_float", "memory allocation failed");
    free(ddata);
    free(dcont);
    return;
  }

  for (j=j1; j<=j2; j++) {
      for (i=i1; i<=i2; i++) {
          ddata[j*sizex+i] = (double) data[j*sizex+i];
      }
  }

  for (i=0; i<abs(ncont); i++) {
      dcont[i] = (double) cont[i];
  }

  for (i=0; i<6; i++) {
     daffine[i] = (double) affine[i];
  }

  giza_contour_blanked (sizex, sizey, ddata, i1, i2, j1, j2, ncont, dcont, daffine,
                        (double) blank);
  free(ddata);
  free(dcont);
}

/**
 * PGCONS, or PGCONB if blank is not NULL. As in PGPLOT, the contours go straight from
 * side to side of a cell and have the current line style, whatever the sign of ncont,
 * and there is no warning if the range is not valid. They are joined to lines like
 * the others, so that dashes go on around a contour.
 */
static void
_giza_draw_pgplot_contours (int sizex, int sizey, const float *data, int i1, int i2,
                            int j1, int j2, int ncont, const float *cont,
                            const float *affine, const float *blank)
{
  char *source = blank ? "PGCONB" : "PGCONS";
  double daffine[6], dblank = blank ? *blank : 0.;
  double *ddata, *dcont;
  int i, j;

  if (!_giza_check_contour_range (NULL, sizex, sizey, i1, i2, j1, j2)
      || ncont == 0)
    return;
  if (!_giza_check_device_ready (source))
    return;

  ddata = malloc (sizeof (*ddata) * sizex * sizey);
  dcont = malloc (sizeof (*dcont) * abs (ncont));
  if (!ddata || !dcont)
    {
      _giza_error (source, "memory allocation failed");
      free (ddata);
      free (dcont);
      return;
    }

  for (j = j1; j <= j2; j++)
    for (i = i1; i <= i2; i++)
      ddata[(long) j*sizex + i] = data[(long) j*sizex + i];
  for (i = 0; i < abs (ncont); i++)
    dcont[i] = cont[i];
  for (i = 0; i < 6; i++)
    daffine[i] = affine[i];

  _giza_draw_contours (source, sizex, sizey, ddata, i1, i2, j1, j2, -abs (ncont),
                       dcont, daffine, blank ? &dblank : NULL, 1);
  free (ddata);
  free (dcont);
}

void
_giza_draw_pgcons (int sizex, int sizey, const float *data, int i1, int i2, int j1, int j2,
                   int ncont, const float *cont, const float *affine)
{
  _giza_draw_pgplot_contours (sizex, sizey, data, i1, i2, j1, j2, ncont, cont, affine,
                              NULL);
}

void
_giza_draw_pgconb (int sizex, int sizey, const float *data, int i1, int i2, int j1, int j2,
                   int ncont, const float *cont, const float *affine, float blank)
{
  _giza_draw_pgplot_contours (sizex, sizey, data, i1, i2, j1, j2, ncont, cont, affine,
                              &blank);
}

/*
 * giza_contour_fill -- fill between two contour levels
 *
 * Uses marching squares to fill the region where c1 <= data <= c2
 * for each grid cell. Linear interpolation along edges.
 */

/* Helper: interpolate along an edge between two grid values */
static double _interp_frac(double v1, double v2, double level)
{
  if (fabs(v2 - v1) < 1.0e-30) return 0.5;
  return (level - v1) / (v2 - v1);
}

void
giza_contour_fill (int sizex, int sizey, const double* data, int i1,
             int i2, int j1, int j2, double c1, double c2,
             const double *affine)
{
  if (!_giza_check_device_ready ("giza_contour_fill"))
    return;

  /* sizey is the row count. Cells are addressed with stride sizex.
   * Like PGCONF, there is no warning if the range or the levels are not valid. */
  if (!_giza_check_contour_range (NULL, sizex, sizey, i1, i2, j1, j2))
    return;
  if (c1 >= c2)
    return;

  cairo_matrix_t mat;

  int oldBuf;
  giza_get_buffering(&oldBuf);
  giza_begin_buffer ();

  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_matrix_init (&mat, affine[0], affine[1], affine[2], affine[3],
                   affine[4], affine[5]);
  cairo_transform (Dev[id].context, &mat);
  cairo_get_matrix (Dev[id].context, &mat);
  _giza_set_trans (GIZA_TRANS_IDEN);

  int i, j;
  double xpen = 0., ypen = 0.;
  int filled = 0;
  for (j = j1; j < j2; j++)
    {
      for (i = i1; i < i2; i++)
        {
          /* Grid cell corners: (i,j), (i+1,j), (i+1,j+1), (i,j+1) */
          double d[4];
          d[0] = data[j*sizex+i];         /* bottom-left  */
          d[1] = data[j*sizex+(i+1)];     /* bottom-right */
          d[2] = data[(j+1)*sizex+(i+1)]; /* top-right    */
          d[3] = data[(j+1)*sizex+i];     /* top-left     */

          /* Corner positions in grid coordinates (0.5 offset for pixel centers) */
          double cx[4], cy[4];
          cx[0] = i + 0.5;     cy[0] = j + 0.5;
          cx[1] = i + 1 + 0.5; cy[1] = j + 0.5;
          cx[2] = i + 1 + 0.5; cy[2] = j + 1 + 0.5;
          cx[3] = i + 0.5;     cy[3] = j + 1 + 0.5;

          /* Build a polygon representing the region c1 <= data <= c2 in this cell.
           * Walk around the four edges. For each edge (from corner A to corner B):
           *   - If A is inside [c1,c2], emit A
           *   - If crossing c1 or c2 boundary, emit intersection point
           */
          double px[16], py[16];
          int np = 0;
          int nbefore = 0;  /* points before those of the last edge */

          int e;
          for (e = 0; e < 4; e++)
            {
              if (e == 3)
                nbefore = np;
              int e2 = (e + 1) % 4;
              double va = d[e], vb = d[e2];
              int a_in = (va >= c1 && va <= c2);

              if (a_in && np < 16) {
                px[np] = cx[e]; py[np] = cy[e]; np++;
              }

              /* Check crossings of c1 and c2 along this edge */
              /* We need to emit intersections in order from A to B */
              double t_c1 = -1.0, t_c2 = -1.0;

              if ((va < c1 && vb > c1) || (va > c1 && vb < c1))
                t_c1 = _interp_frac(va, vb, c1);
              if ((va < c2 && vb > c2) || (va > c2 && vb < c2))
                t_c2 = _interp_frac(va, vb, c2);

              /* Emit in order of parameter t */
              double t1, t2;
              if (t_c1 >= 0.0 && t_c2 >= 0.0) {
                if (t_c1 < t_c2) { t1=t_c1; t2=t_c2; }
                else              { t1=t_c2; t2=t_c1; }
                if (np < 16) {
                  px[np] = cx[e] + t1*(cx[e2]-cx[e]);
                  py[np] = cy[e] + t1*(cy[e2]-cy[e]);
                  np++;
                }
                if (np < 16) {
                  px[np] = cx[e] + t2*(cx[e2]-cx[e]);
                  py[np] = cy[e] + t2*(cy[e2]-cy[e]);
                  np++;
                }
              } else if (t_c1 >= 0.0 && np < 16) {
                px[np] = cx[e] + t_c1*(cx[e2]-cx[e]);
                py[np] = cy[e] + t_c1*(cy[e2]-cy[e]);
                np++;
              } else if (t_c2 >= 0.0 && np < 16) {
                px[np] = cx[e] + t_c2*(cx[e2]-cx[e]);
                py[np] = cy[e] + t_c2*(cy[e2]-cy[e]);
                np++;
              }
            }

          if (np >= 3)
            {
              /* Transform polygon to device coords and fill */
              int p;
              double tx, ty;
              tx = px[0]; ty = py[0];
              cairo_matrix_transform_point(&mat, &tx, &ty);
              cairo_move_to(Dev[id].context, tx, ty);
              for (p = 1; p < np; p++) {
                tx = px[p]; ty = py[p];
                cairo_matrix_transform_point(&mat, &tx, &ty);
                cairo_line_to(Dev[id].context, tx, ty);
              }
              cairo_close_path(Dev[id].context);

              /* pgconf.f starts from the top left corner */
              xpen = px[nbefore % np];
              ypen = py[nbefore % np];
              cairo_matrix_transform_point(&mat, &xpen, &ypen);
              filled = 1;
            }
        }
    }

  _giza_fill_solid_polygon ();
  if (filled)
    _giza_put_pen (xpen, ypen);

  _giza_set_trans (oldTrans);
  if (!oldBuf) giza_end_buffer ();
  giza_flush_device ();
}

void
giza_contour_fill_float (int sizex, int sizey, const float* data, int i1,
             int i2, int j1, int j2, float c1, float c2, const float *affine)
{
  if (!_giza_check_contour_range (NULL, sizex, sizey, i1, i2, j1, j2))
    return;

  double *ddata = malloc(sizeof(double) * sizex * sizey);
  double daffine[6];
  int i, j;

  if (!ddata) {
    _giza_warning("giza_contour_fill_float", "memory allocation failed");
    return;
  }

  for (j=j1; j<=j2; j++) {
      for (i=i1; i<=i2; i++) {
          ddata[j*sizex+i] = (double) data[j*sizex+i];
      }
  }

  for (i=0; i<6; i++) {
     daffine[i] = (double) affine[i];
  }

  giza_contour_fill (sizex, sizey, ddata, i1, i2, j1, j2,
                     (double) c1, (double) c2, daffine);
  free(ddata);
}

/*
 * giza_contour_labelled -- contour with labels
 *
 * Traces a single contour level and places text labels along the contour.
 * intval: spacing in grid cells between labels
 * minint: minimum grid cells between labels
 * label: text string to draw
 *
 * The spacing is measured along each line of the contour separately. The first
 * label is half of intval from the start of the line, so that lines shorter
 * than that have no label.
 */

/* A label on a contour */
typedef struct
{
  double x, y;    /* position in grid units */
  double angle;   /* direction of the contour on the page, in degrees */
  double along;   /* distance along the contour on the page, in device units */
} giza_contour_label_t;

/**
 * Finds the places for labels along the line that was last taken from the
 * trace: one at a distance of first from its start, then one at every interval.
 * On a closed line the last label is at least minint from the first one. The
 * distances are in grid units; mat transforms them to device units.
 *
 * Returns the number of labels, or -1 if there is no memory for them. The
 * caller frees the array of labels
 */
static int
_giza_place_labels (const giza_trace_t *trace, int npoints, int closed,
                    double interval, double first, double minint,
                    const cairo_matrix_t *mat, giza_contour_label_t **labels)
{
  const int npieces = closed ? npoints : npoints - 1;
  double x1, y1, x2, y2, length = 0., along = 0., next = first, last;
  int i, nlabels = 0;

  *labels = NULL;

  _giza_trace_get_point (trace, 0, &x1, &y1);
  for (i = 1; i <= npieces; i++)
    {
      _giza_trace_get_point (trace, i % npoints, &x2, &y2);
      length += hypot (x2 - x1, y2 - y1);
      x1 = x2;
      y1 = y2;
    }

  last = closed ? length + first - minint : length;
  if (last < first)
    return 0;

  *labels = malloc ((size_t) ((last - first) / interval + 2.)
                    * sizeof (**labels));
  if (!*labels)
    return -1;

  length = 0.;
  _giza_trace_get_point (trace, 0, &x1, &y1);
  for (i = 1; i <= npieces && next <= last; i++)
    {
      double dx, dy, piece, xpage, ypage, page;

      _giza_trace_get_point (trace, i % npoints, &x2, &y2);
      dx = x2 - x1;
      dy = y2 - y1;
      piece = hypot (dx, dy);
      xpage = dx;
      ypage = dy;
      cairo_matrix_transform_distance (mat, &xpage, &ypage);
      page = hypot (xpage, ypage);

      while (next <= length + piece && next <= last)
        {
          const double t = (next - length) / piece;
          giza_contour_label_t *label = &(*labels)[nlabels++];

          label->x = x1 + t*dx;
          label->y = y1 + t*dy;
          /* device coordinates increase down the page */
          label->angle = atan2 (-ypage, xpage) * 180.0 / M_PI;
          label->along = along + t*page;
          next += interval;
        }

      length += piece;
      along += page;
      x1 = x2;
      y1 = y2;
    }

  return nlabels;
}

/**
 * Strokes the line that was last taken from the trace, leaving gaps of the
 * given width on the page centered on the labels
 */
static void
_giza_stroke_between_labels (const giza_trace_t *trace, int npoints, int closed,
                             int nlabels, const giza_contour_label_t *labels,
                             double width, const cairo_matrix_t *mat)
{
  const int npieces = closed ? npoints : npoints - 1;
  double x1, y1, x2, y2, start = 0.;
  int i, k = 0;

  _giza_trace_get_point (trace, 0, &x1, &y1);
  cairo_matrix_transform_point (mat, &x1, &y1);
  cairo_move_to (Dev[id].context, x1, y1);

  for (i = 1; i <= npieces; i++)
    {
      double length, end, pen = 0.;

      _giza_trace_get_point (trace, i % npoints, &x2, &y2);
      cairo_matrix_transform_point (mat, &x2, &y2);
      length = hypot (x2 - x1, y2 - y1);
      if (length <= 0.)
        continue;
      end = start + length;

      /* Gaps that begin on this piece, or began on an earlier one. t1 and t2 are
       * the ends of the gap, and pen is where the line has reached, as fractions
       * of the piece */
      while (k < nlabels && labels[k].along - 0.5*width < end)
        {
          const double t1 = (labels[k].along - 0.5*width - start) / length;
          const double t2 = (labels[k].along + 0.5*width - start) / length;

          if (t1 > pen)
            cairo_line_to (Dev[id].context, x1 + t1*(x2 - x1), y1 + t1*(y2 - y1));
          if (t2 > 1.)
            break;
          cairo_move_to (Dev[id].context, x1 + t2*(x2 - x1), y1 + t2*(y2 - y1));
          pen = t2;
          k++;
        }

      if (k == nlabels || labels[k].along - 0.5*width >= end)
        cairo_line_to (Dev[id].context, x2, y2);

      start = end;
      x1 = x2;
      y1 = y2;
    }

  if (closed && nlabels == 0)
    cairo_close_path (Dev[id].context);
  _giza_stroke ();
}

void
giza_contour_labelled (int sizex, int sizey, const double* data, int i1,
             int i2, int j1, int j2, double c,
             const double *affine, const char *label,
             int intval, int minint)
{
  if (!_giza_check_device_ready ("giza_contour_labelled"))
    return;

  /* sizey is the row count. Cells are addressed with stride sizex. */
  if (!_giza_check_contour_range ("giza_contour_labelled", sizex, sizey,
                                  i1, i2, j1, j2))
    return;

  if (intval <= 0) intval = 20;
  if (minint <= 0) minint = 10;

  /* the points are in grid units, in which the labels are spaced */
  giza_trace_t *trace = _giza_trace_new (sizex, sizey);
  if (!trace || _giza_contour_level (trace, sizex, data, i1, i2, j1, j2, c,
                                     NULL, 0, NULL))
    {
      _giza_error ("giza_contour_labelled", "memory allocation failed");
      _giza_trace_free (trace);
      return;
    }

  int oldBuf;
  giza_get_buffering(&oldBuf);
  giza_begin_buffer ();

  cairo_matrix_t mat;
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_matrix_init (&mat, affine[0], affine[1], affine[2], affine[3],
                   affine[4], affine[5]);
  cairo_transform (Dev[id].context, &mat);
  cairo_get_matrix (Dev[id].context, &mat);
  _giza_set_trans (GIZA_TRANS_IDEN);

  const int has_label = (label && label[0]);
  double width = 0., height;
  if (has_label)
    giza_qtextlen (GIZA_UNITS_DEVICE, label, &width, &height);

  int npoints, closed;
  while ((npoints = _giza_trace_next_line (trace, &closed)) > 0)
    {
      giza_contour_label_t *labels = NULL;
      int i, nlabels = 0;

      if (has_label)
        nlabels = _giza_place_labels (trace, npoints, closed,
                                      MAX (intval, minint), 0.5*intval, minint,
                                      &mat, &labels);
      if (nlabels < 0)
        {
          _giza_error ("giza_contour_labelled", "memory allocation failed");
          break;
        }

      _giza_stroke_between_labels (trace, npoints, closed, nlabels, labels,
                                   width, &mat);

      /* The affine maps grid -> world: world_x = affine[4] + affine[0]*lx + affine[2]*ly
       * lx, ly are grid coords; giza_ptext expects world coords. */
      _giza_set_trans(GIZA_TRANS_WORLD);
      for (i = 0; i < nlabels; i++)
        {
          const double lx = labels[i].x, ly = labels[i].y;
          giza_ptext (affine[4] + affine[0]*lx + affine[2]*ly,
                      affine[5] + affine[1]*lx + affine[3]*ly,
                      labels[i].angle, 0.5, label);
        }
      _giza_set_trans(GIZA_TRANS_IDEN);

      /* pgcl.f: the pen follows the line, whether it is drawn there or has a label */
      double xpen, ypen;
      _giza_trace_get_point (trace, closed ? 0 : npoints - 1, &xpen, &ypen);
      cairo_matrix_transform_point (&mat, &xpen, &ypen);
      _giza_put_pen (xpen, ypen);
      free (labels);
    }

  _giza_trace_free (trace);

  /* PGCONL sets the line style at its end */
  _giza_restart_dashes ();

  _giza_set_trans (oldTrans);
  if (!oldBuf) giza_end_buffer ();
  giza_flush_device ();
}

void
giza_contour_labelled_float (int sizex, int sizey, const float* data, int i1,
             int i2, int j1, int j2, float c,
             const float *affine, const char *label,
             int intval, int minint)
{
  if (!_giza_check_contour_range ("giza_contour_labelled_float", sizex, sizey,
                                  i1, i2, j1, j2))
    return;

  double *ddata = malloc(sizeof(double) * sizex * sizey);
  double daffine[6];
  int i, j;

  if (!ddata) {
    _giza_warning("giza_contour_labelled_float", "memory allocation failed");
    return;
  }

  for (j=j1; j<=j2; j++) {
      for (i=i1; i<=i2; i++) {
          ddata[j*sizex+i] = (double) data[j*sizex+i];
      }
  }

  for (i=0; i<6; i++) {
     daffine[i] = (double) affine[i];
  }

  giza_contour_labelled (sizex, sizey, ddata, i1, i2, j1, j2,
                         (double) c, daffine, label, intval, minint);
  free(ddata);
}
