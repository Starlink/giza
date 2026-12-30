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
#include "giza-transforms-private.h"
#include "giza-io-private.h"
#include "giza-stroke-private.h"
#include "giza-window-private.h"
#include "giza-viewport-private.h"
#include "giza-drivers-private.h"
#include "giza-axis-private.h"
#include "giza-tick-private.h"
#include "giza-pgplot-text-private.h"
#include "giza-pen-private.h"
#include "giza.h"
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>

/* An axis of the box, from the lower end of the window to the upper one */
typedef struct
{
  double min, max;
  double lowest, highest;  /* tick that counts as on the axis */
} box_axis_t;

/* The largest error of a number that was given in single precision: half the spacing */
static double
_giza_float_error (double x)
{
  int exponent;

  if (x == 0.)
    return 0.;
  frexp (x, &exponent);
  return ldexp (FLT_EPSILON, exponent - 2);
}

/**
 * Prepares to find the ticks, grid lines and numbers of an axis: those inside the window,
 * with both ends.
 *
 * PGPLOT's interface has the window and the interval in single precision, where 6562.7 is
 * 6562.7002, and the tick at 6562.7 is just outside. A tick counts as on the end if the
 * errors of single precision can explain how far outside it is: the error of the end, and
 * that of the interval for each interval from zero to there. They are much larger than the
 * errors of the calculation itself, where 3 * 0.1 is a little more than 0.3.
 *
 * In double precision a window can be so narrow, such as a day of a Julian date, that these
 * errors are as large as the window. So they count up to a fiftieth of the distance between
 * two ticks. A tick that is moved to the end by so little does not look out of place, and a
 * window in single precision needs that much if its values are some 10000 times its width.
 *
 * Input:
 *  -interval_error :- the relative error of the interval, 0 if it is exact
 *  -spacing        :- the smallest distance between two ticks
 */
static void
_giza_set_box_axis (box_axis_t *axis, double min, double max,
                    double interval_error, double spacing)
{
  const double limit = 0.02 * spacing;

  axis->min = min;
  axis->max = max;
  axis->lowest = min - fmin (limit, _giza_float_error (min) + interval_error * fabs (min));
  axis->highest = max + fmin (limit, _giza_float_error (max) + interval_error * fabs (max));
}

/**
 * Chooses the interval between major ticks: the first round number that is not below a
 * fraction of the length of the axis, by giza_round.
 *
 * An axis whose ends are decimal numbers is often on the limit between two intervals, as a
 * fifth of the length from 0.1 to 1.1 is 0.2. In single precision that length is a little
 * more than 1. So a length counts as on the limit if the errors of single precision in the
 * two ends can explain the difference, which also covers those of the calculation itself.
 * They are large in a narrow window at large values, as for the ticks above, and count up to
 * a thousandth of the length. A window in single precision needs that much if its values are
 * some 8000 times its width.
 *
 * Output:
 *  -nsub :- the number of parts that minor ticks divide the interval into
 */
static double
_giza_choose_interval (double fraction, double min, double max, int *nsub)
{
  const double length = max - min;
  const double error = fmin (0.001 * length, _giza_float_error (min) + _giza_float_error (max));
  int nsub_longer;
  const double interval = giza_round (fraction * (length - error), nsub);
  const double longer = giza_round (fraction * (length + error), &nsub_longer);

  /* If they differ the length is on the limit between them. As in pgrnd.f the interval is
   * then the limit itself, but from 1 up a power of ten gives twice that. */
  if (longer > interval && longer > 1. && nsub_longer == 2)
    {
      *nsub = nsub_longer;
      return longer;
    }
  return interval;
}

/* Whether a tick is on the axis. One that is on an end is moved to it, as nothing is drawn
 * outside the frame. */
static int
_giza_tick_is_on_axis (const box_axis_t *axis, double *value)
{
  if (*value < axis->lowest || *value > axis->highest)
    return 0;
  *value = fmax (axis->min, fmin (axis->max, *value));
  return 1;
}

/* The multiples of an interval that can be on the axis. The first can be before it, as there
 * can be ticks after a power of ten that is not on the axis itself. */
static void
_giza_get_multiples (const box_axis_t *axis, double interval, int *i1, int *i2)
{
  const double first = floor (axis->lowest / interval);
  const double last = floor (axis->highest / interval);

  /* none if their number, counted from zero, is more than an int holds, or if the interval
   * is zero, as giza_round makes it for a very narrow window */
  *i1 = 1;
  *i2 = 0;
  if (first > INT_MIN && last < INT_MAX)
    {
      *i1 = (int) first;
      *i2 = (int) last;
    }
}

