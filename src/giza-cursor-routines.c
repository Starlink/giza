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
#include "giza-drivers-private.h"
#include "giza-cursor-private.h"
#include "giza-transforms-private.h"
#include <giza.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define GIZA_MARK_UNORDERED 0
#define GIZA_MARK_ORDERED 1
#define GIZA_MARK_UNORDERED_CHAR 2

/* The number of the point that is nearest to a place on the page */
static int
_giza_nearest_point (int npts, const double *xpts, const double *ypts, double x, double y)
{
  const int oldTrans = _giza_get_trans ();
  double xi, yi, distance, smallest = HUGE_VAL;
  int i, nearest = 0;

  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_user_to_device (Dev[id].context, &x, &y);
  for (i = 0; i < npts; i++)
    {
      xi = xpts[i];
      yi = ypts[i];
      cairo_user_to_device (Dev[id].context, &xi, &yi);
      distance = hypot (xi - x, yi - y);
      if (distance < smallest)
        {
          smallest = distance;
          nearest = i;
        }
    }
  _giza_set_trans (oldTrans);
  return nearest;
}

/* Puts a point into the list, in the order of x or at the end */
static void
_giza_insert_point (int *npts, double *xpts, double *ypts, double x, double y, int ordered)
{
  int i = *npts;

  /* it comes after those with the same x */
  if (ordered == GIZA_MARK_ORDERED)
    for (i = 0; i < *npts && x >= xpts[i]; i++)
      ;
  memmove (&xpts[i + 1], &xpts[i], (*npts - i) * sizeof (*xpts));
  memmove (&ypts[i + 1], &ypts[i], (*npts - i) * sizeof (*ypts));
  xpts[i] = x;
  ypts[i] = y;
  *npts += 1;
}

/* Takes the symbol of a point off the page, or the line between two points. The edges of both are
 * smooth, and a solid line that is wider by a pixel on each side covers those of lines. Some
 * symbols are as large with any line width, and keep faint edges: characters and the polygons -3
 * and below, and in Giza's own style also dots and filled symbols. */
static void
_giza_erase_points (int npts, const double *xpts, const double *ypts, int symbol)
{
  const double pixel = 1. / (Dev[id].deviceUnitsPermm * Dev[id].page.line_unit_mm);
  double lw;
  int ci, ls;

  giza_get_colour_index (&ci);
  giza_get_line_style (&ls);
  giza_get_line_width (&lw);
  giza_set_colour_index (GIZA_BACKGROUND_COLOUR);
  giza_set_line_style (GIZA_LS_SOLID);
  giza_set_line_width (MAX (lw, 1.) + 2. * pixel);
  if (npts > 1)
    giza_line (npts, xpts, ypts);
  else
    giza_single_point (xpts[0], ypts[0], symbol);
  giza_set_colour_index (ci);
  giza_set_line_style (ls);
  giza_set_line_width (lw);
}

/* Takes a point out of the list */
static void
_giza_remove_point (int *npts, double *xpts, double *ypts, int i)
{
  *npts -= 1;
  memmove (&xpts[i], &xpts[i + 1], (*npts - i) * sizeof (*xpts));
  memmove (&ypts[i], &ypts[i + 1], (*npts - i) * sizeof (*ypts));
}

/**
 *  _giza_mark_with_cursor
 *
 *  This is the general (currently internal) routine to which
 *  giza_mark_points, giza_mark_lines etc are merely interfaces
 *
 *  What it draws, which points it adds and deletes, and where the cursor is after that are as
 *  in pgolin.f (points), pgncur.f (points in the order of x) and pglcur.f (lines) of PGPLOT.
 *
 *  PGPLOT has no lines in the order of x, and nothing that returns at a key that it does not know.
 *  A program can call the latter again with the points so far. For both the band goes through all
 *  points and shows them from the start, so that they are not drawn.
 *
 */
