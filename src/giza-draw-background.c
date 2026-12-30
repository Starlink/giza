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
#include "giza-drawing-private.h"
#include "giza-io-private.h"
#include "giza-drivers-private.h"
#include "giza-driver-screen-private.h"
#include "giza-colour-private.h"
#include "giza-pen-private.h"
#include "giza-transforms-private.h"
#include <giza.h>

/* Paints the background, if there is a device */
static void
_giza_paint_background (void)
{
  if (!_giza_check_device_ready ("giza_draw_background"))
    return;

  int oldCi;
  giza_box_t clip;
  giza_get_colour_index (&oldCi);

  _giza_save_context (&clip);
  _giza_clip_reset ();
  giza_set_colour_index (0);
  /*
   * Only paint the background colour if it is not transparent
   * This is to avoid bounding box issues
   * (i.e., eps is tightly cropped)
   * Where the background is clear, so is an erased page.
   */
  double r,g,b,a;
  giza_get_colour_representation_alpha(0,&r,&g,&b,&a);
  if (a > 0. || _giza_background_is_clear ()) {
     _giza_ink_clear ();
     /* one of PGPLOT's pages which has been erased is output, like any other
      * with something on it */
     if (Dev[id].paint_page) {
       Dev[id].drawn = 1;
       Dev[id].page.erased = 1;
     }
  }
  _giza_restore_context (&clip);

  giza_set_colour_index (oldCi);
  return;
}

/**
 * Drawing: giza_draw_background
 *
 * Synopsis: Redraws the background of the currently open device (erase)
 *
 */
void
giza_draw_background (void)
{
  _giza_paint_background ();
  if (Dev[id].deviceOpen)
    Dev[id].marked = 1;
  /* as in pgeras.f, the user sees it at once */
  if (Dev[id].screen)
    _giza_flush_surface ();
}

/**
 * PGERAS: giza_draw_background, which erases all panels of the page. The pen goes to the lower
 * left corner of the current one, as pgeras.f does it with PGRECT.
 */
void
_giza_erase_page (void)
{
  if (!_giza_check_device_ready ("PGERAS"))
    return;

  const int oldTrans = _giza_get_trans ();

  giza_draw_background ();
  _giza_set_trans (GIZA_TRANS_NORM);
  _giza_put_pen ((Dev[id].ix - 1) * Dev[id].panelwidth / Dev[id].width,
                 (Dev[id].ny - Dev[id].iy) * Dev[id].panelheight / Dev[id].height);
  _giza_set_trans (oldTrans);
}

/* Whether a page has the color of the background without being painted. A window of the window
 * program is cleared to a color of its own, and what other programs have drawn is on it. */
static int
_giza_has_background (void)
{
  const double *colour = _giza_colours ()->index[GIZA_BACKGROUND_COLOUR];
  int i;

  if (!Dev[id].screen)
    return Dev[id].paint_page || _giza_background_is_clear ();
  for (i = 0; i < 3; i++)
    if (colour[i] != Dev[id].screen->paper[i])
      return 0;
  return 1;
}

/**
 * Draws the background of a page on which nothing has been drawn. That of one
 * of PGPLOT's pages is the paper, or for a PNG file is put under the drawing
 * when the page is written, and that of a transparent device is clear already.
 */
void
_giza_draw_new_background (void)
{
  if (!_giza_has_background ())
    _giza_paint_background ();
}
