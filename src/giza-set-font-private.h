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

/* The font of a family, slant and weight, which is kept for the next time. NULL if
 * there is no memory. */
giza_font_t *_giza_cache_get_font (const char *family, cairo_font_slant_t slant,
                                   cairo_font_weight_t weight);
/* The same for text that is drawn again, which does not have to be that of this program. It
 * only has a font from a file if that is so for the program that wrote it. */
giza_font_t *_giza_cache_get_font_again (const char *family, cairo_font_slant_t slant,
                                         cairo_font_weight_t weight, int from_file);

/* A new font of Cairo, which the caller destroys */
cairo_font_face_t *_giza_resolve_font (const char *family, cairo_font_slant_t slant,
                                       cairo_font_weight_t weight, int *from_file);

/* Sets the font of a context, and how its letters are smoothed */
void _giza_use_font (cairo_t *context, const giza_font_t *font);

/* Whether the font of the system for a family is drawn with outlines in one color. Any other
 * is an image. */
int _giza_has_outlines (const char *family, cairo_font_slant_t slant,
                        cairo_font_weight_t weight);
void _giza_init_font (void);
void _giza_free_font (void);
void _giza_unload_font_cache (void);
double _giza_font_capital (void);

/* A font and its number, which can change while text is written */
void _giza_save_font (giza_saved_font_t *saved);
void _giza_restore_font (const giza_saved_font_t *saved);

/* Another font for some characters, and then the saved one again */
void _giza_lend_font (const char *family, const giza_saved_font_t *borrower);
void _giza_return_font (const giza_saved_font_t *borrower);

/* Fonts 1 to 4 */
void _giza_set_pgplot_font (int number);   /* PGSCF */
void _giza_get_pgplot_font (int *number);  /* PGQCF */
void _giza_use_pgplot_font (int number);   /* leaves that of PGQCF as it is */

/* Those of PGPLOT_PS_FONT */
const char *_giza_print_family (void);  /* NULL if the current device does not have them */
void _giza_switch_print_font (char code);
void _giza_start_page_font (void);
