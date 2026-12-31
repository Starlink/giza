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

#define GIZA_SCALE_SUPERS 0.65
#define GIZA_RAISE_SUPERS 0.4
#define GIZA_SCALE_SUBS   0.65
#define GIZA_LOWER_SUBS   0.2
/* the same on PGPLOT's pages, where the shift is in units of the grid of its
 * characters: grtext.f */
#define GIZA_SCALE_PGPLOT_SCRIPT 0.75
#define GIZA_SHIFT_PGPLOT_SCRIPT 16.
/* the height of its capital letters and digits, in the same units */
#define GIZA_CAPITAL_PGPLOT 21.
/* the margin of the box around text on PGPLOT's pages, in the same units, along the
 * baseline and across it: grqtxt.f */
#define GIZA_MARGIN_PGPLOT_X 5.
#define GIZA_MARGIN_PGPLOT_Y 4.
#define GIZA_FONT_LEN     24

#include <stddef.h>
#include <stdint.h>

/* What a string is made of */
#define GIZA_TOKEN_END         1
#define GIZA_TOKEN_SUPER       2
#define GIZA_TOKEN_SUB         3
#define GIZA_TOKEN_OB          4
#define GIZA_TOKEN_CB          5
#define GIZA_TOKEN_RAISE       8
#define GIZA_TOKEN_LOWER       9

#define GIZA_TOKEN_FONT        110
#define GIZA_TOKEN_HERSHEY     111
#define GIZA_TOKEN_MARKER      112
#define GIZA_TOKEN_GREEK       113

#define GIZA_TOKEN_BACKSPACE   120
#define GIZA_TOKEN_REMAP       121

#define GIZA_TOKEN_TEXT        130

const char *_giza_hershey_to_utf (int number);
void _giza_parse_string (const char *text, double *width, double *height, void(*action)(const char *, double *, double *));
void _giza_get_text_width (double *width, char *text);
void _giza_set_default_font (void);
void _giza_scale_character_size (double scalefac);

void _giza_action_get_size (const char *text, double *width, double *height);
void _giza_measure_text (const char *text, double *left, double *right, double *width,
                         double *height, double *depth);
void _giza_text_box (double x, double y, double angle, double just, const char *text,
                     double xbox[4], double ybox[4], double *xstart, double *ystart);
void _giza_action_print (const char *text, double *width, double *height);

void _giza_start_super (void);
void _giza_stop_super (void);
void _giza_start_sub (void);
void _giza_stop_sub (void);
int _giza_is_arc_mark (const char *character);
void _giza_start_arc_mark (void);
void _giza_stop_arc_mark (void);
void _giza_switch_font (int fonttype);
int _giza_borrow_font (const char *text, giza_saved_font_t *own);
double _giza_get_advance (double x, double y);
void _giza_backspace (double advance);

void _giza_glyph_cache_invalidate (void);
int _giza_font_has_glyph (uint32_t unicode_value);
int _giza_try_marker_fallback (const char *input_text, int *marker_number);
const char *_giza_apply_glyph_fallback (const char *input_text, char *output_text,
                                        size_t output_size);
void _giza_draw_marker_at_pen (double pen_x, double pen_y,
                               double cos_angle, double sin_angle,
                               int marker_number, double *width);

