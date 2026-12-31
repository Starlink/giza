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
#include "giza-drawing-private.h"
#include "giza-io-private.h"
#include "giza-set-font-private.h"
#include "giza-text-private.h"
#include "giza-transforms-private.h"
#include <giza.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define GIZA_GLYPH_CACHE_SIZE 32

typedef enum
{
  GIZA_GLYPH_FALLBACK_TEXT,
  GIZA_GLYPH_FALLBACK_MARKER
} giza_glyph_fallback_kind;

typedef struct
{
  giza_font_t *font;
  uint32_t     unicode_value;
  int          has_glyph;
  int          valid;
} giza_glyph_cache_entry_t;

typedef struct
{
  uint32_t               unicode_value;
  giza_glyph_fallback_kind fallback_kind;
  const char            *fallback_text;
  int                    marker_number;
  const char            *fallback_text_alt;
} giza_glyph_fallback_entry_t;

static giza_glyph_fallback_entry_t const giza_glyph_fallback_table[] = {
  { 0x2032, GIZA_GLYPH_FALLBACK_TEXT,   "'",    0, NULL },
  { 0x2033, GIZA_GLYPH_FALLBACK_TEXT,   "\"",   0, NULL },
  { 0x00a9, GIZA_GLYPH_FALLBACK_TEXT,   "(c)",  0, NULL },
  /* degree: superscript o if available, else plain o */
  { 0x00b0, GIZA_GLYPH_FALLBACK_TEXT,   "\u1d52", 0, "o" },
  { 0x2018, GIZA_GLYPH_FALLBACK_TEXT,   "'",    0, NULL },
  { 0x2019, GIZA_GLYPH_FALLBACK_TEXT,   "'",    0, NULL },
  { 0x00d7, GIZA_GLYPH_FALLBACK_TEXT,   "x",    0, NULL },
  { 0x22c5, GIZA_GLYPH_FALLBACK_TEXT,   ".",    0, NULL },
  { 0x00b7, GIZA_GLYPH_FALLBACK_TEXT,   ".",    0, NULL },
  { 0x2212, GIZA_GLYPH_FALLBACK_TEXT,   "-",    0, NULL },
  { 0x00b1, GIZA_GLYPH_FALLBACK_TEXT,   "+/-",  0, NULL },
  { 0x2213, GIZA_GLYPH_FALLBACK_TEXT,   "-/+",  0, NULL },
  { 0x212b, GIZA_GLYPH_FALLBACK_TEXT,   "A",    0, NULL },
  { 0x2609, GIZA_GLYPH_FALLBACK_MARKER, NULL,   9, NULL },
  { 0x2190, GIZA_GLYPH_FALLBACK_MARKER, NULL,  28, NULL },
  { 0x2192, GIZA_GLYPH_FALLBACK_MARKER, NULL,  29, NULL },
  { 0x2191, GIZA_GLYPH_FALLBACK_MARKER, NULL,  30, NULL },
  { 0x2193, GIZA_GLYPH_FALLBACK_MARKER, NULL,  31, NULL },
};

static giza_glyph_cache_entry_t glyph_cache[GIZA_MAX_DEVICES][GIZA_GLYPH_CACHE_SIZE];

static giza_glyph_fallback_entry_t const *
_giza_lookup_glyph_fallback (uint32_t unicode_value)
{
  size_t i;

  for (i = 0; i < sizeof (giza_glyph_fallback_table) / sizeof (giza_glyph_fallback_table[0]); i++)
    if (giza_glyph_fallback_table[i].unicode_value == unicode_value)
      return &giza_glyph_fallback_table[i];
  return NULL;
}