/**
 * Finds the last tick or grid line of an axis in the order of pgbox.f, which goes from the left
 * or lower edge of the frame to the other one. On a logarithmic axis it takes the powers of ten
 * one by one, with the ticks between two of them always from 2 to 9. So if the axis is reversed
 * the last tick is not the one next to the edge.
 *
 * Input:
 *  -interval :- the distance between two ticks, or between two powers of ten
 *  -nsub     :- every how many intervals there is a major tick
 *  -logTab   :- the logarithms of 1 to 9, or NULL if there are no ticks at them
 *
 * Output:
 *  -major    :- whether it is a major tick
 *  -value    :- its place on the axis
 *
 * Returns 0 if there is none.
 */
static int
_giza_find_last_tick (const box_axis_t *axis, int reversed, double interval, int nsub,
                      const double *logTab, int *major, double *value)
{
  int i1, i2, j;
  long long k;

  _giza_get_multiples (axis, interval, &i1, &i2);
  for (k = 0; k <= (long long) i2 - i1 + 1; k++)
    for (j = logTab ? 8 : 0; j >= 0; j--)
      {
        const long long i = reversed ? i1 - 1 + k + (j == 0) : i2 - k;

        *value = (i + (logTab ? logTab[j] : 0.)) * interval;
        if (_giza_tick_is_on_axis (axis, value))
          {
            *major = j == 0 && i % nsub == 0;
            return 1;
          }
      }
  return 0;
}

/**
 * Keeps the pen of the last number in the order of pgbox.f, which is the order in which they are
 * drawn if the axis is not reversed. If it is, that is the first one, or the last one of those
 * after the first power of ten.
 *
 * Input:
 *  -i    :- the multiple of the interval, or the power of ten, of the number just drawn
 *
 * Input and output:
 *  -last :- that of the number whose pen is kept, and INT_MIN if there is none
 */
static void
_giza_keep_pen_of_label (giza_pen_t *pen, int reversed, int i, int *last)
{
  if (reversed && *last != INT_MIN && *last != i)
    return;
  *pen = Dev[id].pen;
  *last = i;
}

/**
 * Drawing: giza_box
 *
 * Synopsis: Annotates the viewport with labelled axis/frame
 *
 * Input:
 *  -xopt  :- String of options for the x-axis.
 *            The options may be in any order. See
 *            below for details
 *  -xtick :- The distance, in world coordinates,
 *            between major ticks on the x-axis.
 *            If 0.0 the interval is chosen
 *            by giza_box.
 *  -nxsub :- The number of minor ticks to be placed
 *            between each major tick. If 0 the
 *            number is chosen by giza_box.
 *  -yopt  :- Similar to xopt but for the y-axis.
 *  -ytick :- Similar to xtick but for the y-axis.
 *  -nysub :- Similar to nxsub but for the y-axis.
 *
 * Options:
 *  -A :- Draw the axis.
 *  -B :- Draw the bottom or left edge of the frame.
 *  -C :- Draw the top or right edge of the frame.
 *  -T :- Draw major ticks.
 *  -S :- Draw minor ticks.
 *  -N :- Label the axis (conventional, below/left viewport)
 *  -M :- Put labels in the unconvential location (above/right viewport)
 *  -V :- Orient numeric y labels vertically (only
 *        applies to left and right axis).
 *  -G :- Draw grid lines at major intervals
 *  -M :- Write numeric labels above x-axis or to right of y-axis
 *        instead of usual position
 *  -L :- Label axis logarithmically
 *  -I :- 'Invert' tick marks, draw them outside the viewport
 *  -P :- extend ("Project") major tick marks outside the box (ignored if
 *        option I is specified).
 */
