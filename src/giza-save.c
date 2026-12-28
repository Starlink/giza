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
#include "giza-line-style-private.h"
#include "giza-set-font-private.h"
#include "giza-text-private.h"
#include "giza-save-private.h"
#include <giza.h>
#include <string.h>

#define GIZA_SAVE_MAX 30
static int _giza_save_ncalls;
static giza_kept_t saved[GIZA_SAVE_MAX];

/**
 * Gets the settings of the current device
 */
void
_giza_get_kept (giza_kept_t *kept)
{
  giza_get_line_width (&kept->line_width);
  giza_get_line_style (&kept->line_style);
  giza_get_line_cap (&kept->line_cap);
  giza_get_fill (&kept->fill);
  giza_get_colour_index (&kept->colour_index);
  giza_get_text_background (&kept->text_background);
  giza_get_character_height (&kept->character_height);
  giza_get_arrow_style (&kept->arrow_fill, &kept->arrow_angle, &kept->arrow_cutback);
  /* the end of a long name is not written */
  memset (kept->font, 0, sizeof (kept->font));
  giza_get_font (kept->font, sizeof (kept->font));
  _giza_save_font (&kept->pgplot_font);
  giza_get_hatching_style (&kept->hatch_angle, &kept->hatch_spacing, &kept->hatch_phase);
  giza_get_band_style (&kept->band_style, &kept->band_width);
}

/**
 * Sets those of the current device, and of its cairo context
 */
void
_giza_set_kept (const giza_kept_t *kept)
{
  giza_set_line_width (kept->line_width);
  _giza_change_line_style (kept->line_style);
  giza_set_line_cap (kept->line_cap);
  giza_set_fill (kept->fill);
  giza_set_colour_index (kept->colour_index);
  giza_set_text_background (kept->text_background);
  giza_set_character_height (kept->character_height);
  giza_set_arrow_style (kept->arrow_fill, kept->arrow_angle, kept->arrow_cutback);
  if (Dev[id].page.units_per_inch > 0.)
    _giza_restore_font (&kept->pgplot_font);
  else
    giza_set_font (kept->font);
  giza_set_hatching_style (kept->hatch_angle, kept->hatch_spacing, kept->hatch_phase);
  giza_set_band_style (kept->band_style, kept->band_width);
}

/**
 * Settings: giza_save
 *
 * Synopsis: Saves current plot settings
 *
 * See Also: giza_restore
 */
void
giza_save (void)
{
  if (!_giza_check_device_ready ("giza_save"))
    return;

  _giza_save_ncalls += 1;
  if (_giza_save_ncalls > GIZA_SAVE_MAX) {
     _giza_warning("giza_save","max number of giza_save calls exceeded");
     return;
  }
  _giza_get_kept (&saved[_giza_save_ncalls - 1]);
}

/**
 * Settings: giza_restore
 *
 * Synopsis: Restores plot settings stored via giza_save
 *
 * See Also: giza_save
 */
void
giza_restore (void)
{
  if (!_giza_check_device_ready ("giza_restore"))
    return;

  _giza_save_ncalls = _giza_save_ncalls - 1;
  if (_giza_save_ncalls < 0) {
     _giza_warning("giza_restore","unmatched giza_save/giza_restore calls");
     _giza_save_ncalls = 0;
     return;
  }
  /* the settings of a call too many were not saved */
  if (_giza_save_ncalls >= GIZA_SAVE_MAX)
     return;
  _giza_set_kept (&saved[_giza_save_ncalls]);
  _giza_restart_dashes ();
}

/**
 * Discards what giza_save has kept, when a device is opened and no other is
 * open. What is kept on one device can be restored on another.
 */
void
_giza_init_save (void)
{
  int i;

  for (i = 0; i < GIZA_MAX_DEVICES; i++)
    if (i != id && Dev[i].deviceOpen)
      return;

  _giza_save_ncalls = 0;
}
