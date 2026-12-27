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
#include "giza-text-private.h"
#include "giza-pgplot-text-private.h"
#include "giza-set-font-private.h"
#include "giza-transforms-private.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <giza.h>

/**
 * Text: giza_qtext
 *
 * Synopsis: Returns the co-ordinates of a box bounding the given string if printed by giza_ptext.
 * The box follows the vertical extent of what is drawn: it includes descenders and subscripts,
 * and does not reach the baseline if all of the text is above it (e.g. a superscript on its own).
 * On a device with GIZA_PAGE_STYLE_PGPLOT it is PGPLOT's box, which has a margin around what is
 * drawn. Blanks at the ends are outside it, and those after the text have no effect on the
 * justification. The four corners are at the start of the text if nothing is drawn.
 *
 * Input:
 *  -x     :- The x-coord of the text in world-coords
 *  -y     :- The y-coord of the text in world-coords
 *  -angle :- The angle to draw the text at, in degrees
 *  -just  :- The horizontal justification of the string. 0. for left-justified, 1. for right-justified
 *  -text  :- The text to be drawn
 *  -xbox  :-
 *  -ybox  :- Set to the world co-ords of the bounding box
 */
void
giza_qtext (double x, double y, double angle, double just, const char *text, double xbox[4], double ybox[4])
{
  double xstart, ystart;

  if (!_giza_check_device_ready ("giza_qtext"))
    {
      return;
    }

  char *trimmed = _giza_trim_pgplot_text (text);
  _giza_text_box (x, y, angle, just, trimmed ? trimmed : text, xbox, ybox, &xstart, &ystart);
  free (trimmed);
}

/**
 * Computes the bounding box of a string, and the world coords of the point
 * on the baseline at which drawing should start. The start point is not in
 * general a corner of the box, as the lower edge of the box follows the text.
 */
void
_giza_text_box (double x, double y, double angle, double just, const char *text,
                double xbox[4], double ybox[4], double *xstart, double *ystart)
{
  /* save the character height (can be changed during superscript/subscripting) */
  double ch;
  giza_get_character_height (&ch);

  cairo_save (Dev[id].context);

  /* save the font (can be changed by \rm \fn \fc during text write) */
  giza_saved_font_t font;
  _giza_save_font (&font);

  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_user_to_device (Dev[id].context, &x, &y);

  /* Set the rotation matrix */
  /*double theta = -angle * GIZA_DEG_TO_RAD; */
  /*Dev[id].fontAngle = theta; */
  /*cairo_matrix_t mat; */
  /*cairo_get_font_matrix (Dev[id].context, &mat); */
  /*cairo_matrix_rotate (&mat, theta); */
  /*cairo_set_font_matrix (Dev[id].context, &mat); */

  double left, right, width, height, depth;
  _giza_set_trans (GIZA_TRANS_IDEN);
  cairo_move_to (Dev[id].context, 0., 0.);
  _giza_measure_text (text, &left, &right, &width, &height, &depth);

  /* grqtxt.f leaves room for the thickness of the lines that it draws with. The room
   * is in units of its characters' grid at the size of the string, so superscripts,
   * the font and the line width have no part in it. */
  if (Dev[id].page.units_per_inch > 0. && left < right)
    {
      const double unit = _giza_char_height () / 32.5;

      left -= GIZA_MARGIN_PGPLOT_X * unit;
      right += GIZA_MARGIN_PGPLOT_X * unit;
      height += GIZA_MARGIN_PGPLOT_Y * unit;
      depth += GIZA_MARGIN_PGPLOT_Y * unit;
    }

  double cosangle = cos(angle * GIZA_DEG_TO_RAD);
  double sinangle = sin(angle * GIZA_DEG_TO_RAD);

  /* start of the baseline, and its end at the right side of the box */
  double xend, yend;
  *xstart = x - width * just * cosangle;
  *ystart = y + width * just * sinangle;
  xend = x + width * (1 - just) * cosangle + (right - width) * cosangle;
  yend = y - width * (1 - just) * sinangle - (right - width) * sinangle;

  /* lower corners are below the baseline by depth, upper ones above by height
     (either can be negative) */
  xbox[0] = *xstart + left * cosangle + depth * sinangle;
  xbox[1] = *xstart + left * cosangle - height * sinangle;
  xbox[2] = xend - height * sinangle;
  xbox[3] = xend + depth * sinangle;

  ybox[0] = *ystart - left * sinangle + depth * cosangle;
  ybox[1] = *ystart - left * sinangle - height * cosangle;
  ybox[2] = yend - height * cosangle;
  ybox[3] = yend + depth * cosangle;

  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_device_to_user (Dev[id].context, &xbox[0], &ybox[0]);
  cairo_device_to_user (Dev[id].context, &xbox[1], &ybox[1]);
  cairo_device_to_user (Dev[id].context, &xbox[2], &ybox[2]);
  cairo_device_to_user (Dev[id].context, &xbox[3], &ybox[3]);
  cairo_device_to_user (Dev[id].context, xstart, ystart);

  cairo_restore (Dev[id].context);

  /* restore font */
  _giza_restore_font (&font);

  /* restore the original character height (and font matrix) */
  giza_set_character_height (ch);
}