void
giza_box (const char *xopt, double xtick, int nxsub,
          const char *yopt, double ytick, int nysub)
{
  if (!_giza_check_device_ready ("giza_box"))
    return;

  _giza_expand_clipping ();

  int oldBuf;
  giza_get_buffering(&oldBuf);

  /* Table of log10() values for log axis ticks */
  double logTab[9];
  int k;
  for (k = 0; k < 9; k++)
    {
      logTab[k] = log10 (k + 1);
    }

  /* Begin buffering */
  giza_begin_buffer ();

  int xdraw_axis = 0, xdraw_bottom = 0, xdraw_top = 0, xdraw_majticks = 0, xdraw_minticks = 0, xdraw_labels = 0,
      xdraw_log = 0, xdraw_grid = 0, xdraw_invert = -1, xdraw_project = 0, xlabel_unconventional = 0;

  int ydraw_axis = 0, ydraw_left = 0, ydraw_right = 0, ydraw_majticks = 0, ydraw_minticks = 0, ydraw_labels = 0,
      ydraw_vertical = 0, ydraw_log = 0, ydraw_grid = 0, ydraw_invert = -1, ydraw_project = 0, ylabel_unconventional = 0;

  double xintervalMaj, xintervalMin, xval, xratio;
  double yintervalMaj, yintervalMin, yval, yratio;
  double xerror = 0., yerror = 0.; /* relative, of an interval from the caller */
  box_axis_t xaxis, yaxis;
  int nMinTicksx, major;
  int nMinTicksy;
  double majTickL, subTickL, currentTickL;
  char tmp[100];
  int i, i1, i2, j, jmax;
  double win_cx, win_cy, theta_deg;
  double xtick_x_bottom, xtick_y_bottom, xtick_x_top, xtick_y_top;
  double ytick_x_left, ytick_y_left, ytick_x_right, ytick_y_right;
  double xtick_x_ax, xtick_y_ax, ytick_x_ax, ytick_y_ax;
  int xedge_bottom, xedge_top, yedge_left, yedge_right, xedge_axis, yedge_axis;
  int xnumber_format = Dev[id].number_format, ynumber_format = Dev[id].number_format;
  /* where pgbox.f leaves the pen. It draws the frame first, so that it only matters if there
   * is nothing else. */
  giza_pen_t pen = Dev[id].pen;
  const giza_pen_t oldPen = pen;
  int last_label, only_frame = 1;
  /* get a normalized local copy of Dev[id].Win into Win such that xmin <= xmax AND ymin <= ymax
   * otherwise axes with negative increment to the right won't display ANY tickmarks */
  giza_window_t *pWin = &Dev[id].Win, Win = *pWin;

  if( Win.xmax < Win.xmin ) {
    Win.xmin = pWin->xmax;
    Win.xmax = pWin->xmin;
  }
  if( Win.ymax < Win.ymin ) {
    Win.ymin = pWin->ymax;
    Win.ymax = pWin->ymin;
  }

  /* World coordinates at each frame edge (user window, not sorted Win).
   * Win is sorted ascending for tick interval math; ticks attach to these edges, and
   * numbers are placed by how far they are from the first of them. */
  double const win_x_left   = pWin->xmin;
  double const win_x_right  = pWin->xmax;
  double const win_y_bottom = pWin->ymin;
  double const win_y_top    = pWin->ymax;

  /* set x-options */
  for (i = 0; xopt[i]; i++)
    {
      switch (xopt[i])
       {
       case ('a'):
       case ('A'):
         /* Check the axis will be inside the box! */
         if (Win.ymin < 0 && Win.ymax > 0)
           xdraw_axis = 1;
         break;
       case ('b'):
       case ('B'):
         xdraw_bottom = 1;
         break;
       case ('c'):
       case ('C'):
         xdraw_top = 1;
         break;
       case ('t'):
       case ('T'):
         xdraw_majticks = 1;
         break;
       case ('s'):
       case ('S'):
         xdraw_minticks = 1;
         break;
        /* Any of nmNM means labels need to be drawn. mM says to do so unconventionally. */
       case ('n'):
       case ('m'):
       case ('N'):
       case ('M'):
         xdraw_labels = 1;
         xlabel_unconventional = (xopt[i]=='m' || xopt[i]=='M');
         break;
       case ('l'):
       case ('L'):
         xdraw_log = 1;
         break;
       case ('g'):
       case ('G'):
         xdraw_grid = 1;
         break;
       case ('i'):
       case ('I'):
         xdraw_invert = 1;
         break;
       case ('p'):
       case ('P'):
         xdraw_project = -1;
         break;
        case ('1'):
          xnumber_format = GIZA_NUMBER_FORMAT_DEC;
          break;
        case ('2'):
          xnumber_format = GIZA_NUMBER_FORMAT_EXP;
          break;
       default:
         break;
       }
    }

  /* set y-options */
  for (i = 0; yopt[i]; i++)
    {
      switch (yopt[i])
       {
       case ('a'):
       case ('A'):
         /* check the axis will be in the box! */
         if (Win.xmin < 0 && Win.xmax > 0)
           ydraw_axis = 1;
         break;
       case ('b'):
       case ('B'):
         ydraw_left = 1;
         break;
       case ('c'):
       case ('C'):
         ydraw_right = 1;
         break;
       case ('t'):
       case ('T'):
         ydraw_majticks = 1;
         break;
       case ('s'):
       case ('S'):
         ydraw_minticks = 1;
         break;
        /* Any of nmNM means labels need to be drawn. mM says to do so unconventionally. */
       case ('n'):
       case ('m'):
       case ('N'):
       case ('M'):
         ydraw_labels = 1;
         ylabel_unconventional = (yopt[i]=='m' || yopt[i]=='M');
         break;
       case ('v'):
       case ('V'):
         ydraw_vertical = 1;
         break;
       case ('l'):
       case ('L'):
         ydraw_log = 1;
         break;
       case ('g'):
       case ('G'):
         ydraw_grid = 1;
         break;
       case ('i'):
       case ('I'):
         ydraw_invert = 1;
         break;
       case ('p'):
       case ('P'):
         ydraw_project = 1;
         break;
        case ('1'):
          ynumber_format = GIZA_NUMBER_FORMAT_DEC;
          break;
        case ('2'):
          ynumber_format = GIZA_NUMBER_FORMAT_EXP;
          break;
       default:
         break;
       }
    }
  /* Note: -P :- extend ("Project") major tick marks outside the box (ignored if
                 option I is specified).
    In this code: invert<0 is default so >0 means option was specified */
  if ( xdraw_invert>0 )
     xdraw_project = 0;
  if ( ydraw_invert>0 )
     ydraw_project = 0;

  /* distance of the numbers from the box, in character heights */
  double disp_bottom = 1.2, disp_top = 0.8;
  double disp_left = .7, disp_right = 1.2, disp_vertical = .7;

  /* how far major ticks extend past each side of the box, in their length */
  double project_bottom = xdraw_project, project_top = xdraw_project;
  double project_left = ydraw_project, project_right = ydraw_project;

  /* the distances and lengths in pgbox.f */
  if (Dev[id].page.units_per_inch > 0.)
    {
      const double xoutside = xdraw_invert > 0 ? 0.3 : 0.;
      const double youtside = ydraw_invert > 0 ? 0.3 : 0.;

      disp_bottom = 1.2 + xoutside;
      disp_top = 0.7 + xoutside;
      disp_left = 0.7 + youtside;
      disp_right = 1.2 + youtside;
      disp_vertical = 0.7 + youtside;

      project_bottom = xdraw_project ? -0.5 : 0.;
      project_left = ydraw_project ? -0.5 : 0.;
      project_top = project_right = 0.;
    }

  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);

  win_cx = 0.5 * (pWin->xmin + pWin->xmax);
  win_cy = 0.5 * (pWin->ymin + pWin->ymax);

  xedge_bottom = _giza_axis_tick_vectors (win_x_left, win_y_bottom,
                                          win_x_right, win_y_bottom,
                                          &theta_deg, &xtick_x_bottom,
                                          &xtick_y_bottom);
  xedge_top = _giza_axis_tick_vectors (win_x_right, win_y_top,
                                       win_x_left, win_y_top,
                                       &theta_deg, &xtick_x_top,
                                       &xtick_y_top);
  yedge_left = _giza_axis_tick_vectors (win_x_left, win_y_bottom,
                                        win_x_left, win_y_top,
                                        &theta_deg, &ytick_x_left,
                                        &ytick_y_left);
  yedge_right = _giza_axis_tick_vectors (win_x_right, win_y_top,
                                         win_x_right, win_y_bottom,
                                         &theta_deg, &ytick_x_right,
                                         &ytick_y_right);
  xedge_axis = _giza_axis_tick_vectors (Win.xmin, 0., Win.xmax, 0.,
                                        &theta_deg, &xtick_x_ax,
                                        &xtick_y_ax);
  yedge_axis = _giza_axis_tick_vectors (0., Win.ymin, 0., Win.ymax,
                                        &theta_deg, &ytick_x_ax,
                                        &ytick_y_ax);

  /* set major tick length in pixels */
  majTickL = _giza_major_tick_length ();
  subTickL = 0.;

  /* convert to world coords */
  cairo_device_to_user_distance (Dev[id].context, &subTickL, &majTickL);
  majTickL = -majTickL;

  /* set minor tick length as a fraction of the major tick length */
  subTickL = majTickL * 0.5;

  /* Choose x tick intervals. The viewport is a part of the panel. */
  if (xdraw_log)
    {
      nMinTicksx = 1;
      xintervalMaj = 1.;
    }
  else if (_giza_equal(xtick,0.))
    {
      xintervalMaj =
       7. * _giza_char_width () /
        ((Dev[id].VP.xmax - Dev[id].VP.xmin)*Dev[id].panelwidth);
      if (xintervalMaj > 0.2)
       xintervalMaj = 0.2;
      if (xintervalMaj < 0.05)
       xintervalMaj = 0.05;
      xintervalMaj = _giza_choose_interval (xintervalMaj, Win.xmin, Win.xmax,
                                            &nMinTicksx);
    }
  else
    {
      /* only the size of the interval matters, as in PGPLOT */
      xintervalMaj = fabs (xtick);
      xerror = _giza_float_error (xtick) / xintervalMaj;
      nMinTicksx = nxsub;
    }
  if (nMinTicksx < 1 || !xdraw_minticks)
    nMinTicksx = 1;
  xintervalMin = xintervalMaj / (double) nMinTicksx;
  _giza_set_box_axis (&xaxis, Win.xmin, Win.xmax, xerror,
                      xdraw_log ? 1. - logTab[8] : xintervalMin);

  /* Only enter tick drawing if (1) any of the ticks/grid must be drawn AND
     (2) at least one of top, bottom or axis must be drawn because the ticks
     can only be drawn on any/all of these lines */
  if ((xdraw_majticks || xdraw_minticks || xdraw_grid) && (xdraw_axis || xdraw_bottom || xdraw_top))
    {
      _giza_get_multiples (&xaxis, xintervalMin, &i1, &i2);
      jmax = 0;
      if (xdraw_log)
       jmax = 8;

      for (i = i1; i <= i2; i++)
        {
          /* If log axis ticks always have 9 minor ticks */
          for (j = 0; j <= jmax; j++)
            {
              /* log axis ticks are major when j = 0 */
              major = (i % nMinTicksx == 0) && xdraw_majticks && (j == 0);
              currentTickL = subTickL;
              if (major)
                currentTickL = majTickL;
              xval = (i + logTab[j]) * xintervalMin;

              /* don't draw over axis or outside the box */
              if ((xdraw_axis && i == 0 && j == 0) || !_giza_tick_is_on_axis (&xaxis, &xval))
                continue;
              /* are we supposed to draw this tick anyway? */
              if ( !((major && xdraw_majticks) || xdraw_minticks) )
                continue;
              /* draw the tick(s) everywhere where requested to */
              /* bottom */
              if (xdraw_bottom && xedge_bottom)
                {
                  _giza_box_draw_tick (xval, win_y_bottom, currentTickL, major,
                                       xdraw_invert, (major ? project_bottom : 0.), 0,
                                       xtick_x_bottom, xtick_y_bottom,
                                       win_cx, win_cy);
                }
              /* grid */
              if (xdraw_grid && major)
                {
                  cairo_move_to (Dev[id].context, xval, win_y_bottom);
                  cairo_line_to (Dev[id].context, xval, win_y_top);
                }
              /* axis */
              else if (xdraw_axis && xedge_axis)
                {
                  _giza_box_draw_tick (xval, 0., currentTickL, major,
                                       xdraw_invert, 0., 1,
                                       xtick_x_ax, xtick_y_ax,
                                       win_cx, win_cy);
                }
              /* top */
              if (xdraw_top && xedge_top)
                {
                  _giza_box_draw_tick (xval, win_y_top, currentTickL, major,
                                       xdraw_invert, (major ? project_top : 0.), 0,
                                       xtick_x_top, xtick_y_top,
                                       win_cx, win_cy);
                }
            }
        }
      _giza_stroke ();
    }

  /* where the last grid line ends, or the last tick at the top, on the axis or at the bottom */
  if (xdraw_grid
      && _giza_find_last_tick (&xaxis, win_x_left > win_x_right, xintervalMaj, 1, NULL, &major, &xval))
    {
      _giza_put_pen (xval, win_y_top);
      only_frame = 0;
    }
  if ((xdraw_majticks || xdraw_minticks) && (xdraw_axis || xdraw_bottom || xdraw_top)
      && _giza_find_last_tick (&xaxis, win_x_left > win_x_right, xintervalMin, nMinTicksx,
                               xdraw_log && xdraw_minticks ? logTab : NULL, &major, &xval))
    {
      currentTickL = xdraw_majticks && major ? majTickL : subTickL;
      if (xdraw_invert > 0)
        currentTickL = -currentTickL;
      _giza_put_pen (xval, xdraw_top ? win_y_top
                     : xdraw_axis ? currentTickL : win_y_bottom + currentTickL);
      only_frame = 0;
    }
  pen = Dev[id].pen;

  /* X labels */
  last_label = INT_MIN;
  if (xdraw_labels)
    {
      _giza_get_multiples (&xaxis, xintervalMaj, &i1, &i2);

      for (i = i1; i <= i2; i++)
       {
         xval = i * xintervalMaj;
          /* don't draw label if outside frame */
         if (!_giza_tick_is_on_axis (&xaxis, &xval))
            continue;
         xratio = (xval - win_x_left) / (win_x_right - win_x_left);
          if (xdraw_log)
            {
              _giza_format_log_tick (i, xnumber_format, tmp, sizeof(tmp));
            }
          else
            {
              _giza_format_tick (i, xintervalMaj, xnumber_format, tmp, sizeof(tmp));
            }

          if (xlabel_unconventional)
            giza_annotate ("T", disp_top, xratio, 0.5, tmp);
          else
            giza_annotate ("B", disp_bottom, xratio, 0.5, tmp);
          _giza_keep_pen_of_label (&pen, win_x_left > win_x_right, i, &last_label);
          only_frame = 0;
       }
      _giza_stroke ();
    }

  /* extra labels for log axis, which pgbox.f has only with option S */
  if (xdraw_labels && xdraw_log && (Win.xmax - Win.xmin < 2.)
      && (xdraw_minticks || !_giza_text_is_pgplot ()))
    {
      last_label = INT_MIN;
      _giza_get_multiples (&xaxis, xintervalMin, &i1, &i2);
      for (i = i1; i <= i2; i++)
       {
         for (j = 1; j <= 4; j += 3)
           {
             xval = (i + logTab[j]) * xintervalMin;
             if (_giza_tick_is_on_axis (&xaxis, &xval))
              {
                xratio = (xval - win_x_left) / (win_x_right - win_x_left);
                giza_format_number (j+1, i, xnumber_format, tmp, sizeof(tmp));

                  if (xlabel_unconventional)
                    giza_annotate ("T", disp_top, xratio, 0.5, tmp);
                  else
                    giza_annotate ("B", disp_bottom, xratio, 0.5, tmp);
                  _giza_keep_pen_of_label (&pen, win_x_left > win_x_right, i, &last_label);
                  only_frame = 0;
              }
           }
       }
    }

  Dev[id].pen = pen;

  /* set major tick length in pixels */
  majTickL = _giza_major_tick_length ();
  subTickL = 0.;
  /* convert to world coords */
  cairo_device_to_user_distance (Dev[id].context, &majTickL, &subTickL);

  /* set minor tick as a fraction of the major length */
  subTickL = majTickL * 0.5;

  /* Choose y tick intervals */
  if (ydraw_log)
    {
      nMinTicksy = 1;
      yintervalMaj = 1.;
    }
  else if (_giza_equal(ytick,0.))
    {
      yintervalMaj =
       7. * _giza_char_width () /
        ((Dev[id].VP.ymax - Dev[id].VP.ymin) * Dev[id].panelheight);
      if (yintervalMaj > 0.2) yintervalMaj = 0.2;
      if (yintervalMaj < 0.05) yintervalMaj = 0.05;
      yintervalMaj = _giza_choose_interval (yintervalMaj, Win.ymin, Win.ymax,
                                            &nMinTicksy);
    }
  else
    {
      /* only the size of the interval matters, as in PGPLOT */
      yintervalMaj = fabs (ytick);
      yerror = _giza_float_error (ytick) / yintervalMaj;
      nMinTicksy = nysub;
    }
  if (nMinTicksy < 1 || !ydraw_minticks)
    nMinTicksy = 1;
  yintervalMin = yintervalMaj / (double) nMinTicksy;
  _giza_set_box_axis (&yaxis, Win.ymin, Win.ymax, yerror,
                      ydraw_log ? 1. - logTab[8] : yintervalMin);

  /* Draw y ticks (see above under x ticks) */
  if ((ydraw_majticks || ydraw_minticks || ydraw_grid) && (ydraw_axis || ydraw_left || ydraw_right))
    {
      _giza_get_multiples (&yaxis, yintervalMin, &i1, &i2);
      jmax = 0;
      if (ydraw_log)
       jmax = 8;

      for (i = i1; i <= i2; i++)
        {
          for (j = 0; j <= jmax; j++)
            {
              major = (i % nMinTicksy == 0) && ydraw_majticks && (j == 0);
              currentTickL = subTickL;
              if (major)
                currentTickL = majTickL;
              yval = (i + logTab[j]) * yintervalMin;

              /* don't draw over the axis or outside the box */
              if ((ydraw_axis && i == 0 && j == 0) || !_giza_tick_is_on_axis (&yaxis, &yval))
                continue;

              if ( !((major && ydraw_majticks) || ydraw_minticks) )
                continue;
                /* left */
              if (ydraw_left && yedge_left)
                {
                  _giza_box_draw_tick (win_x_left, yval, currentTickL, major,
                                       ydraw_invert, (major ? project_left : 0.), 0,
                                       ytick_x_left, ytick_y_left,
                                       win_cx, win_cy);
                }
              /* grid */
              if (ydraw_grid && major)
                {
                  cairo_move_to (Dev[id].context, win_x_left, yval);
                  cairo_line_to (Dev[id].context, win_x_right, yval);
                }
              /* axis */
              else if (ydraw_axis && yedge_axis)
                {
                  _giza_box_draw_tick (0., yval, currentTickL, major,
                                       ydraw_invert, 0., 1,
                                       ytick_x_ax, ytick_y_ax,
                                       win_cx, win_cy);
                }
              /* right */
              if (ydraw_right && yedge_right)
                {
                  _giza_box_draw_tick (win_x_right, yval, currentTickL, major,
                                       ydraw_invert, (major ? project_right : 0.), 0,
                                       ytick_x_right, ytick_y_right,
                                       win_cx, win_cy);
                }
            }
        }
      _giza_stroke ();
      Dev[id].pen = pen;
    }

  /* as above, at the right, on the axis or at the left */
  if (ydraw_grid
      && _giza_find_last_tick (&yaxis, win_y_bottom > win_y_top, yintervalMaj, 1, NULL, &major, &yval))
    {
      _giza_put_pen (win_x_right, yval);
      only_frame = 0;
    }
  if ((ydraw_majticks || ydraw_minticks) && (ydraw_axis || ydraw_left || ydraw_right)
      && _giza_find_last_tick (&yaxis, win_y_bottom > win_y_top, yintervalMin, nMinTicksy,
                               ydraw_log && ydraw_minticks ? logTab : NULL, &major, &yval))
    {
      currentTickL = ydraw_majticks && major ? majTickL : subTickL;
      if (ydraw_invert > 0)
        currentTickL = -currentTickL;
      _giza_put_pen (ydraw_right ? win_x_right
                     : ydraw_axis ? currentTickL : win_x_left + currentTickL, yval);
      only_frame = 0;
    }
  pen = Dev[id].pen;

  /* Label Y */
  last_label = INT_MIN;
  if (ydraw_labels)
    {
      _giza_get_multiples (&yaxis, yintervalMaj, &i1, &i2);

      for (i = i1; i <= i2; i++)
       {
         yval = i * yintervalMaj;
          /* don't draw label if outside frame */
         if (!_giza_tick_is_on_axis (&yaxis, &yval))
            continue;
         yratio = (yval - win_y_bottom) / (win_y_top - win_y_bottom);
          if (ydraw_log)
            {
              _giza_format_log_tick (i, ynumber_format, tmp, sizeof(tmp));
            }
          else
            {
              _giza_format_tick (i, yintervalMaj, ynumber_format, tmp, sizeof(tmp));
            }

          if (ylabel_unconventional)
            {
              if (ydraw_vertical)
                giza_annotate ("RV", disp_vertical, yratio, 0., tmp);
              else
                giza_annotate ("R", disp_right, yratio, 0.5, tmp);
            }
          else
            {
              if (ydraw_vertical)
                giza_annotate ("LV", disp_vertical, yratio, 1., tmp);
              else
                giza_annotate ("L", disp_left, yratio, 0.5, tmp);
            }
          _giza_keep_pen_of_label (&pen, win_y_bottom > win_y_top, i, &last_label);
          only_frame = 0;
       }
    }

  /* extra labels for log axis */
  if (ydraw_labels && ydraw_log && (Win.ymax - Win.ymin < 2.)
      && (ydraw_minticks || !_giza_text_is_pgplot ()))
    {
      last_label = INT_MIN;
      _giza_get_multiples (&yaxis, yintervalMin, &i1, &i2);
      for (i = i1; i <= i2; i++)
       {
         for (j = 1; j <= 4; j += 3)
           {
             yval = (i + logTab[j]) * yintervalMin;
             if (_giza_tick_is_on_axis (&yaxis, &yval))
              {
                yratio = (yval - win_y_bottom) / (win_y_top - win_y_bottom);
                giza_format_number (j+1, i, ynumber_format, tmp, sizeof(tmp));

                  if (ylabel_unconventional)
                    {
                      if (ydraw_vertical)
                        giza_annotate ("RV", disp_vertical, yratio, 0., tmp);
                      else
                        giza_annotate ("R", disp_right, yratio, 0.5, tmp);
                    }
                  else
                    {
                      if (ydraw_vertical)
                        giza_annotate ("LV", disp_vertical, yratio, 1., tmp);
                      else
                        giza_annotate ("L", disp_left, yratio, 0.5, tmp);
                    }
                  _giza_keep_pen_of_label (&pen, win_y_bottom > win_y_top, i, &last_label);
                  only_frame = 0;
              }
           }
       }
    }

  /* draw the bottom of the box */
  if (xdraw_bottom)
    {
      cairo_move_to (Dev[id].context, win_x_left, win_y_bottom);
      cairo_line_to (Dev[id].context, win_x_right, win_y_bottom);
    }

  /* draw the right of the box */
  if (ydraw_right)
    {
      cairo_move_to (Dev[id].context, win_x_right, win_y_bottom);
      cairo_line_to (Dev[id].context, win_x_right, win_y_top);
    }

  /* draw the top of the box */
  if (xdraw_top)
    {
      cairo_move_to (Dev[id].context, win_x_right, win_y_top);
      cairo_line_to (Dev[id].context, win_x_left, win_y_top);
    }

  /* draw the left of the box */
  if (ydraw_left)
    {
      cairo_move_to (Dev[id].context, win_x_left, win_y_top);
      cairo_line_to (Dev[id].context, win_x_left, win_y_bottom);
    }

  /* draw the x axis */
  if (xdraw_axis)
    {
      cairo_move_to (Dev[id].context, Win.xmin, 0.);
      cairo_line_to (Dev[id].context, Win.xmax, 0.);
    }

  /* draw the y axis */
  if (ydraw_axis)
    {
      cairo_move_to (Dev[id].context, 0., Win.ymin);
      cairo_line_to (Dev[id].context, 0., Win.ymax);
    }

  /* stroke all the paths */
  int lc;
  giza_get_line_cap (&lc);
  giza_set_line_cap (CAIRO_LINE_CAP_SQUARE);
  _giza_stroke ();
  giza_set_line_cap (lc);

  /* the lines of the frame, in the reverse of their order */
  Dev[id].pen = only_frame ? oldPen : pen;
  if (only_frame && ydraw_axis)
    _giza_put_pen (0., win_y_top);
  else if (only_frame && xdraw_axis)
    _giza_put_pen (win_x_right, 0.);
  else if (only_frame && ydraw_left)
    _giza_put_pen (win_x_left, win_y_bottom);
  else if (only_frame && xdraw_top)
    _giza_put_pen (win_x_left, win_y_top);
  else if (only_frame && ydraw_right)
    _giza_put_pen (win_x_right, win_y_top);
  else if (only_frame && xdraw_bottom)
    _giza_put_pen (win_x_right, win_y_bottom);
  _giza_set_trans (oldTrans);

  /* end buffer if it was not on before this function call */
  if (!oldBuf)
    {
      giza_end_buffer ();
    }

  giza_flush_device ();

  /* Restore clipping */
  giza_set_viewport (Dev[id].VP.xmin, Dev[id].VP.xmax, Dev[id].VP.ymin, Dev[id].VP.ymax);
}

