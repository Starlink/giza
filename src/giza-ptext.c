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
#include "giza-device-names-private.h"
#include "giza-drawing-private.h"
#include "giza-line-style-private.h"
#include "giza-text-private.h"
#include "giza-pgplot-text-private.h"
#include "giza-set-font-private.h"
#include "giza-text-background-private.h"
#include "giza-transforms-private.h"
#include "giza-stroke-private.h"
#include "giza-pen-private.h"
#include "giza-drivers-private.h"
#include <giza.h>
#include <math.h>
#include <stdlib.h>

/**
 * Puts the pen where grtext.f leaves it: at the end of the text on its baseline, whether that is
 * where a superscript or subscript ends or not. The text starts at a point in the units of the
 * device and has been drawn, and its end is the current point.
 */
static void
_giza_put_pen_after_text (double xstart, double ystart)
{
  const double cosangle = cos (Dev[id].fontAngle), sinangle = sin (Dev[id].fontAngle);
  const int oldTrans = _giza_get_trans ();
  double x, y, length;

  _giza_set_trans (GIZA_TRANS_IDEN);
  cairo_get_current_point (Dev[id].context, &x, &y);
  length = (x - xstart) * cosangle + (y - ystart) * sinangle;
  _giza_put_pen (xstart + length * cosangle, ystart + length * sinangle);
  _giza_set_trans (oldTrans);
}

/**
 * Text: giza_ptext
 *
 * Synopsis: Draws text at a given position in world coords at a given angle with a given justification.
 *
 * Input:
 *  -x     :- The x world coord.
 *  -y     :- The y world coord.
 *  -angle :- The angle to be drawn at.
 *  -just  :- The justification.
 *  -text  :- The text to be drawn.
 *
 * Text can have PGPLOT's escape sequences, such as \u and \d for a superscript, and
 * markup such as x^{2}, x_i and \alpha. On a device with GIZA_PAGE_STYLE_PGPLOT it is
 * read as PGPLOT reads it: there is no markup, and trailing blanks are left out.
 */
void
giza_ptext (double x, double y, double angle, double just, const char *text)
{
  if (!_giza_check_device_ready ("giza_ptext"))
    {
      return;
    }

  char *trimmed = _giza_trim_pgplot_text (text);
  if (trimmed)
    text = trimmed;

  /* save the character height (can be changed during superscript/subscripting) */
  double ch;
  giza_get_character_height (&ch);

  /* blank text leaves the pen where it is */
  giza_pen_t pen = Dev[id].pen;

  giza_box_t clip;
  _giza_save_context (&clip);

  /* save the font (can be changed by \rm \fn \fc during text write) */
  giza_saved_font_t font;
  _giza_save_font (&font);

  _giza_expand_clipping ();

  /* change x and y to device coords */
  /*cairo_user_to_device (Dev[id].context, &x, &y); */

  double xbox[4], ybox[4], xstart, ystart;
  _giza_text_box (x, y, angle, just, text, xbox, ybox, &xstart, &ystart);

  /* Draw the bounding box */
  if (Dev[id].text_background >= 0)
  {
    int oldCi,oldfill;
    giza_get_colour_index (&oldCi);
    giza_set_colour_index (Dev[id].text_background);
    giza_get_fill (&oldfill);
    giza_set_fill(GIZA_FILL_SOLID);
    giza_polygon (4, xbox, ybox);
    giza_set_colour_index (oldCi);
    giza_set_fill (oldfill);
  }

  /* change the current trans to world coords */
  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_move_to (Dev[id].context, xstart, ystart);
  cairo_user_to_device (Dev[id].context, &xstart, &ystart);

  /* Set the rotation matrix */
  double theta = -angle * GIZA_DEG_TO_RAD;
  Dev[id].fontAngle = theta;
  cairo_matrix_t mat;
  cairo_get_font_matrix (Dev[id].context, &mat);
  cairo_matrix_rotate (&mat, theta);
  cairo_set_font_matrix (Dev[id].context, &mat);

  /* negative sizes mean that the text is to be drawn, not measured */
  double draw_width = -1., draw_height = -1.;
  _giza_parse_string (text, &draw_width, &draw_height, _giza_action_print);
  if (!_giza_is_blank (text))
    {
      _giza_put_pen_after_text (xstart, ystart);
      pen = Dev[id].pen;
    }

  _giza_restore_context (&clip);

  /* restore font */
  _giza_restore_font (&font);

  _giza_stroke ();
  Dev[id].pen = pen;

  giza_flush_device ();

  /* restore the original character height (and font matrix) */
  giza_set_character_height (ch);

  /* grtext.f changes the line style and sets it again if there is any text */
  if (*text != '\0')
    _giza_restart_dashes ();

  free (trimmed);
}

/**
 * Text: giza_ptext_float
 *
 * Synopsis: Same functionality as giza_ptext but uses floats.
 *
 * See Also: giza_ptext
 */
void
giza_ptext_float (float x, float y, float angle, float just, const char *text)
{
  giza_ptext ((double) x, (double) y, (double) angle, (double) just, text);
}

/**
 * Text: giza_text
 *
 * Synopsis: Draws text at the position (x, y).
 *
 * Input:
 *  -x    :- The x-coordinate of the bottom left corner of the text.
 *  -y    :- The y-coordinate of the bottom left corner of the text.
 *  -text :- The text to be drawn.
 */
void
giza_text (double x, double y, const char *text)
{
  giza_ptext (x, y, 0.0, 0.0, text);
}

/**
 * Text: giza_text_float
 *
 * Synopsis: Same functionality as giza_text but takes floats.
 *
 * See Also: giza_text
 */
void
giza_text_float (float x, float y, const char *text)
{
  giza_ptext ((double) x, (double) y, 0.0, 0.0, text);
}
