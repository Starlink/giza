/* giza - a scientific plotting library built on cairo
 *
 * Copyright (c) 2010      James Wetter and Daniel Price
 * Copyright (c) 2010-2022 Daniel Price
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

#ifndef GIZA_SAVE_PRIVATE_H
#define GIZA_SAVE_PRIVATE_H

/* The settings that are kept by giza_save, and over a change of page. This needs
 * giza-private.h and giza-text-private.h. */
typedef struct
{
  double line_width;
  double character_height;
  int line_style;
  int line_cap;
  int fill;
  int colour_index;
  int text_background;
  int arrow_fill;
  double arrow_angle;
  double arrow_cutback;
  double hatch_angle;
  double hatch_spacing;
  double hatch_phase;
  int band_style;
  double band_width;
  char font[GIZA_FONT_LEN];       /* in Giza's own style of page */
  giza_saved_font_t pgplot_font;  /* on one of PGPLOT's pages */
} giza_kept_t;

void _giza_get_kept (giza_kept_t *kept);
void _giza_set_kept (const giza_kept_t *kept);
void _giza_init_save (void);

#endif