void
_giza_mark_with_cursor (int maxpts, int *npts, double* xpts, double* ypts,
                        int symbol, int ordered, int mode, char *ch)
{
  if(!_giza_check_device_ready ("_giza_mark_with_cursor")) /* should be done in parent routines anyway */
    return;

  if (maxpts <= 0)
    {
      _giza_error("_giza_mark_with_cursor","maxpts < 0 on input");
      return;
    }

  const int is_line = mode == GIZA_BAND_LINE;
  const int is_ordered = ordered == GIZA_MARK_ORDERED && !is_line;
  const int has_all = is_line && ordered != GIZA_MARK_UNORDERED;
  /* only a window of the window program can put its cursor somewhere else than at an anchor */
  const int moveCurs = Dev[id].screen != NULL;
  int modein = has_all && *npts > 0 ? mode : GIZA_BAND_NONE;
  double x, y, xanc[1], yanc[1];
  double xmin,xmax,ymin,ymax;
  giza_get_window(&xmin,&xmax,&ymin,&ymax);

  /* plot the points that there are */
  if (is_line && !has_all)
    {
      if (*npts == 1)
        giza_single_point(xpts[0],ypts[0],symbol);
      giza_line(*npts,xpts,ypts);
    }
  else if (!is_line)
    giza_points(*npts,xpts,ypts,symbol);

  /* the cursor starts at the last point, or at the centre of the current viewport */
  if (*npts > 0 && !is_ordered)
    {
      x = xpts[*npts-1];
      y = ypts[*npts-1];
    }
  else
    {
      x = 0.5*(xmin + xmax);
      y = 0.5*(ymin + ymax);
    }

  while(1) {
     int err;

     xanc[0] = x;
     yanc[0] = y;
     if (has_all && *npts > 0) {
        err = _giza_get_key_press (modein, moveCurs, *npts, xpts, ypts, &x, &y, ch);
     } else {
        err = _giza_get_key_press (modein, moveCurs, 1, xanc, yanc, &x, &y, ch);
     }
     /* the points that there are stay if there is no cursor any more */
     if (err)
       return;
     modein = mode;

     if (ch[0]==GIZA_LEFT_CLICK || ch[0]=='A' || ch[0]=='a')
       {
         if (*npts < maxpts)
           {
             _giza_insert_point (npts, xpts, ypts, x, y, ordered);
             if (is_line && *npts > 1)
               {
                 /* draw the committed segment, as PGPLOT PGLCUR does
                  * ("a line is drawn joining each point to the previous") */
                 giza_move(xpts[*npts-2],ypts[*npts-2]);
                 giza_draw(xpts[*npts-1],ypts[*npts-1]);
               } else {
                 giza_single_point(x,y,symbol);
               }
           } else {
             _giza_message("reached array limits, cannot add more points");
           }
       } else if (ch[0]==GIZA_MIDDLE_CLICK || ch[0]=='D' || ch[0]=='d' || *ch == 8 ) {

         if (*npts > 0)
           {
             const int i = is_ordered ? _giza_nearest_point (*npts, xpts, ypts, x, y) : *npts-1;

             if (is_line && *npts > 1)
               {
                 /* back to the point before. If that is the first one the line has covered a part
                  * of its dot, which is drawn anew. */
                 _giza_erase_points (2, &xpts[i-1], &ypts[i-1], symbol);
                 x = xpts[i-1];
                 y = ypts[i-1];
                 giza_move(x,y);
                 if (*npts == 2)
                   {
                     _giza_erase_points (1, &x, &y, symbol);
                     giza_single_point(x,y,symbol);
                   }
               }
             else
               {
                 _giza_erase_points (1, &xpts[i], &ypts[i], symbol);
                 if (is_line)
                   {
                     /* back to where the cursor starts without a point */
                     x = 0.5*(xmin + xmax);
                     y = 0.5*(ymin + ymax);
                   }
                 else if (!is_ordered)
                   {
                     /* so that the point can be put somewhere near */
                     x = xpts[i];
                     y = ypts[i];
                   }
               }
             _giza_remove_point (npts, xpts, ypts, i);
             if (has_all && *npts == 0)
               modein = GIZA_BAND_NONE;
           } else {
             _giza_message("no points left to delete");
           }

       } else if (ch[0]==GIZA_RIGHT_CLICK || ch[0]=='X' || ch[0]=='x' || *ch == 13) {

         return;

       } else if (ch[0]=='q' || *ch == 27 ) {
         /* quit without saving */
         *npts = 0;
         return;

       } else {

         if (ordered == GIZA_MARK_UNORDERED_CHAR) {
            return;
         } else {
           /*printf("char = %i %s\n",*ch,ch); */
           _giza_message("unknown command, use (a)dd (d)elete/backspace, e(x)it or (q)uit/Esc");
         }
       }
  }
}

