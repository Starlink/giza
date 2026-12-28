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
 *
 * On PGPLOT's pages a string is read as grsyds.f reads it. An escape sequence
 * starts with a backslash, and there is no other markup. Characters have the
 * codes of grsymk.f, which are those of Latin-1 with graph markers below 32.
 *
 * PGPLOT knows nothing of UTF-8. Here a character in UTF-8 is one character, and
 * a byte that is not part of one is a character of Latin-1.
 */
#include "giza-private.h"
#include "giza-pgplot-text-private.h"
#include "giza-set-font-private.h"
#include "giza-text-private.h"
#include <giza.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIRST_CHARACTER 32 /* the codes below are graph markers */
#define LARGEST_SYMBOL 9999 /* more than any symbol has */

/* Hershey symbols, with the code in grsymk.f that has the same symbol. The table
 * in giza-hershey-to-utf.h has no character for these, or one that is not what
 * PGPLOT draws or that few fonts have. */
static const struct
{
  short symbol;
  unsigned char code;
} coded_symbols[] = {
  /* graph markers */
  { 841, 0 }, { 899, 1 }, { 845, 2 }, { 847, 3 }, { 840, 4 }, { 846, 5 }, { 842, 7 },
  { 2284, 8 }, { 735, 10 }, { 843, 11 }, { 844, 12 }, { 852, 13 }, { 866, 14 },
  { 868, 15 }, { 851, 16 }, { 850, 17 }, { 856, 18 }, { 254, 19 }, { 900, 20 },
  { 901, 21 }, { 902, 22 }, { 903, 23 }, { 904, 24 }, { 905, 25 }, { 906, 26 },
  { 907, 27 },
  /* characters */
  { 699, ' ' }, { 2199, ' ' }, { 804, '\\' }, { 590, '_' }, { 2249, '`' },
  { 910, 0xa2 }, /* cent */
  { 272, 0xa3 }, /* sterling */
  { 270, 0xbc }, /* onequarter */
  { 261, 0xbd }, /* onehalf */
  { 271, 0xbe }, /* threequarters */
  { 2078, 0xc5 }, /* Aring */
  { 2235, 0xd7 }, /* multiply */
};

int
_giza_text_is_pgplot (void)
{
  int style;

  if (id >= 0 && id < GIZA_MAX_DEVICES && Dev[id].deviceOpen)
    return Dev[id].page.units_per_inch > 0.;

  giza_get_page_style (&style);
  return style == GIZA_PAGE_STYLE_PGPLOT;
}

/* The size in bytes of the character in UTF-8 at the start of a string, or 0 if
 * there is none that Cairo accepts */
static int
_giza_utf8_size (const char *text)
{
  /* the least character that needs each size */
  static const uint32_t least[] = { 0, 0, 0x80, 0x800, 0x10000 };
  const unsigned char *bytes = (const unsigned char *) text;
  uint32_t character;
  int size, i;

  if (bytes[0] < 0x80)
    return 1;
  else if ((bytes[0] & 0xe0) == 0xc0)
    size = 2;
  else if ((bytes[0] & 0xf0) == 0xe0)
    size = 3;
  else if ((bytes[0] & 0xf8) == 0xf0)
    size = 4;
  else
    return 0;

  character = bytes[0] & (0x7f >> size);
  for (i = 1; i < size; i++)
    {
      if ((bytes[i] & 0xc0) != 0x80)
        return 0;
      character = character << 6 | (bytes[i] & 0x3f);
    }

  if (character < least[size] || character > 0x10ffff
      || (character >= 0xd800 && character <= 0xdfff)   /* half of a character */
      || (character >= 0xfdd0 && character <= 0xfdef)   /* never a character */
      || (character & 0xfffe) == 0xfffe)
    return 0;
  return size;
}

static int
_giza_text_token (giza_pgplot_reader_t *reader, const char *character, int size)
{
  memcpy (reader->text, character, (size_t) size);
  reader->text[size] = '\0';
  return GIZA_TOKEN_TEXT;
}

/* The character, or the graph marker, that has a code in grsymk.f */
static int
_giza_code_token (giza_pgplot_reader_t *reader, int code)
{
  char character[2];

  if (code < FIRST_CHARACTER)
    {
      snprintf (reader->text, sizeof (reader->text), "%d", code);
      return GIZA_TOKEN_MARKER;
    }

  if (code >= 0xa0)
    {
      character[0] = (char) (0xc0 | code >> 6);
      character[1] = (char) (0x80 | (code & 0x3f));
      return _giza_text_token (reader, character, 2);
    }

  /* there are no characters from 127 to 159 */
  character[0] = (char) (code < 127 ? code : ' ');
  return _giza_text_token (reader, character, 1);
}

static int
_giza_symbol_token (giza_pgplot_reader_t *reader, int symbol)
{
  size_t i;

  for (i = 0; i < sizeof (coded_symbols) / sizeof (coded_symbols[0]); i++)
    if (coded_symbols[i].symbol == symbol)
      return _giza_code_token (reader, coded_symbols[i].code);

  snprintf (reader->text, sizeof (reader->text), "%d", symbol);
  return GIZA_TOKEN_HERSHEY;
}

/* Read a number of no more than most digits, which is 0 if there are none. One
 * that is larger than any symbol's becomes LARGEST_SYMBOL. */
