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

#ifndef GIZA_BAND_PRIVATE_H
#define GIZA_BAND_PRIVATE_H

#include "giza-drawing-private.h"

#define GIZA_MAX_BAND_MODES 8

typedef struct
{
  cairo_surface_t *onscreen;
  cairo_t *box;
  cairo_t *restore;
  double lw;
  int ls;
  int maxWidth;
  int maxHeight;
} giza_band_t;

extern giza_band_t Band;

/* What a band is. Its places and lengths are in the units of the context that draws it. */
typedef struct
{
  int mode;                  /* as in giza_band */
  int nanchors;
  const double *x, *y;       /* of the anchor points. All modes but the first use the last one. */
  double colour[3];
  double line_width;
  int ndashes;               /* 0 for a solid line */
  double dashes[GIZA_MAX_DASHES];
  double dash_offset;
  double width, height;      /* of the area that is crossed by a line without an end */
} giza_band_shape_t;

int _giza_init_band (int mode);
void _giza_set_band_pen (cairo_t *context);
void _giza_describe_band (int mode, giza_band_shape_t *shape);   /* its color and its pen */
void _giza_draw_band (cairo_t *context, const giza_band_shape_t *shape, double x, double y);
void _giza_refresh_band (int mode, int nanc, const int *xanc, const int *yanc, int x2, int y2);
void _giza_destroy_band (int mode);
void _giza_init_band_style (void);

#endif