/**
 * _giza_mark_with_cursor_float
 *
 * Synopsis: Same functionality as _giza_mark_with_cursor, but takes floats
 *
 * See Also: _giza_mark_with_cursor
 */
void
_giza_mark_with_cursor_float (int maxpts, int *npts, float* xpts, float* ypts,
                              int symbol, int ordered, int mode, char *ch)
{
   /* there can be more points than may be added */
   const size_t most = MAX (MAX (maxpts, *npts), 1);
   double *xptsd = malloc (2 * most * sizeof (*xptsd)), *yptsd;
   int i;

   if (!xptsd)
     {
       _giza_error ("_giza_mark_with_cursor_float", "not enough memory for %d points", (int) most);
       return;
     }
   yptsd = xptsd + most;
   for (i = 0; i < *npts; i++)
     {
        xptsd[i] = (double) xpts[i];
        yptsd[i] = (double) ypts[i];
     }

   _giza_mark_with_cursor (maxpts, npts, xptsd, yptsd, symbol, ordered, mode, ch);

   for (i = 0; i < *npts; i++)
     {
        xpts[i] = (float) xptsd[i];
        ypts[i] = (float) yptsd[i];
     }
   free (xptsd);
}


/**
 * Interactive: giza_mark_points
 *
 * Synopsis: Mark a set of points using the cursor
 *
 * Input:
 *  -maxpts   :- maximum number of points that may be accepted
 *  -symbol   :- symbol code for drawing points
 *
 * Input/Output:
 *  -xpts     :- the x-coord of the points
 *  -ypts     :- the y-coord of the anchor point.
 *  -npts     :- number of points entered, should be zero on first call
 *
 * See Also: giza_points
 */
void
giza_mark_points (int maxpts, int *npts, double* xpts, double* ypts, int symbol)
{
  if(!_giza_check_device_ready ("giza_mark_points"))
    return;

  char ch[2] = " ";
  _giza_mark_with_cursor (maxpts, npts, xpts, ypts, symbol, GIZA_MARK_UNORDERED, GIZA_BAND_NONE, ch);
}

/**
 * Interactive: giza_mark_points_float
 *
 * Synopsis: Same functionality as giza_mark_points, but takes floats
 *
 * See Also: giza_mark_points
 */
void
giza_mark_points_float (int maxpts, int *npts, float* xpts, float* ypts, int symbol)
{
   if(!_giza_check_device_ready ("giza_mark_points_float"))
     return;

  char ch[2] = " ";
   _giza_mark_with_cursor_float (maxpts, npts, xpts, ypts, symbol, GIZA_MARK_UNORDERED, GIZA_BAND_NONE, ch);
}

/**
 * Interactive: giza_mark_points_ordered
 *
 * Synopsis: Mark a set of points using the cursor
 *
 * Input:
 *  -maxpts   :- maximum number of points that may be accepted
 *  -symbol   :- symbol code for drawing points
 *
 * Input/Output:
 *  -xpts     :- the x-coord of the points
 *  -ypts     :- the y-coord of the anchor point.
 *  -npts     :- number of points entered, should be zero on first call
 *
 * Note:
 *  Points are returned sorted in order according to the x coordinate
 *
 * See Also: giza_points
 */
void
giza_mark_points_ordered (int maxpts, int *npts, double* xpts, double* ypts, int symbol)
{
  if(!_giza_check_device_ready ("giza_mark_points_ordered"))
    return;

  char ch[2] = " ";
  _giza_mark_with_cursor (maxpts, npts, xpts, ypts, symbol, GIZA_MARK_ORDERED, GIZA_BAND_NONE, ch);
}

/**
 * Interactive: giza_mark_points_ordered_float
 *
 * Synopsis: Same functionality as giza_mark_points_ordered, but takes floats
 *
 * See Also: giza_mark_points
 */
void
giza_mark_points_ordered_float (int maxpts, int *npts, float* xpts, float* ypts, int symbol)
{
   if(!_giza_check_device_ready ("giza_mark_points_ordered_float"))
     return;

   char ch[2] = " ";
   _giza_mark_with_cursor_float (maxpts, npts, xpts, ypts, symbol, GIZA_MARK_ORDERED, GIZA_BAND_NONE, ch);
}

