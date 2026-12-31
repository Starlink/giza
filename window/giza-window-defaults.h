/* giza - a scientific plotting library built on cairo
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
 * What a new window is like if the program that asks for it does not say so: the lines for it in
 * the user's X defaults file
 */
#ifndef GIZA_WINDOW_DEFAULTS_H
#define GIZA_WINDOW_DEFAULTS_H

#include "giza-screen-protocol-private.h"

/* Fills in the properties of a new window that were not chosen. A value that cannot be used is
 * skipped, and a line on the error output says so. The second function returns these lines. */
void _giza_apply_window_defaults (giza_screen_make_t *make);
const char *_giza_unusable_defaults (void);

/* The value of a property of a window in the text of such a file, to be freed, or NULL if it has
 * none. What the text includes does not count. */
char *_giza_find_default (const char *text, const char *window, const char *property,
                          const char *property_class);

/* Reads a color as XParseColor does: its name, as in PGPLOT_BACKGROUND, or # and 3, 6, 9 or 12
 * digits, or rgb:R/G/B. Returns nonzero if it is none of these. */
int _giza_read_window_colour (const char *text, double colour[3]);

#endif
