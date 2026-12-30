/* giza - a scientific plotting library built on cairo
 *
 * The lines that PGHIST draws, in the lists that are kept of what is drawn.
 */
#include "check.h"
#include "drawn-lines.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-cpghist.dir"

/* The values are 2, 3, 0 and 1 in four bins from 0 to 8, and two outside of them */
static const float data[] = { 0.5f, 1.f, 2.5f, 3.f, 3.5f, 7.f, -1.f, 9.f };

/* Whether these lines are drawn with an option and a fill style, in this order */
static int
are_lines (int option, int fill, const piece_t *expected, int nexpected)
{
  const int step = Dev[id].drawing->nsteps;
  int filled;

  cpgsfs (fill);
  cpghist (8, data, 0.f, 8.f, 4, option);
  /* the fill style of the caller stays */
  cpgqfs (&filled);
  return are_pieces (step, expected, nexpected) && filled == fill;
}

static void
check_lines (void)
{
  /* each bin has its sides, down to zero, and an empty one the line at zero */
  static const piece_t bins[] = {
    { 0., 0., 0., 2. }, { 0., 2., 2., 2. }, { 2., 2., 2., 0. },
    { 2., 2., 2., 3. }, { 2., 3., 4., 3. }, { 4., 3., 4., 0. },
    { 4., 0., 6., 0. },
    { 6., 0., 6., 1. }, { 6., 1., 8., 1. }, { 8., 1., 8., 0. }
  };
  /* one line along the tops */
  static const piece_t outline[] = {
    { 0., 0., 0., 2. }, { 0., 2., 2., 2. }, { 2., 2., 2., 3. }, { 2., 3., 4., 3. },
    { 4., 3., 4., 0. }, { 6., 0., 6., 1. }, { 6., 1., 8., 1. }
  };
  giza_drawing_t *list = NULL;
  piece_t pieces[MOST_PIECES];
  int fill, step;

  CHECK (cpgopen ("a.svg/SVG") > 0);
  /* PGPLOT's pages have a list, and Giza's own get one */
  if (!Dev[id].drawing)
    list = Dev[id].drawing = _giza_drawing_create (0);
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (-1., 9., -1., 5.);

  /* the fill style matters only for option 3 */
  for (fill = 1; fill <= 4; fill++)
    {
      CHECK (are_lines (1, fill, bins, 10));
      CHECK (are_lines (5, fill, outline, 7));
    }
  CHECK (are_lines (3, 1, NULL, 0));
  CHECK (Dev[id].drawing->steps[Dev[id].drawing->nsteps - 1].kind == GIZA_STEP_FILL);

  /* one rectangle for each bin that is not empty */
  step = Dev[id].drawing->nsteps;
  cpgsfs (2);
  cpghist (8, data, 0.f, 8.f, 4, 3);
  CHECK (get_pieces (step, pieces) == 12);

  /* there are no other options */
  CHECK (are_lines (7, 1, NULL, 0));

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