/**
 * Text: giza_qtext_float
 *
 * Synopsis: Same as giza_qtext but takes floats
 *
 * See Also: giza_qtext
 */
void
giza_qtext_float (float x, float y, float angle, float just, const char *text, float xbox[4], float ybox[4])
{
  double xboxd[4], yboxd[4];

  giza_qtext ((double) x, (double) y, (double) angle, (double) just, text, xboxd, yboxd);

  xbox[0] = (float) xboxd[0];
  xbox[1] = (float) xboxd[1];
  xbox[2] = (float) xboxd[2];
  xbox[3] = (float) xboxd[3];

  ybox[0] = (float) yboxd[0];
  ybox[1] = (float) yboxd[1];
  ybox[2] = (float) yboxd[2];
  ybox[3] = (float) yboxd[3];
}

/**
 * Text: giza_qtextlen
 *
 * Synopsis: Returns the length of a string as would be printed by giza_ptext in a variety of units
 * (added by DJP). The length is given in the units of both axes: xlen is the length of the string
 * if drawn horizontally, and ylen its length if drawn vertically. Neither is the height of the
 * text, which can be found with giza_qtext.
 *
 * Input:
 *   -units  :- The units in which to return the values
 *   -text   :- The text to be drawn
 *   -xlen   :- The length of the text if drawn in the x-direction
 *   -ylen   :- The length of the text if drawn in the y-direction
 */
void
giza_qtextlen (int units, const char *text, double *xlen, double *ylen)
{
  if(!_giza_check_device_ready("giza_qtextlen"))
    {
      *xlen = 0.;
      *ylen = 0.;
      return;
    }

  /* save the character height (can be changed during superscript/subscripting) */
  double ch;
  giza_get_character_height (&ch);

  cairo_save (Dev[id].context);

  /* save the font (can be changed by \rm \fn \fc during text write) */
  giza_saved_font_t font;
  _giza_save_font (&font);

  _giza_set_trans (GIZA_TRANS_IDEN);
  cairo_move_to (Dev[id].context, 0., 0.);
  double left, right, length, height, depth;
  _giza_measure_text (text, &left, &right, &length, &height, &depth);
  *xlen = length;
  *ylen = length;

  /* got text length in device units: convert as necessary
     to desired units. Normalized units are relative to the
     current panel, as they are for the viewport. */

  switch (units)
    {
    case GIZA_UNITS_NORMALIZED:
      *xlen = *xlen / Dev[id].panelwidth;
      *ylen = *ylen / Dev[id].panelheight;
      break;
    case GIZA_UNITS_PIXELS:
      *xlen = *xlen / Dev[id].deviceUnitsPerPixel;
      *ylen = *ylen / Dev[id].deviceUnitsPerPixel;
      break;
    case GIZA_UNITS_DEVICE:
      break;
    case GIZA_UNITS_MM:
      *xlen = *xlen / Dev[id].deviceUnitsPermm;
      *ylen = *ylen / Dev[id].deviceUnitsPermm;
      break;
    case GIZA_UNITS_INCHES:
      *xlen = *xlen / Dev[id].deviceUnitsPermm / 25.4;
      *ylen = *ylen / Dev[id].deviceUnitsPermm / 25.4;
      break;
    case GIZA_UNITS_WORLD:
      _giza_set_trans (GIZA_TRANS_WORLD);
      cairo_device_to_user_distance (Dev[id].context, xlen, ylen);
      /* lengths are positive even if an axis is reversed */
      *xlen = fabs (*xlen);
      *ylen = fabs (*ylen);
      break;
    default:
      _giza_warning ("giza_get_viewport", "Invalid units, using normalised device units.");
      *xlen = *xlen / Dev[id].panelwidth;
      *ylen = *ylen / Dev[id].panelheight;
      break;
    }

  cairo_restore (Dev[id].context);

  /* restore font */
  _giza_restore_font (&font);

  /* restore the original character height (and font matrix) */
  giza_set_character_height (ch);
}

/**
 * Text: giza_qtextlen_float
 *
 * Synopsis: Same functionality as giza_qtextlen but uses floats
 *
 * See Also: giza_qtextlen
 */
void
giza_qtextlen_float (int units, const char *text, float *xlen, float *ylen)
{
  double xlend = 0., ylend = 0.;
  giza_qtextlen(units, text, &xlend, &ylend);
  *xlen = (float) xlend;
  *ylen = (float) ylend;
}
