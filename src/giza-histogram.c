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
#include "giza-io-private.h"
#include "giza-transforms-private.h"
#include "giza-fill-private.h"
#include "giza-pen-private.h"
#include "giza-stroke-private.h"
#include <giza.h>
#include <stdlib.h>

/* The number of the bin that a value is in, from 0, or -1 if it is in none */
static int
_giza_find_bin (double value, double min, double bin_width, int nbin)
{
  const double bin = (value - min) / bin_width;

  /* the conversion to int turns -0.5 into 0, and is not defined for a
     number that is too large or not a number */
  return bin >= 0. && bin < nbin ? (int) bin : -1;
}

/**
 * Device: giza_histogram
 *
 * Synopsis: Plot a histogram (unbinned)
 *
 * Input:
 *  -n    :- number of data values
 *  -dat  :- data (n values)
 *  -min  :- minimum data value to use in histogram
 *  -max  :- maximum data value to use in histogram
 *  -nbin :- number of bins
 *  -flag :- flag to indicate page changes, see below
 *
 * See Also: giza_histogram_binned, giza_histogram_float
 *
 *  Flag:
 *   -0   :- giza_histogram calls giza_environment to set up new plotting page
 *   -1   :- plot in current window and viewport
 *   -2   :- with filled area style, calls giza_environment
 *   -3   :- with filled area style, in current window and viewport
 *   -4   :- bins drawn as simple outlines, as in giza_histogram_binned, calls giza_environment
 *   -5   :- bins drawn as simple outlines, but in current window and viewport
 *  Other values treated as 1
 *
 */
void
giza_histogram (int n, const double *dat, double min, double max, int nbin, int flag)
{
  if (!_giza_check_device_ready ("giza_histogram"))
    return;

  int i,ibin;
  int nmax = 0;
  double bin_width = (max - min)/((double) nbin);
  int ninbin[nbin];
  for (ibin=0;ibin<nbin;ibin++)
    {
      ninbin[ibin] = 0;
    }

  for (i=0;i<n;i++)
    {
      ibin = _giza_find_bin (dat[i], min, bin_width, nbin);
      if (ibin >= 0)
        {
          ninbin[ibin] += 1;
          if (ninbin[ibin] > nmax) nmax = ninbin[ibin];
        }
    }

  double xmin,xmax,ymin,ymax;
  int nval,oldFill;
  ymax = nmax;
  ymax = giza_round(1.01*ymax, &nval);
  giza_get_fill(&oldFill);

  if (flag % 2 == 0) giza_set_environment(min,max,0.,(double) ymax,0,0);

  /* set up plotting environment and options */
  switch (flag)
    {
    case 5:
    default:
      giza_set_fill(GIZA_FILL_HOLLOW);
      break;
    case 2:
    case 3:
      giza_set_fill(GIZA_FILL_SOLID);
      break;
    }

  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);

  /* plot the bars of the histogram */
  if (flag == 2 || flag == 3)
    {
      /* filled style: draw the whole histogram as a single closed
       * staircase polygon and fill it once. Filling each bar as a
       * separate polygon leaves antialiased seams between adjacent
       * bars (two half-covered edges do not sum to full coverage) */
      cairo_move_to (Dev[id].context, min, 0.);
      for (ibin=0;ibin<nbin;ibin++)
        {
           xmin = min + ibin*bin_width;
           xmax = xmin + bin_width;
           ymax = (double) ninbin[ibin];
           cairo_line_to (Dev[id].context, xmin, ymax);
           cairo_line_to (Dev[id].context, xmax, ymax);
        }
      cairo_line_to (Dev[id].context, max, 0.);
      cairo_close_path (Dev[id].context);
      _giza_fill ();
    }
  else
    {
      for (ibin=0;ibin<nbin;ibin++)
        {
           xmin = min + ibin*bin_width;
           xmax = xmin + bin_width;
           ymin = 0.;
           ymax = (double) ninbin[ibin];

           /* plot only 3 sides of the rectangle for all except the last */
           cairo_move_to (Dev[id].context, xmin, ymin);
           cairo_line_to (Dev[id].context, xmin, ymax);
           cairo_line_to (Dev[id].context, xmax, ymax);
           cairo_line_to (Dev[id].context, xmax, ymin);
           cairo_line_to (Dev[id].context, xmin, ymin);
           _giza_fill ();
        }
    }

  /* restore previous fill style */
  giza_set_fill(oldFill);

  /* where pghist.f leaves the pen: at the first corner of the last area, at the end of the
   * last top, or below it */
  if (flag == 2 || flag == 3)
    {
      for (ibin = nbin - 1; ibin >= 0 && ninbin[ibin] == 0; ibin--)
        ;
      if (ibin >= 0)
        _giza_put_pen_after_rectangle (min + ibin*bin_width, min + (ibin + 1)*bin_width,
                                       0., ninbin[ibin]);
    }
  else
    _giza_put_pen (max, (flag == 4 || flag == 5) && nbin > 0 ? ninbin[nbin - 1] : 0.);
  _giza_set_trans (oldTrans);
  giza_flush_device ();
}