static int
_giza_utf8_decode_next (const char **input_text, uint32_t *unicode_value)
{
  const unsigned char *bytes = (const unsigned char *) *input_text;

  if (bytes[0] == '\0')
    return 0;

  if (bytes[0] < 0x80)
    {
      *unicode_value = bytes[0];
      *input_text += 1;
      return 1;
    }

  if ((bytes[0] & 0xe0) == 0xc0 && (bytes[1] & 0xc0) == 0x80)
    {
      *unicode_value = ((uint32_t) (bytes[0] & 0x1f) << 6) | (bytes[1] & 0x3f);
      *input_text += 2;
      return 1;
    }

  if ((bytes[0] & 0xf0) == 0xe0
      && (bytes[1] & 0xc0) == 0x80
      && (bytes[2] & 0xc0) == 0x80)
    {
      *unicode_value = ((uint32_t) (bytes[0] & 0x0f) << 12)
                       | ((uint32_t) (bytes[1] & 0x3f) << 6)
                       | (bytes[2] & 0x3f);
      *input_text += 3;
      return 1;
    }

  if ((bytes[0] & 0xf8) == 0xf0
      && (bytes[1] & 0xc0) == 0x80
      && (bytes[2] & 0xc0) == 0x80
      && (bytes[3] & 0xc0) == 0x80)
    {
      *unicode_value = ((uint32_t) (bytes[0] & 0x07) << 18)
                       | ((uint32_t) (bytes[1] & 0x3f) << 12)
                       | ((uint32_t) (bytes[2] & 0x3f) << 6)
                       | (bytes[3] & 0x3f);
      *input_text += 4;
      return 1;
    }

  /* Invalid UTF-8: skip one byte */
  *unicode_value = bytes[0];
  *input_text += 1;
  return 1;
}

static int
_giza_text_needs_glyph_fallback (const char *input_text)
{
  const char *read_ptr = input_text;

  while (*read_ptr != '\0')
    {
      uint32_t unicode_value;
      giza_glyph_fallback_entry_t const *entry;

      if (!_giza_utf8_decode_next (&read_ptr, &unicode_value))
        break;

      entry = _giza_lookup_glyph_fallback (unicode_value);
      if (entry != NULL
          && entry->fallback_kind == GIZA_GLYPH_FALLBACK_TEXT
          && !_giza_font_has_glyph (unicode_value))
        return 1;
    }
  return 0;
}

static const char *
_giza_glyph_fallback_buffer_overflow (const char *input_text, char *output_text,
                                      size_t output_size)
{
  _giza_warning ("_giza_apply_glyph_fallback",
                 "Output buffer too small; text unchanged");
  (void) output_text;
  (void) output_size;
  return input_text;
}

static size_t
_giza_unicode_to_utf8 (uint32_t unicode_value, char *utf8_bytes, size_t utf8_size)
{
  if (unicode_value < 0x80)
    {
      if (utf8_size < 2)
        return 0;
      utf8_bytes[0] = (char) unicode_value;
      utf8_bytes[1] = '\0';
      return 1;
    }

  if (unicode_value < 0x800)
    {
      if (utf8_size < 3)
        return 0;
      utf8_bytes[0] = (char) (0xc0 | (unicode_value >> 6));
      utf8_bytes[1] = (char) (0x80 | (unicode_value & 0x3f));
      utf8_bytes[2] = '\0';
      return 2;
    }

  if (unicode_value < 0x10000)
    {
      if (utf8_size < 4)
        return 0;
      utf8_bytes[0] = (char) (0xe0 | (unicode_value >> 12));
      utf8_bytes[1] = (char) (0x80 | ((unicode_value >> 6) & 0x3f));
      utf8_bytes[2] = (char) (0x80 | (unicode_value & 0x3f));
      utf8_bytes[3] = '\0';
      return 3;
    }

  if (utf8_size < 5)
    return 0;
  utf8_bytes[0] = (char) (0xf0 | (unicode_value >> 18));
  utf8_bytes[1] = (char) (0x80 | ((unicode_value >> 12) & 0x3f));
  utf8_bytes[2] = (char) (0x80 | ((unicode_value >> 6) & 0x3f));
  utf8_bytes[3] = (char) (0x80 | (unicode_value & 0x3f));
  utf8_bytes[4] = '\0';
  return 4;
}

static int
_giza_glyph_cache_lookup (uint32_t unicode_value, int *has_glyph)
{
  size_t i;

  for (i = 0; i < GIZA_GLYPH_CACHE_SIZE; i++)
    {
      giza_glyph_cache_entry_t *entry = &glyph_cache[id][i];

      if (entry->valid
          && entry->font == Dev[id].Font
          && entry->unicode_value == unicode_value)
        {
          *has_glyph = entry->has_glyph;
          return 1;
        }
    }
  return 0;
}