static int
_giza_read_number (giza_pgplot_reader_t *reader, int most)
{
  int number = 0;

  for (; most > 0 && *reader->next >= '0' && *reader->next <= '9'; most--)
    {
      number = 10 * number + (*reader->next - '0');
      number = MIN (number, LARGEST_SYMBOL);
      reader->next++;
    }
  return number;
}

/* Read the letter of a font or of a Greek letter, which is the null character if
 * it is not one of letters. These are NULL if it can be any character. The end of the
 * string is not passed. */
static char
_giza_read_letter (giza_pgplot_reader_t *reader, const char *letters)
{
  const char letter = *reader->next;

  if (letter == '\0')
    return letter;

  reader->next += MAX (_giza_utf8_size (reader->next), 1);
  return !letters || strchr (letters, letter) ? letter : '\0';
}

/**
 * The next token of a string by the rules of grsyds.f. The tests are in the same
 * order.
 */
int
_giza_next_pgplot_token (giza_pgplot_reader_t *reader)
{
  const char *start = reader->next;
  char letter;
  int size, symbol;

  if (*start == '\0')
    return GIZA_TOKEN_END;

  if (*start == '\\')
    {
      reader->next = start + 2;
      switch (start[1])
        {
        case '\\':
          return _giza_code_token (reader, '\\');
        case 'u':
        case 'U':
          return GIZA_TOKEN_RAISE;
        case 'd':
        case 'D':
          return GIZA_TOKEN_LOWER;
        case 'b':
        case 'B':
          return GIZA_TOKEN_BACKSPACE;
        case 'A':
          return _giza_code_token (reader, 0xc5);
        case 'x':
          return _giza_code_token (reader, 0xd7);
        case '.':
          return _giza_text_token (reader, "\u22c5", 3);
        case '(':
          symbol = _giza_read_number (reader, INT_MAX);
          if (*reader->next == ')')
            reader->next++;
          return _giza_symbol_token (reader, symbol);
        case 'm':
        case 'M':
          return _giza_code_token (reader, _giza_read_number (reader, 2));
        case 'f':
        case 'F':
          /* psdriv.f has more fonts, and gives a meaning to every character */
          letter = _giza_read_letter (reader, _giza_print_family () ? NULL : "nrisNRIS");
          reader->text[0] = letter ? letter : 'n';
          reader->text[1] = '\0';
          return GIZA_TOKEN_FONT;
        case 'g':
        case 'G':
          letter = _giza_read_letter (reader, "ABGDEZYHIKLMNCOPRSTUFXQW"
                                              "abgdezyhiklmncoprstufxqw");
          /* the Greek letters follow this code */
          if (!letter)
            return _giza_code_token (reader, 0xff);
          reader->text[0] = letter;
          reader->text[1] = '\0';
          return GIZA_TOKEN_GREEK;
        default:
          /* it is only a backslash */
          break;
        }
    }

  size = _giza_utf8_size (start);
  reader->next = start + MAX (size, 1);
  if (size > 1)
    return _giza_text_token (reader, start, size);
  return _giza_code_token (reader, (unsigned char) *start);
}

/**
 * The text of Giza's own pages is not read by the rules of grsyds.f, but Cairo draws nothing
 * more on a page after it is given a byte that is not part of a character in UTF-8.
 */
char *
_giza_text_as_utf8 (const char *text)
{
  giza_pgplot_reader_t reader;
  const char *next;
  char *copy, *end;

  for (next = text; *next && _giza_utf8_size (next) > 0; next += _giza_utf8_size (next))
    ;
  if (!*next)
    return NULL;

  /* a character of Latin-1 has no more than two bytes */
  copy = malloc (2 * strlen (text) + 1);
  if (!copy)
    return NULL;

  for (next = text, end = copy; *next; end += strlen (end))
    {
      const int size = _giza_utf8_size (next);

      if (size > 0)
        _giza_text_token (&reader, next, size);
      else
        _giza_code_token (&reader, (unsigned char) *next);
      strcpy (end, reader.text);
      next += MAX (size, 1);
    }
  return copy;
}

/**
 * Whether a string is given to psdriv.f to draw, by the test in grtext.f. One with the
 * script font, a graph marker or the number of a symbol is not: PGPLOT draws all of it
 * with its own fonts.
 */
int
_giza_text_is_for_psdriv (const char *text)
{
  while ((text = strchr (text, '\\')) != NULL)
    {
      const char code = text[1];

      if (code == '\0')
        break;
      if (strchr ("(mM", code))
        return 0;
      if (strchr ("fF", code) && (text[2] == 's' || text[2] == 'S'))
        return 0;

      /* what follows the code, or the letter that is a part of it */
      text += strchr ("fFgG", code) && text[2] != '\0' ? 3 : 2;
    }
  return 1;
}

/**
 * Trailing blanks are left out by grtrim.f before text is drawn, or its box is
 * found. The length of a string includes them.
 */
char *
_giza_trim_pgplot_text (const char *text)
{
  size_t length;
  char *trimmed;

  if (!text || !_giza_text_is_pgplot ())
    return NULL;

  for (length = strlen (text); length > 0 && text[length - 1] == ' '; length--)
    ;
  trimmed = malloc (length + 1);
  if (trimmed)
    {
      memcpy (trimmed, text, length);
      trimmed[length] = '\0';
    }
  return trimmed;
}
