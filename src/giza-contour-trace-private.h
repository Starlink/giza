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
 * The Original code is the giza plotting library.
 */

#include <cairo/cairo.h>

/* Joins the short pieces that contouring finds in each cell into lines */
typedef struct giza_trace giza_trace_t;

giza_trace_t *_giza_trace_new (int sizex, int sizey);
int _giza_trace_add (giza_trace_t *t, long key1, double x1, double y1,
                     long key2, double x2, double y2);
int _giza_trace_next_line (giza_trace_t *t, int *closed);
void _giza_trace_get_point (const giza_trace_t *t, int i, double *x, double *y);
void _giza_trace_clear (giza_trace_t *t);
void _giza_trace_stroke (giza_trace_t *t, cairo_t *context);
void _giza_trace_free (giza_trace_t *t);