static void
_giza_glyph_cache_store (uint32_t unicode_value, int has_glyph)
{
  static size_t next_slot[GIZA_MAX_DEVICES];
  giza_glyph_cache_entry_t *entry;

  entry = &glyph_cache[id][next_slot[id] % GIZA_GLYPH_CACHE_SIZE];
  entry->font          = Dev[id].Font;
  entry->unicode_value = unicode_value;
  entry->has_glyph     = has_glyph;
  entry->valid         = 1;
  next_slot[id]++;
}

void
_giza_glyph_cache_invalidate (void)
{
  size_t i;

  for (i = 0; i < GIZA_GLYPH_CACHE_SIZE; i++)
    glyph_cache[id][i].valid = 0;
}

int
_giza_font_has_glyph (uint32_t unicode_value)
{
  char utf8_bytes[8];
  size_t utf8_length;
  cairo_scaled_font_t *scaled_font;
  cairo_glyph_t *glyphs = NULL;
  int glyph_count = 0;
  cairo_status_t status;
  int has_glyph;

  if (unicode_value < 128)
    return 1;

  if (!_giza_check_device_ready ("_giza_font_has_glyph"))
    return 1;

  if (_giza_glyph_cache_lookup (unicode_value, &has_glyph))
    return has_glyph;

  utf8_length = _giza_unicode_to_utf8 (unicode_value, utf8_bytes, sizeof utf8_bytes);
  if (utf8_length == 0)
    return 1;

  scaled_font = cairo_get_scaled_font (Dev[id].context);
  status = cairo_scaled_font_text_to_glyphs (scaled_font,
                                             0., 0.,
                                             utf8_bytes, (int) utf8_length,
                                             &glyphs, &glyph_count,
                                             NULL, NULL,
                                             NULL);
  if (status != CAIRO_STATUS_SUCCESS || glyph_count <= 0)
    has_glyph = 0;
  else
    has_glyph = (glyphs[0].index != 0);

  if (glyphs != NULL)
    cairo_glyph_free (glyphs);

  _giza_glyph_cache_store (unicode_value, has_glyph);
  return has_glyph;
}

/* Whether the current font has every character of a string, where a centered dot
 * can also be the one of Latin-1 */
static int
_giza_font_has_text (const char *text)
{
  uint32_t unicode_value;

  while (_giza_utf8_decode_next (&text, &unicode_value))
    if (!_giza_font_has_glyph (unicode_value)
        && !(unicode_value == 0x22c5 && _giza_font_has_glyph (0x00b7)))
      return 0;
  return 1;
}

/**
 * On PGPLOT's pages, selects a font that has the characters of a string if the current
 * one does not. PGPLOT's own fonts have all of its symbols, and in psdriv.f Greek
 * letters and some symbols are always in a font of their own.
 *
 * Returns whether the font has changed, and then the one to go back to with
 * _giza_return_font.
 */
int
_giza_borrow_font (const char *text, giza_saved_font_t *own)
{
  /* after the usual ones, the fonts with the most symbols on each kind of computer */
  static const char *const lenders[] = {
    "Times", "Arial", "Symbol", "Standard Symbols PS", "Apple Symbols", "DejaVu Sans"
  };
  size_t i;

  if (Dev[id].page.units_per_inch <= 0. || _giza_font_has_text (text))
    return 0;

  _giza_save_font (own);
  for (i = 0; i < sizeof (lenders) / sizeof (lenders[0]); i++)
    {
      _giza_lend_font (lenders[i], own);
      if (_giza_font_has_text (text))
        return 1;
    }
  _giza_return_font (own);
  return 0;
}

static const char *
_giza_resolve_text_fallback (giza_glyph_fallback_entry_t const *entry)
{
  uint32_t replacement_unicode;
  const char *rest;

  /* On PGPLOT's pages \. is a centered dot, and 3\.5 must not become 3.5. Most
   * fonts have the one of Latin-1. */
  if (Dev[id].page.units_per_inch > 0. && entry->unicode_value == 0x22c5
      && _giza_font_has_glyph (0x00b7))
    return "\u00b7";

  if (entry->fallback_text_alt == NULL)
    return entry->fallback_text;

  rest = entry->fallback_text;
  if (_giza_utf8_decode_next (&rest, &replacement_unicode)
      && _giza_font_has_glyph (replacement_unicode))
    return entry->fallback_text;

  return entry->fallback_text_alt;
}

