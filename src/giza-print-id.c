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
#include "giza-set-font-private.h"
#include "giza-window-private.h"
#include "giza-transforms-private.h"
#include <giza.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>

/**
 * Text: giza_print_id
 *
 * Synopsis: Prints user ID, date and time on the plot, with GIZA_PAGE_STYLE_PGPLOT in color 1
 * and PGPLOT's font 1
 *
 */
void
giza_print_id (void)
{
  if (!_giza_check_device_ready ("giza_print_id"))
    {
      return;
    }
  /* get user id */
  char *userid = getlogin();
  if (userid == NULL) userid = "";

  char date[40];
  _giza_format_time (date, sizeof (date));
  char *string = malloc(strlen(userid) + strlen(date) + 2);
  if (string) {
    snprintf(string, strlen(userid) + strlen(date) + 2, "%s %s", userid, date);
  }

  const int is_pgplot = Dev[id].page.units_per_inch > 0.;
  int background, ci;
  double ch, xch, ych, width, height, x, y;
  giza_saved_font_t font;

  giza_get_character_height (&ch);
  giza_get_text_background (&background);
  giza_get_colour_index (&ci);
  _giza_save_font (&font);

  giza_set_character_height (0.6);
  giza_get_paper_size (GIZA_UNITS_DEVICE, &width, &height);
  if (is_pgplot)
    {
      /* as pgiden.f, which does not fill the background of the text */
      giza_set_text_background (-1);
      giza_set_colour_index (1);
      _giza_set_pgplot_font (1);
      x = width - 2.;
      y = height - 2. - height / 130.;
    }
  else
    {
      giza_get_character_size (GIZA_UNITS_DEVICE, &xch, &ych);
      x = width - xch;
      y = height - ych;
    }

  /* the text ends at the bottom right corner of the page */
  int oldtrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_device_to_user (Dev[id].context, &x, &y);
  if (string)
    giza_ptext (x, y, 0., 1., string);
  free (string);

  /* reset settings */
  _giza_restore_font (&font);
  giza_set_colour_index (ci);
  giza_set_text_background (background);
  _giza_set_trans (oldtrans);
  giza_set_character_height (ch);
}
