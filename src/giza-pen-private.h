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
 * The pen of PGPLOT's interface (giza-pen.c). Dev[id].pen can be copied to put the pen back.
 */
#ifndef GIZA_PEN_PRIVATE_H
#define GIZA_PEN_PRIVATE_H

/* Puts the pen at a point in the units of the current transformation */
void _giza_put_pen (double x, double y);

/* Puts the pen where the current path ends, if there is one */
void _giza_put_pen_at_end_of_path (void);

/* Puts the pen where the routine for a shape or a symbol leaves it, in world coordinates */
void _giza_put_pen_after_rectangle (double x1, double x2, double y1, double y2); /* pgrect.f */
void _giza_put_pen_after_circle (double x, double y, double r);                  /* pgcirc.f */
void _giza_put_pen_after_symbols (giza_pen_t before, double x, double y, int symbol); /* grmker.f */

int _giza_is_symbol_of_driver (int symbol);

/* PGQPOS and PGDRAW, in world coordinates */
void _giza_get_pen (float *x, float *y);
void _giza_draw_from_pen (float x, float y);

#endif