int
_giza_try_marker_fallback (const char *input_text, int *marker_number)
{
  uint32_t unicode_value;
  const char *rest;
  giza_glyph_fallback_entry_t const *entry;

  if (input_text == NULL || marker_number == NULL)
    return 0;

  rest = input_text;
  if (!_giza_utf8_decode_next (&rest, &unicode_value))
    return 0;
  if (*rest != '\0')
    return 0;

  entry = _giza_lookup_glyph_fallback (unicode_value);
  if (entry == NULL || entry->fallback_kind != GIZA_GLYPH_FALLBACK_MARKER)
    return 0;
  if (_giza_font_has_glyph (unicode_value))
    return 0;

  *marker_number = entry->marker_number;
  return 1;
}

const char *
_giza_apply_glyph_fallback (const char *input_text, char *output_text, size_t output_size)
{
  const char *read_ptr;
  char *write_ptr;
  size_t remaining;

  if (input_text == NULL || output_text == NULL || output_size == 0)
    return input_text;

  if (input_text[0] == '\0')
    {
      output_text[0] = '\0';
      return output_text;
    }

  if (!_giza_text_needs_glyph_fallback (input_text))
    return input_text;

  read_ptr   = input_text;
  write_ptr  = output_text;
  remaining  = output_size;

  while (*read_ptr != '\0')
    {
      uint32_t unicode_value;
      const char *char_start = read_ptr;
      giza_glyph_fallback_entry_t const *entry;

      if (!_giza_utf8_decode_next (&read_ptr, &unicode_value))
        break;

      entry = _giza_lookup_glyph_fallback (unicode_value);
      if (entry != NULL
          && entry->fallback_kind == GIZA_GLYPH_FALLBACK_TEXT
          && !_giza_font_has_glyph (unicode_value))
        {
          const char *replacement_text;
          size_t fallback_length;

          replacement_text = _giza_resolve_text_fallback (entry);
          fallback_length = strlen (replacement_text);

          if (fallback_length + 1 > remaining)
            return _giza_glyph_fallback_buffer_overflow (input_text, output_text,
                                                           output_size);
          memcpy (write_ptr, replacement_text, fallback_length);
          write_ptr += fallback_length;
          remaining -= fallback_length;
        }
      else
        {
          size_t char_length = (size_t) (read_ptr - char_start);

          if (char_length + 1 > remaining)
            return _giza_glyph_fallback_buffer_overflow (input_text, output_text,
                                                         output_size);
          memcpy (write_ptr, char_start, char_length);
          write_ptr += char_length;
          remaining -= char_length;
        }
    }

  if (remaining == 0)
    return _giza_glyph_fallback_buffer_overflow (input_text, output_text,
                                                 output_size);

  *write_ptr = '\0';
  return output_text;
}

/* Furthest extents of the text above and below the baseline (device units),
   accumulated while measuring and returned by _giza_measure_text. The depth
   is negative if the lowest part of the text is above the baseline, and the
   height is negative if the highest part is below it. */
static double _giza_text_height = 0.;
static double _giza_text_depth = 0.;

/* The same along the baseline, from where the text starts: the ends of what is
   drawn, without the space around characters. Only for PGPLOT's pages. */
static double _giza_text_left = 0.;
static double _giza_text_right = 0.;

static void
_giza_add_text_extent (double height, double depth)
{
  if (height > _giza_text_height)
    _giza_text_height = height;
  if (depth > _giza_text_depth)
    _giza_text_depth = depth;
}

/* Moves the pen while text is measured, from pen_x. What is drawn is from left to
   right, which are the same if it is blank. On PGPLOT's pages \b can take the pen
   back over what has been measured, so the width there is that of the furthest
   point reached. */
static void
_giza_measure_advance (double pen_x, double advance, double left, double right,
                       double *width)
{
  if (Dev[id].page.units_per_inch <= 0.)
    {
      *width += advance;
      return;
    }

  if (left < right)
    {
      _giza_text_left = MIN (_giza_text_left, left);
      _giza_text_right = MAX (_giza_text_right, right);
    }
  *width = MAX (*width, pen_x + advance);
  cairo_rel_move_to (Dev[id].context, advance, 0.);
}

