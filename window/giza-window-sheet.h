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
 * What is drawn in a window: its page as a list of steps, and the picture of that.
 */
#ifndef GIZA_WINDOW_SHEET_H
#define GIZA_WINDOW_SHEET_H

#include "giza-drawing-private.h"

typedef struct giza_sheet giza_sheet_t;

/* An empty page, whose size is in its own units, and a picture with a pixel to a unit. NULL
 * if there is no memory. */
giza_sheet_t *_giza_sheet_create (int width, int height, double units_per_inch,
                                  const double background[3]);
void _giza_sheet_destroy (giza_sheet_t *sheet);   /* can be NULL */

/* These return nonzero if there is no memory. The steps are the sheet's from then on, or are
 * freed, and only they are painted. */
int  _giza_sheet_add (giza_sheet_t *sheet, giza_drawing_t *steps);
int  _giza_sheet_resize (giza_sheet_t *sheet, int width, int height); /* pixels; repaints */

/* The most memory that the steps can take, but at least that of two pictures. The older ones are
 * replaced by an image of what they look like if they would take more. */
void _giza_sheet_limit (giza_sheet_t *sheet, size_t bytes);

/* Forgets the steps that are under later ones. Without this it is done now and then when steps are
 * added. */
void _giza_sheet_tidy (giza_sheet_t *sheet);

/* The steps, which stay the sheet's */
const giza_drawing_t *_giza_sheet_drawing (const giza_sheet_t *sheet);

/* Leaves nothing, and gives the page a size. The picture keeps its own. */
void _giza_sheet_clear (giza_sheet_t *sheet, int width, int height);

/* Whether anything is drawn on the page. In a color of its own it is still a blank one. */
int  _giza_sheet_has_plot (const giza_sheet_t *sheet);

/* CAIRO_FORMAT_ARGB32, and opaque. It is that of the sheet, until this is resized. */
cairo_surface_t *_giza_sheet_picture (const giza_sheet_t *sheet);

/* A context for a picture of that size, in the units of the page, which are all that it draws
 * on */
cairo_t *_giza_sheet_context (const giza_sheet_t *sheet, cairo_surface_t *picture);

/* The pixels that a page of some size covers on a picture of another size, without the margins */
void _giza_cover_picture (int width, int height, int picture_width, int picture_height,
                          int *covered_width, int *covered_height);

/* From a place on the picture, in pixels, to one on the page in its units, and back */
void _giza_sheet_to_page (const giza_sheet_t *sheet, double *x, double *y);
void _giza_sheet_to_picture (const giza_sheet_t *sheet, double *x, double *y);

#endif
