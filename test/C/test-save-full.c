/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test that a new page and a new paper size keep all settings, however many
 * calls to giza_save have no giza_restore yet, and leave what was saved */
#include <giza.h>

#include "check.h"

/* The number of calls to giza_save that there is room for */
#define NSAVES 30

static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };

static void
set_up (double height, int colour, double width, int fill, int line, const char *font)
{
  giza_set_character_height (height);
  giza_set_colour_index (colour);
  giza_set_line_width (width);
  giza_set_fill (fill);
  giza_set_line_style (line);
  giza_set_font (font);
}

static void
check_settings (const char *what, double height, int colour, double width,
                int fill, int line, const char *font)
{
  double ch = 0., lw = 0.;
  int ci = 0, fs = 0, ls = 0;
  char family[64] = "";

  giza_get_character_height (&ch);
  giza_get_colour_index (&ci);
  giza_get_line_width (&lw);
  giza_get_fill (&fs);
  giza_get_line_style (&ls);
  giza_get_font (family, sizeof (family));
  if (ch != height || ci != colour || lw != width || fs != fill || ls != line
      || strcmp (family, font) != 0)
    {
      fprintf (stderr, "%s: height %g color %d width %g fill %d style %d font %s\n",
               what, ch, ci, lw, fs, ls, family);
      failures++;
    }
}

static void
check_device (int style, const char *device)
{
  int i;

  CHECK (giza_set_page_style (style) == 0);
  CHECK (giza_open_device (device, "test-save-full") > 0);
  giza_change_page ();
  for (i = 0; i < NSAVES; i++)
    {
      set_up (1. + i, i % 10, 2., 1, 1, i % 2 ? "Courier" : "Times");
      giza_save ();
    }

  set_up (4.5, 5, 3., 2, 3, "Helvetica");
  giza_draw (1., 1.);
  giza_change_page ();
  check_settings ("new page", 4.5, 5, 3., 2, 3, "Helvetica");

  giza_draw (1., 1.);
  giza_set_paper_size (GIZA_UNITS_INCHES, 5., 5.);
  check_settings ("new size", 4.5, 5, 3., 2, 3, "Helvetica");
  giza_change_page ();
  check_settings ("page of the new size", 4.5, 5, 3., 2, 3, "Helvetica");

  for (i = NSAVES - 1; i >= 0; i--)
    {
      giza_restore ();
      check_settings ("restored", 1. + i, i % 10, 2., 1, 1, i % 2 ? "Courier" : "Times");
    }
  giza_close_device ();
}

static void
draw (void)
{
  const double x[] = { 0.1, 0.5, 0.9 }, y[] = { 0.1, 0.9, 0.1 };

  giza_line (3, x, y);
  giza_rectangle (0.2, 0.4, 0.2, 0.4);
  giza_text (0.1, 0.5, "Text");
}

/* Writes a file with what is drawn on the second page, after a new page or a new
 * size, with a number of calls to giza_save before it */
static void
second_page (const char *file, int style, int nsaves, int new_size)
{
  const char *page = style == GIZA_PAGE_STYLE_GIZA ? "test-save-full_0001.png"
                                                   : "test-save-full.png_2";
  int i;

  remove (file);
  remove (page);
  CHECK (giza_set_page_style (style) == 0);
  CHECK (giza_open_device ("test-save-full.png/png", "unused") > 0);
  giza_change_page ();
  for (i = 0; i < nsaves; i++)
    giza_save ();
  set_up (2.5, 5, 3., 2, 3, "Courier");
  draw ();
  if (new_size)
    giza_set_paper_size (GIZA_UNITS_INCHES, 5., 5.);
  giza_change_page ();
  draw ();
  giza_close_device ();
  CHECK (rename (page, file) == 0);
}

static int
same_files (const char *file, const char *other)
{
  FILE *fp = fopen (file, "rb"), *fp_other = fopen (other, "rb");
  int byte = EOF, same = fp && fp_other;

  do
    {
      if (same)
        same = (byte = getc (fp)) == getc (fp_other);
    }
  while (same && byte != EOF);

  if (fp)
    fclose (fp);
  if (fp_other)
    fclose (fp_other);
  return same;
}

static void
check_drawing (int style)
{
  int new_size;

  for (new_size = 0; new_size <= 1; new_size++)
    {
      second_page ("test-save-full-a.png", style, 0, new_size);
      second_page ("test-save-full-b.png", style, NSAVES, new_size);
      CHECK (same_files ("test-save-full-a.png", "test-save-full-b.png"));
    }
}

int
main (void)
{
  size_t i;

  for (i = 0; i < sizeof (styles) / sizeof (styles[0]); i++)
    {
      check_device (styles[i], "/null");
      check_device (styles[i], "test-save-full.png/png");
      check_device (styles[i], "test-save-full.svg/svg");
      check_drawing (styles[i]);
    }
  return failures;
}