void
_giza_draw_marker_at_pen (double pen_x, double pen_y,
                          double cos_angle, double sin_angle,
                          int marker_number,
                          double *width)
{
  double marker_height;
  double dx, dy, dy_across;

  _giza_get_markerheight (&marker_height);
  dx = marker_height;
  dy = -0.5 * marker_height;
  dy_across = dy;

  /* as in grtext.f, where the center of a symbol is 9 units of its grid above
   * the baseline */
  if (Dev[id].page.units_per_inch > 0.)
    {
      dx = 0.5 * _giza_symbol_width (marker_number) * marker_height;
      dy = -9. * marker_height;
      dy_across = -dy;
    }

  if (*width < 0.)
    {
      _giza_draw_symbol_device (pen_x + dx * cos_angle + dy_across * sin_angle,
                                pen_y + dx * sin_angle + dy * cos_angle,
                                marker_number);
      cairo_move_to (Dev[id].context,
                     pen_x + 2. * dx * cos_angle,
                     pen_y + 2. * dx * sin_angle);
    }
  else
    {
      /* markers are taken to be as wide as the space that they have, and to stand on
       * the baseline (y increases downwards), but on PGPLOT's pages to be as high as
       * they are wide */
      _giza_measure_advance (pen_x, 2. * dx, pen_x, pen_x + 2. * dx, width);
      if (Dev[id].page.units_per_inch > 0.)
        _giza_add_text_extent (dx - dy - pen_y, dx + dy + pen_y);
      else
        _giza_add_text_extent (marker_height - pen_y, pen_y);
    }
}

static int
_giza_action_marker_fallback (const char *text, double *width)
{
  int marker_number;
  double pen_x, pen_y;
  double cos_angle, sin_angle;

  if (!_giza_try_marker_fallback (text, &marker_number))
    return 0;

  cairo_get_current_point (Dev[id].context, &pen_x, &pen_y);
  cos_angle = cos (Dev[id].fontAngle);
  sin_angle = sin (Dev[id].fontAngle);
  _giza_draw_marker_at_pen (pen_x, pen_y, cos_angle, sin_angle,
                            marker_number, width);
  return 1;
}

static void
_giza_check_cairo_text_status (const char *routine, const char *text)
{
  cairo_status_t status = cairo_status (Dev[id].context);

  if (status == CAIRO_STATUS_SUCCESS)
    return;

  _giza_warning (routine, "cairo text error for '%s': %s",
                 text, cairo_status_to_string (status));
}

/**
 * Adds a chunk of text to the size being accumulated by _giza_measure_text.
 * Only the width is returned through the arguments.
 */
void _giza_action_get_size (const char *text, double *width, double *height)
{
  char fallback_buffer[256];
  const char *text_to_measure;
  (void) height;

  if (strlen (text) <= 0)
    return;

  if (_giza_action_marker_fallback (text, width))
    return;

  text_to_measure = _giza_apply_glyph_fallback (text, fallback_buffer,
                                                sizeof fallback_buffer);

  {
    double pen_x, pen_y;
    cairo_get_current_point (Dev[id].context, &pen_x, &pen_y);
    cairo_text_extents_t extents;
    cairo_text_extents (Dev[id].context, text_to_measure, &extents);
    _giza_check_cairo_text_status ("giza_text_extents", text_to_measure);

    _giza_measure_advance (pen_x, extents.x_advance, pen_x + extents.x_bearing,
                           pen_x + extents.x_bearing + extents.width, width);

    /* y increases downwards. Blanks have a width but nothing is drawn. */
    if (extents.height > 0.)
      _giza_add_text_extent (-(pen_y + extents.y_bearing),
                             pen_y + extents.y_bearing + extents.height);
  }
}

/**
 * Measures a string as if drawn horizontally, in device units.
 *
 * Returns the advance width, and the furthest extents of what is drawn above
 * (height) and below (depth) the baseline. The depth is negative if all of it
 * is above the baseline, as for a superscript on its own, and the height is
 * negative if all of it is below. Both are zero if nothing is drawn. Left and
 * right are the ends of the text, from where it starts. In Giza's own style they
 * are zero and the width. On PGPLOT's pages, as in grqtxt.f, they are those of what
 * is drawn, without the space around it, and both are zero if nothing is.
 *
 * Must be in GIZA_TRANS_IDEN with the current point at the origin.
 */
