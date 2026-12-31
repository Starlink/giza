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
 * Text by PGPLOT's rules.
 */
#ifndef GIZA_PGPLOT_TEXT_PRIVATE_H
#define GIZA_PGPLOT_TEXT_PRIVATE_H

/* A string that is being read */
typedef struct
{
  const char *next; /* what has not been read */
  char text[12];    /* the last token as giza-scanner.l gives it: a character in
                     * UTF-8, the letter of a font or of a Greek letter, or the
                     * number of a symbol, with room for any int */
  int last;         /* what the last character was, for the heuristic of minus signs: 0 at
                     * the start of the string */
} giza_pgplot_reader_t;

/* Whether text is read by these rules: on the current device, or if that is not
 * open on the next one to be opened */
int _giza_text_is_pgplot (void);

/* The type of the next token, one of those in giza-text-private.h. A hyphen that is taken for a
 * minus sign is returned as one. */
int _giza_next_pgplot_token (giza_pgplot_reader_t *reader);

/* Whether psdriv.f draws a string when there is a print family */
int _giza_text_is_for_psdriv (const char *text);

/* The size in bytes of the character in UTF-8 at the start of a string, or 0 if there is none
 * that Cairo accepts */
int _giza_utf8_size (const char *text);

/* A copy of a string in which each byte that is not part of a character in UTF-8 is the
 * character that these rules make of it. The caller frees it. It is NULL if there are no such
 * bytes, or no memory. */
char *_giza_text_as_utf8 (const char *text);

/* A copy of a string without its trailing blanks, which the caller frees, or NULL
 * if the string is to be used as it is */
char *_giza_trim_pgplot_text (const char *text);

#endif