/**
 * Interactive: giza_mark_line
 *
 * Synopsis: Mark a set of points using the cursor
 *
 * Input:
 *  -maxpts   :- maximum number of points that may be accepted
 *
 * Input/Output:
 *  -xpts     :- the x-coord of the points
 *  -ypts     :- the y-coord of the anchor point.
 *  -npts     :- number of points entered, should be zero on first call
 *
 * See Also: giza_mark_points
 */
void
giza_mark_line (int maxpts, int *npts, double* xpts, double* ypts)
{
  if(!_giza_check_device_ready ("giza_mark_line"))
    return;

  char ch[2] = " ";
  _giza_mark_with_cursor (maxpts, npts, xpts, ypts, 1, GIZA_MARK_UNORDERED, GIZA_BAND_LINE, ch);
}

/**
 * Interactive: giza_mark_points_float
 *
 * Synopsis: Same functionality as giza_mark_line, but takes floats
 *
 * See Also: giza_mark_line, giza_mark_points, giza_mark_line_ordered
 */
void
giza_mark_line_float (int maxpts, int *npts, float* xpts, float* ypts)
{
   if(!_giza_check_device_ready ("giza_mark_line_float"))
     return;

   char ch[2] = " ";
   _giza_mark_with_cursor_float (maxpts, npts, xpts, ypts, 1, GIZA_MARK_UNORDERED, GIZA_BAND_LINE, ch);
}

/**
 * Interactive: giza_mark_line_ordered
 *
 * Synopsis: Mark a set of points using the cursor
 *
 * Input:
 *  -maxpts   :- maximum number of points that may be accepted
 *
 * Input/Output:
 *  -xpts     :- the x-coord of the points
 *  -ypts     :- the y-coord of the anchor point.
 *  -npts     :- number of points entered, should be zero on first call
 *
 * Note:
 *  Points are returned sorted in order according to the x coordinate
 *
 * See Also: giza_mark_line, giza_mark_points
 */
void
giza_mark_line_ordered (int maxpts, int *npts, double* xpts, double* ypts)
{
  if(!_giza_check_device_ready ("giza_mark_line_ordered"))
    return;

  char ch[2] = " ";
  _giza_mark_with_cursor (maxpts, npts, xpts, ypts, 1, GIZA_MARK_ORDERED, GIZA_BAND_LINE, ch);
}

/**
 * Interactive: giza_mark_line_ordered_float
 *
 * Synopsis: Same functionality as giza_mark_line_ordered, but takes floats
 *
 * See Also: giza_mark_points
 */
void
giza_mark_line_ordered_float (int maxpts, int *npts, float* xpts, float* ypts)
{
   if(!_giza_check_device_ready ("giza_mark_line_ordered_float"))
     return;

   char ch[2] = " ";
   _giza_mark_with_cursor_float (maxpts, npts, xpts, ypts, 1, GIZA_MARK_ORDERED, GIZA_BAND_LINE, ch);
}

/**
 * Interactive: giza_mark_line_char
 *
 * Synopsis: Same functionality as giza_mark_line, but also returns last character pressed
 *
 * See Also: giza_mark_line
 */
void
giza_mark_line_char (int maxpts, int *npts, double* xpts, double* ypts, char *ch)
{
  if(!_giza_check_device_ready ("giza_mark_line"))
    return;

  _giza_mark_with_cursor (maxpts, npts, xpts, ypts, 1, GIZA_MARK_UNORDERED_CHAR, GIZA_BAND_LINE, ch);
}

/**
 * Interactive: giza_mark_points_float
 *
 * Synopsis: Same functionality as giza_mark_line, but takes floats
 *
 * See Also: giza_mark_line, giza_mark_points, giza_mark_line_ordered
 */
void
giza_mark_line_char_float (int maxpts, int *npts, float* xpts, float* ypts, char *ch)
{
   if(!_giza_check_device_ready ("giza_mark_line_float"))
     return;

   _giza_mark_with_cursor_float (maxpts, npts, xpts, ypts, 1, GIZA_MARK_UNORDERED_CHAR, GIZA_BAND_LINE, ch);
}