void
_giza_measure_text (const char *text, double *left, double *right, double *width,
                    double *height, double *depth)
{
  /* fontAngle is left over from the last string drawn. Super- and subscript
     shifts depend on it, so measure with it set to zero. */
  double oldAngle = Dev[id].fontAngle;
  Dev[id].fontAngle = 0.;

  *width  = 0.;
  *height = 0.;
  *depth  = 0.;
  _giza_text_height = -DBL_MAX;
  _giza_text_depth  = -DBL_MAX;
  _giza_text_left   = DBL_MAX;
  _giza_text_right  = -DBL_MAX;
  _giza_parse_string (text, width, height, _giza_action_get_size);
  *left = 0.;
  *right = Dev[id].page.units_per_inch > 0. ? 0. : *width;
  if (_giza_text_left <= _giza_text_right)
    {
      *left = _giza_text_left;
      *right = _giza_text_right;
    }
  if (_giza_text_height > -DBL_MAX)
    {
      *height = _giza_text_height;
      *depth  = _giza_text_depth;
    }

  Dev[id].fontAngle = oldAngle;
}

void _giza_action_print (const char *text, double *width, double *height)
{
  char fallback_buffer[256];
  const char *text_to_draw;

  if (_giza_action_marker_fallback (text, width))
    {
      *width  = -1.;
      *height = -1.;
      return;
    }

  text_to_draw = _giza_apply_glyph_fallback (text, fallback_buffer,
                                             sizeof fallback_buffer);

  if (strlen (text_to_draw) > 0)
    {
      _giza_ink_text (text_to_draw);
      _giza_check_cairo_text_status ("giza_show_text", text_to_draw);
    }
  *width  = -1.;
  *height = -1.;
}

/* The size of a superscript or subscript relative to what it is attached to */
static double
_giza_script_scale (int sub)
{
  if (Dev[id].page.units_per_inch > 0.)
    return GIZA_SCALE_PGPLOT_SCRIPT;

  return sub ? GIZA_SCALE_SUBS : GIZA_SCALE_SUPERS;
}

/* How far a superscript is above what it is attached to, or a subscript below it,
 * when the character size is that of the latter */
static double
_giza_script_shift (int sub)
{
  double unit;

  if (Dev[id].page.units_per_inch <= 0.)
    return Dev[id].fontExtents.ascent * (sub ? GIZA_LOWER_SUBS : GIZA_RAISE_SUPERS);

  /* In grtext.f it is measured on the grid of the larger characters for a
   * superscript, and of the smaller for a subscript. The grid does not depend on
   * the font, which can change before the end of the script. */
  _giza_get_markerheight (&unit);
  return GIZA_SHIFT_PGPLOT_SCRIPT * unit * (sub ? GIZA_SCALE_PGPLOT_SCRIPT : 1.);
}

/* Moves the current position up from the baseline, which may be at an angle.
 * Must be in GIZA_TRANS_IDEN. */
static void
_giza_raise_pen (double height)
{
  cairo_rel_move_to (Dev[id].context, height * sin (Dev[id].fontAngle),
                     -height * cos (Dev[id].fontAngle));
}

/**
 * Moves the current position to continue writing in superscript.
 */
void
_giza_start_super (void)
{
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_IDEN);

  _giza_raise_pen (_giza_script_shift (0));

  /* DJP: we scale the character height relative to it's current size
   *    rather than setting the absolute height -- this preserves
   *    the font matrix and hence any rotation etc. that has been set
   */
  _giza_scale_character_size (_giza_script_scale (0));

  _giza_set_trans (oldTrans);
}

/**
 * If currently writing superscript returns to normal position.
 */
void
_giza_stop_super (void)
{
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_IDEN);

  _giza_scale_character_size (1. / _giza_script_scale (0));
  _giza_raise_pen (-_giza_script_shift (0));

  _giza_set_trans (oldTrans);
}

/**
 * Moves the current position to continue writing in subscript.
 */
void
_giza_start_sub (void)
{
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_IDEN);

  _giza_raise_pen (-_giza_script_shift (1));
  _giza_scale_character_size (_giza_script_scale (1));

  _giza_set_trans (oldTrans);
}

/**
 * If currently writing subscript returns to normal position.
 */
void
_giza_stop_sub (void)
{
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_IDEN);

  _giza_scale_character_size (1. / _giza_script_scale (1));
  _giza_raise_pen (_giza_script_shift (1));

  _giza_set_trans (oldTrans);
}

