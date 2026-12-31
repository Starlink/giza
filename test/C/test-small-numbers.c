/* giza - a scientific plotting library built on cairo
 *
 * World coordinates that are as small as a float can be, as those of fluxes in some units.
 */
#include "check.h"
#include "drawn-lines.h"
#include "giza-set-font-private.h"
#include "giza-text-private.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-small-numbers.dir"

/* The number of pieces in the frame and the ticks of a window from 0 to 4 times a scale, and
 * what its numbers are */
static int
count_pieces (float scale, char *numbers, size_t size)
{
  const int step = Dev[id].drawing->nsteps;
  piece_t pieces[MOST_PIECES];
  float x1, x2, y1, y2;

  cpgswin (0.f, 4.f * scale, 0.f, 4.f * scale);
  cpgqwin (&x1, &x2, &y1, &y2);
  CHECK (x1 == 0.f && x2 == 4.f * scale && y1 == 0.f && y2 == 4.f * scale);
  cpgbox ("BCTSN", 0.f, 0, "BCTSN", scale, 2);
  get_text (step, numbers, size);
  return get_pieces (step, pieces);
}

/* What a minus sign is drawn as on the current page, in the usual font or the one that it is
 * borrowed from: a hyphen if no font has it */
static const char *
get_minus_sign (void)
{
  static const char sign[] = "\u2212";
  giza_saved_font_t own;
  const int borrowed = _giza_borrow_font (sign, &own);
  const int is_there = _giza_font_has_glyph (0x2212);

  if (borrowed)
    _giza_return_font (&own);
  return is_there ? sign : "-";
}

/* The numbers of a window from 0 to 4.E-28, if that is the exponent, in the order in which they
 * are drawn: those of x and then those of y. On PGPLOT's pages x has a number at each half, and
 * a power of ten has no factor. */
static void
expect_text (int style, int exponent, char *text, size_t size)
{
  const char *minus = get_minus_sign ();
  int length = 0, axis, half;

  for (axis = 0; axis < 2; axis++)
    for (half = 0; half <= 8; half += style == GIZA_PAGE_STYLE_PGPLOT && axis == 0 ? 1 : 2)
      {
        char *end = text + length;
        const size_t left = size - (size_t) length;

        if (exponent == 0 || half == 0)
          length += snprintf (end, left, "%g", 0.5 * half);
        else if (half == 1)
          length += snprintf (end, left, "5\303\22710%s%d", minus, exponent + 1);
        else if (half == 2 && style == GIZA_PAGE_STYLE_PGPLOT)
          length += snprintf (end, left, "10%s%d", minus, exponent);
        else
          length += snprintf (end, left, "%g\303\22710%s%d", 0.5 * half, minus, exponent);
      }
}

static void
check_boxes (int style)
{
  static const struct { float scale; int exponent; } windows[] = {
    { 1.f, 0 }, { 1.e-28f, 28 }, { 1.e-30f, 30 }, { 1.e-35f, 35 }
  };
  giza_drawing_t *list = NULL;
  int i, npieces = 0;

  CHECK (cpgopen ("a.svg/SVG") > 0);
  /* PGPLOT's pages have a list, and Giza's own get one */
  if (!Dev[id].drawing)
    list = Dev[id].drawing = _giza_drawing_create (0);
  for (i = 0; i < (int) (sizeof (windows) / sizeof (windows[0])); i++)
    {
      char text[400], expected[400];
      const int n = count_pieces (windows[i].scale, text, sizeof (text));

      if (i == 0)
        npieces = n;
      CHECK (n == npieces && n > 20 && n < MOST_PIECES);
      expect_text (style, windows[i].exponent, expected, sizeof (expected));
      CHECK (strcmp (text, expected) == 0);
      if (strcmp (text, expected) != 0)
        fprintf (stderr, "%s, not %s\n", text, expected);
    }
  if (list)
    {
      Dev[id].drawing = NULL;
      _giza_drawing_destroy (list);
    }
  cpgclos ();
}

static void
check_round (void)
{
  int nsub;

  CHECK (fabs (cpgrnd (3.e-35f, &nsub) / 5.e-35 - 1.) < 1.e-5 && nsub == 5);
  CHECK (fabs (cpgrnd (-1.5e-30f, &nsub) / -2.e-30 - 1.) < 1.e-5 && nsub == 2);
  CHECK (cpgrnd (0.f, &nsub) == 0.f && nsub == 2);
}

int
main (void)
{
  static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };
  int style;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  check_round ();
  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      check_boxes (styles[style]);
    }
  return failures != 0;
}