/**
 * Device: giza_histogram_float
 *
 * Synopsis: Same as giza_histogram but takes floats
 *
 * See Also: giza_histogram, giza_histogram_binned_float
 *
 */
void
giza_histogram_float (int n, const float *dat, float min, float max, int nbin, int flag)
{
  if (!_giza_check_device_ready ("giza_histogram"))
    return;

  double *ddat = malloc(sizeof(double) * n);
  int i;

  if (!ddat) {
    _giza_error("giza_histogram_float", "memory allocation failed");
    return;
  }

  for (i=0;i<n;i++) {
      ddat[i] = (double) dat[i];
  }
  giza_histogram(n, ddat, (double) min, (double) max, nbin, flag);
  free(ddat);

}

/**
 * PGHIST: as giza_histogram, with the lines and areas of pghist.f, which also refuses more
 * than 200 bins, for which it has no room.
 *
 * With flag 0 and 1 a bin has its sides, but only an empty one a line at zero. With 2 and 3
 * each bin that is not empty is a rectangle in the current fill style, and with 4 and 5 one
 * line goes along the tops, without the side of the last bin. The flags that are even start a
 * page. Any other flag draws no bins.
 */
void
_giza_draw_pgplot_histogram (int n, const float *dat, float min, float max, int nbin, int flag)
{
  double bin_width, x1, x2 = min, last = 0.;
  int *counts, i, most = 0, nsub, fill, oldTrans;

  if (n < 1 || max <= min || nbin < 1)
    {
      _giza_warning ("PGHIST", "Invalid arguments, no histogram drawn");
      return;
    }
  if (!_giza_check_device_ready ("PGHIST"))
    return;

  counts = calloc ((size_t) nbin, sizeof (int));
  if (!counts)
    {
      _giza_error ("PGHIST", "memory allocation failed");
      return;
    }
  bin_width = ((double) max - min) / nbin;
  for (i = 0; i < n; i++)
    {
      const int bin = _giza_find_bin (dat[i], min, bin_width, nbin);

      if (bin < 0)
        continue;
      counts[bin]++;
      most = MAX (most, counts[bin]);
    }

  if (flag % 2 == 0)
    giza_set_environment (min, max, 0., giza_round (1.01 * most, &nsub), 0, 0);

  giza_get_fill (&fill);
  oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);
  if (flag / 2 != 1 || fill == GIZA_FILL_SOLID)
    cairo_move_to (Dev[id].context, min, 0.);

  for (i = 0; i < nbin; i++)
    {
      const double count = counts[i];

      x1 = x2;
      x2 = min + (i + 1) * bin_width;
      if (flag / 2 == 0)
        {
          if (count > last)
            {
              cairo_move_to (Dev[id].context, x1, last);
              cairo_line_to (Dev[id].context, x1, count);
            }
          else if (count > 0.)
            cairo_move_to (Dev[id].context, x1, count);
          if (count > 0.)
            cairo_line_to (Dev[id].context, x2, count);
          cairo_line_to (Dev[id].context, x2, 0.);
        }
      else if (flag / 2 == 1 && fill == GIZA_FILL_SOLID)
        {
          /* one area for all of the bins, as smooth edges between two areas would show */
          cairo_line_to (Dev[id].context, x1, count);
          cairo_line_to (Dev[id].context, x2, count);
        }
      else if (flag / 2 == 1 && count > 0.)
        giza_rectangle (x1, x2, 0., count);
      else if (flag / 2 == 2)
        {
          if (count > 0. || last > 0.)
            cairo_line_to (Dev[id].context, x1, count);
          if (count > 0.)
            cairo_line_to (Dev[id].context, x2, count);
          else
            cairo_move_to (Dev[id].context, x2, 0.);
        }
      last = count;
    }

  if (flag / 2 == 0 || flag / 2 == 2)
    {
      _giza_put_pen_at_end_of_path ();
      _giza_stroke ();
    }
  else if (flag / 2 == 1 && fill == GIZA_FILL_SOLID)
    {
      cairo_line_to (Dev[id].context, max, 0.);
      cairo_close_path (Dev[id].context);
      _giza_fill ();
      for (i = nbin - 1; i >= 0 && counts[i] == 0; i--)
        ;
      if (i >= 0)
        _giza_put_pen_after_rectangle (min + i * bin_width, min + (i + 1) * bin_width, 0.,
                                       counts[i]);
    }
  cairo_new_path (Dev[id].context);

  free (counts);
  _giza_set_trans (oldTrans);
  giza_flush_device ();
}

