/* giza - a scientific plotting library built on cairo
 *
 * The lines that PGHI2D draws, and those that it leaves out as they are behind others, in the
 * lists that are kept of what is drawn.
 */
#include "check.h"
#include "drawn-lines.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-cpghi2d-lines.dir"

/* Rows 2 and 3 are drawn, of columns 2 to 5 */
static const float data[4][6] = {
  { 9.f, 9.f, 9.f, 9.f, 9.f, 9.f },
  { 9.f, 1.f, 3.f, 2.f, 2.f, 9.f },
  { 9.f, 2.f, 1.f, 1.f, 3.f, 9.f },
  { 9.f, 9.f, 9.f, 9.f, 9.f, 9.f }
};

static const float x[4] = { 1.f, 2.f, 3.f, 4.f };

/* Whether these lines are drawn for a shift between the rows, in this order. The rows are one
 * unit apart. */
static int
are_lines (int first, int last, int offset, int centered, const piece_t *expected, int n)
{
  const int step = Dev[id].drawing->nsteps;
  float work[4];

  cpghi2d (data[0], 6, 4, 2, 5, first, last, x, offset, 1.f, centered, work);
  return are_pieces (step, expected, n);
}

static void
check_lines (void)
{
  /* a step at each side of a bin, down to the bottom of the window after the last one. The
   * tops of two bins of the same height are one piece. */
  static const piece_t one_row[] = {
    { 1., 1., 2., 1. }, { 2., 1., 2., 3. }, { 2., 3., 3., 3. }, { 3., 3., 3., 2. },
    { 3., 2., 5., 2. }, { 5., 2., 5., 0. }
  };
  static const piece_t centered[] = {
    { 0.5, 1., 1.5, 1. }, { 1.5, 1., 1.5, 3. }, { 1.5, 3., 2.5, 3. }, { 2.5, 3., 2.5, 2. },
    { 2.5, 2., 4.5, 2. }, { 4.5, 2., 4.5, 0. }
  };
  static const piece_t two_rows[] = {
    { 1., 1., 2., 1. }, { 2., 1., 2., 3. }, { 2., 3., 3., 3. }, { 3., 3., 3., 2. },
    { 3., 2., 5., 2. }, { 5., 2., 5., 0. },
    { 1., 3., 2., 3. },
    { 4., 2., 4., 4. }, { 4., 4., 5., 4. }, { 5., 4., 5., 2. }
  };
  static const piece_t to_the_right[] = {
    { 1., 1., 2., 1. }, { 2., 1., 2., 3. }, { 2., 3., 3., 3. }, { 3., 3., 3., 2. },
    { 3., 2., 5., 2. }, { 5., 2., 5., 0. },
    { 5., 4., 6., 4. }, { 6., 4., 6., 1. }
  };
  static const piece_t to_the_left[] = {
    { 1., 1., 2., 1. }, { 2., 1., 2., 3. }, { 2., 3., 3., 3. }, { 3., 3., 3., 2. },
    { 3., 2., 5., 2. }, { 5., 2., 5., 0. },
    { 0., 3., 1., 3. }, { 1., 3., 1., 2. }, { 1., 2., 2., 2. }, { 2., 2., 2., 3. },
    { 3., 2., 3., 4. }, { 3., 4., 4., 4. }, { 4., 4., 4., 2. }
  };
  /* row 3 and then row 2, which starts at the top of the first bin that is seen */
  static const piece_t reversed[] = {
    { 1., 2., 2., 2. }, { 2., 2., 2., 1. }, { 2., 1., 4., 1. },
    { 4., 1., 4., 3. }, { 4., 3., 5., 3. }, { 5., 3., 5., 0. },
    { 2., 4., 3., 4. }, { 3., 4., 3., 3. }, { 3., 3., 4., 3. }
  };
  giza_drawing_t *list = NULL;
  piece_t pieces[MOST_PIECES];
  float work[4];
  int step;

  CHECK (cpgopen ("a.svg/SVG") > 0);
  /* PGPLOT's pages have a list, and Giza's own get one */
  if (!Dev[id].drawing)
    list = Dev[id].drawing = _giza_drawing_create (0);
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (-1., 8., 0., 6.);

  CHECK (are_lines (2, 2, 0, 0, one_row, 6));
  CHECK (are_lines (2, 2, 0, 1, centered, 6));
  CHECK (are_lines (2, 3, 0, 0, two_rows, 10));
  CHECK (are_lines (2, 3, 1, 0, to_the_right, 8));
  CHECK (are_lines (2, 3, -1, 0, to_the_left, 13));
  CHECK (are_lines (3, 2, 0, 0, reversed, 9));

  /* rows that are further apart than they are long, which hide nothing of each other */
  step = Dev[id].drawing->nsteps;
  cpghi2d (data[0], 6, 4, 2, 5, 2, 3, x, 9, 1.f, 0, work);
  CHECK (get_pieces (step, pieces) == 12);
  step = Dev[id].drawing->nsteps;
  cpghi2d (data[0], 6, 4, 2, 5, 2, 3, x, -9, 1.f, 0, work);
  CHECK (get_pieces (step, pieces) == 12);

  /* ranges that go beyond the array */
  step = Dev[id].drawing->nsteps;
  cpghi2d (data[0], 6, 2, 2, 5, 2, 3, x, 0, 1.f, 0, work);
  cpghi2d (data[0], 6, 2, 2, 5, 3, 2, x, 0, 1.f, 0, work);
  cpghi2d (data[1], 6, 3, 2, 5, 0, 1, x, 0, 1.f, 0, work);
  cpghi2d (data[1], 5, 3, 3, 6, 1, 1, x, 0, 1.f, 0, work);
  cpghi2d (data[1], 6, 3, 0, 3, 2, 2, x, 0, 1.f, 0, work);
  CHECK (get_pieces (step, pieces) == 0);

  if (list)
    {
      Dev[id].drawing = NULL;
      _giza_drawing_destroy (list);
    }
  cpgclos ();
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

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      check_lines ();
    }
  return failures != 0;
}