/**
 * Whether a character is one of the marks of degrees, minutes and seconds of arc, and is
 * drawn as one in the current font or as a straight quote, which has the same size. A
 * letter in place of the mark of degrees is not.
 */
int
_giza_is_arc_mark (const char *character)
{
  uint32_t unicode_value;

  if (!_giza_utf8_decode_next (&character, &unicode_value) || *character != '\0')
    return 0;
  return unicode_value == 0x2032 || unicode_value == 0x2033
    || (unicode_value == 0x00b0 && _giza_font_has_glyph (unicode_value));
}

/* Changes the size at the current position, and moves the baseline so that the upper edge
 * of a capital letter stays where it is */
static void
_giza_scale_from_top (double scale)
{
  int oldTrans = _giza_get_trans ();
  double unit;

  _giza_set_trans (GIZA_TRANS_IDEN);
  _giza_get_markerheight (&unit);
  _giza_raise_pen (GIZA_CAPITAL_PGPLOT * unit * (1. - scale));
  _giza_scale_character_size (scale);
  _giza_set_trans (oldTrans);
}

/**
 * Gives a mark of degrees, minutes or seconds of arc in a superscript on PGPLOT's pages the
 * size that it has beside the digits, until _giza_stop_arc_mark.
 *
 * pgtbox.f writes these marks as superscripts, but in a font they are small already, as they
 * are made to be used at the size of the digits. In units of the grid, on which a digit is
 * 21 high, PGPLOT's mark of degrees is 7 to 8.5 high in a superscript, with the thickness of
 * its lines at the usual sizes, and those of minutes and seconds 6 to 7.7. In Arial they
 * are 8 and 7.5 beside the digits. With the 0.75 of a superscript they would be 6 and 5.6,
 * and compared with a digit have a third to a half of the ink of PGPLOT's.
 *
 * The upper edge of the superscript stays where it is, at 31.75 units above the baseline of
 * the digits, where PGPLOT's marks end. The lower edges are above the digits, at 24 units in
 * Arial.
 */
void
_giza_start_arc_mark (void)
{
  _giza_scale_from_top (1. / GIZA_SCALE_PGPLOT_SCRIPT);
}

/**
 * Goes back to the size and the baseline of the superscript
 */
void
_giza_stop_arc_mark (void)
{
  _giza_scale_from_top (GIZA_SCALE_PGPLOT_SCRIPT);
}

/**
 * How far the current position is along the baseline from a point, in units of the
 * grid of PGPLOT's characters at their current size.
 *
 * Must be in GIZA_TRANS_IDEN.
 */
double
_giza_get_advance (double x, double y)
{
  double pen_x, pen_y, unit;

  _giza_get_markerheight (&unit);
  if (unit <= 0.)
    return 0.;

  cairo_get_current_point (Dev[id].context, &pen_x, &pen_y);
  return ((pen_x - x) * cos (Dev[id].fontAngle)
          + (pen_y - y) * sin (Dev[id].fontAngle)) / unit;
}

/**
 * Moves the current position back along the baseline by a width in units of the
 * grid. As in grtext.f these have the current size, which is not that of the last
 * character if a superscript has started or ended since.
 *
 * Must be in GIZA_TRANS_IDEN.
 */
void
_giza_backspace (double advance)
{
  double unit;

  _giza_get_markerheight (&unit);
  cairo_rel_move_to (Dev[id].context, -advance * unit * cos (Dev[id].fontAngle),
                     -advance * unit * sin (Dev[id].fontAngle));
}

/**
 * Switches font family during text write
 *
 * On PGPLOT's pages types 1 to 4 are the fonts of PGSCF, as in grsyds.f.
 */
void
_giza_switch_font (int fonttype)
{
  int len = GIZA_FONT_LEN;
  char giza_font[len];

  if (fonttype <= 4 && Dev[id].page.units_per_inch > 0.)
    {
      _giza_use_pgplot_font (fonttype);
      return;
    }

  switch(fonttype)
    {
    case 5:
      giza_get_font(giza_font,len);
      giza_set_font_bold(giza_font);
      break;
    case 4:
      giza_set_font("Cursive");
      break;
    case 3:
      giza_get_font(giza_font,len);
      giza_set_font_italic(giza_font);
      break;
    case 2:
      giza_set_font("Times");
      break;
    case 1:
      giza_set_font("Arial");
      break;
    }
}