/**
 * Device: giza_histogram_binned
 *
 * Synopsis: Plot a histogram of already binned data. Each bin is a rectangle from zero
 * to its value, as drawn by giza_rectangle with the current fill style.
 *
 * Input:
 *  -n      :- number of bins
 *  -x      :- x values of bins
 *  -dat    :- data values for each bin
 *  -center :- if true (1) x values correspond to centre of each bin
 *
 * See Also: giza_histogram, giza_histogram_binned_float
 *
 */
void
giza_histogram_binned (int n, const double *x, const double *dat, int centre)
{
  if (!_giza_check_device_ready ("giza_histogram_binned"))
    return;

  if (n < 2) return;

  int i;
  double xmin, xmax, ymin, ymax;
  double offset = (double) centre;
  double dx;

  /* plot the bars of the histogram */
  for (i=0;i<n;i++)
    {
       if (i==n-1) {
         dx = x[i] - x[i-1];
       } else {
         dx = x[i+1] - x[i];
       }
       xmin = x[i] - 0.5*offset*dx;
       xmax = xmin + dx;
       ymin = 0.;
       ymax = dat[i];

       giza_rectangle(xmin,xmax,ymin,ymax);
    }

}

/**
 * Device: giza_histogram_binned_float
 *
 * Synopsis: Same as giza_histogram_binned but takes floats
 *
 * See Also: giza_histogram, giza_histogram_binned_float
 *
 */
void
giza_histogram_binned_float (int n, const float *x, const float *dat, int centre)
{
  if (!_giza_check_device_ready ("giza_histogram_binned"))
    return;

  /* convert arrays to double precision */
  double *ddat = malloc(sizeof(double) * n);
  double *dx = malloc(sizeof(double) * n);
  int i;

  if (!ddat || !dx) {
    _giza_error("giza_histogram_binned_float", "memory allocation failed");
    free(ddat);
    free(dx);
    return;
  }

  for (i=0;i<n;i++) {
      ddat[i] = (double) dat[i];
      dx[i]   = (double) x[i];
  }

  /* call the usual double precision routine */
  giza_histogram_binned(n, dx, ddat, centre);
  free(ddat);
  free(dx);

}

/**
 * PGBIN: draws one line along the tops of the bins, with a vertical step between
 * neighbors. The fill style has no effect on it, and a dash pattern goes on from one
 * bin to the next.
 *
 * Input:
 *  -n      :- number of bins. If it is less than 2 nothing is drawn
 *  -x      :- x values of bins, which can go up or down
 *  -dat    :- data values for each bin
 *  -centre :- if true, the edge between two bins is half way between their x values,
 *             and otherwise each x value is the edge where its bin starts
 *
 * At the ends of the line, a bin with its x value at the center has its two edges at
 * the same distance from it, and otherwise the last bin is as wide as the one before it.
 */
void
_giza_draw_bin_tops (int n, const float *x, const float *dat, int centre)
{
  if (n < 2)
    return;
  if (!_giza_check_device_ready ("PGBIN"))
    return;

  int i;
  double edge = centre ? x[0] - 0.5 * ((double) x[1] - x[0]) : x[0];

  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);

  cairo_move_to (Dev[id].context, edge, dat[0]);
  for (i = 0; i < n; i++)
    {
      const double width = i < n - 1 ? (double) x[i + 1] - x[i] : (double) x[i] - x[i - 1];

      cairo_line_to (Dev[id].context, edge, dat[i]);
      edge = x[i] + (centre ? 0.5 * width : width);
      cairo_line_to (Dev[id].context, edge, dat[i]);
    }

  _giza_stroke ();

  _giza_set_trans (oldTrans);
  giza_flush_device ();
}