/**
 * Drawing: giza_box_float
 *
 * Synopsis: Same functionality as giza_box but takes floats instead of doubles.
 *
 * See Also: giza_box
 */
void
giza_box_float (const char *xopt, float xtick, int nxsub,
              const char *yopt, float ytick, int nysub)
{
  if (!_giza_check_device_ready ("giza_plot_box"))
    return;

  giza_box (xopt, (double) xtick, nxsub, yopt, (double) ytick, nysub);
}

/**
 * Works out which intervals in which to draw ticks.
 */
void
_giza_tick_intervals (double xmin, double xmax, double xinterval, int *i1,
                    int *i2)
{
  double xlow, xhigh;

  xlow  = xmin / xinterval;
  xhigh = xmax / xinterval;

  *i1 = _giza_nint (xlow);
  *i2 = _giza_nint (xhigh);
}

/**
 * Finds the smallest 'round' number not less than |x|, where round is
 * defined as 2, 5, or 10 times a power of ten.
 *
 * Input:
 *  -x    :- The number to be rounded
 *  -nsub :- A nice number of minor ticks to put between the 'round' number
 *
 * Return: The smallest 'round' number.
 */
double
giza_round (double x, int *nsub)
{
  int i, ilog;
  double frac, pwr, xlog, xx;
  double nice[] = { 2, 5, 10 };

  if (fabs (x) < GIZA_ZERO_FLOAT)
    {
      *nsub = 2;
      return 0;
    }

  xx = x;
  if (x < 0)
    xx = -x;
  xlog = log10 (xx);
  ilog = (int) xlog;
  if (xlog < 0)
    ilog = ilog - 1;
  pwr = pow (10.0, ilog);
  frac = xx / pwr;

  /* Inclusive comparisons; nice tick multiples are 2, 5, and 10. */
  i = 2;
  if (frac <= nice[1])
    i = 1;
  if (frac <= nice[0])
    i = 0;
  *nsub = 5;
  if (i == 0)
    *nsub = 2;
  if (x < 0)
    return -pwr * nice[i];
  return pwr * nice[i];
}

/**
 * Same as giza_round but accepts floats
 */
float
giza_round_float (float x, int *nsub)
{
  float result;
  result = (float) giza_round((double) x, nsub);
  return result;
}
