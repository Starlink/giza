/* giza - a scientific plotting library built on cairo
 *
 * The arrows of PGARRO, by the list of what is drawn on the page.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-cpgarro.dir"

/* PGARRO fills the head in the style of PGSAH, and shapes after it are filled as before */
static void
check_fill_style (void)
{
  int fill;

  CHECK (cpgopen ("a.png/PNG") > 0);
  cpgsah (1, 45., 0.3);
  cpgsfs (3);
  cpgarro (0.2, 0.2, 0.8, 0.8);
  cpgqfs (&fill);
  CHECK (fill == 3);
  cpgclos ();
}

/* The number of lines and of filled shapes that an arrow consists of */
static void
count_steps (int head, float x1, float y1, float x2, float y2, int *lines, int *fills)
{
  giza_drawing_t *list = NULL;
  int i, first;

  *lines = *fills = 0;
  CHECK (cpgopen ("a.svg/SVG") > 0);
  /* what is drawn is kept in a list. PGPLOT's pages have one, and Giza's own get one. */
  if (!Dev[id].drawing)
    list = Dev[id].drawing = _giza_drawing_create (0);
  CHECK (Dev[id].drawing != NULL);
  cpgslw (10);
  cpgsah (head, 45., 0.3);
  first = Dev[id].drawing->nsteps;
  cpgarro (x1, y1, x2, y2);
  for (i = first; i < Dev[id].drawing->nsteps; i++)
    {
      *lines += Dev[id].drawing->steps[i].kind == GIZA_STEP_LINE;
      *fills += Dev[id].drawing->steps[i].kind == GIZA_STEP_FILL;
    }
  if (list)
    {
      Dev[id].drawing = NULL;
      _giza_drawing_destroy (list);
    }
  cpgclos ();
}

/* A solid head has no line around it, with which it would grow with the line width. An
 * arrow without a length is a dot, as wide as a line. */
static void
check_steps (void)
{
  int lines, fills;

  count_steps (1, 0.2, 0.2, 0.8, 0.8, &lines, &fills);
  CHECK (lines == 1 && fills == 1);
  count_steps (2, 0.2, 0.2, 0.8, 0.8, &lines, &fills);
  CHECK (lines == 2 && fills == 0);
  count_steps (1, 0.5, 0.5, 0.5, 0.5, &lines, &fills);
  CHECK (lines == 1 && fills == 0);
}

/* The size in pixels of what is drawn on a page, whose first pixel has the background */
static void
measure_ink (const char *file, int *width, int *height)
{
  cairo_surface_t *image = cairo_image_surface_create_from_png (file);
  const int stride = cairo_image_surface_get_stride (image);
  const unsigned char *data = cairo_image_surface_get_data (image);
  int row, column, left = 100000, right = -1, top = 100000, bottom = -1;

  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  for (row = 0; row < cairo_image_surface_get_height (image); row++)
    for (column = 0; column < cairo_image_surface_get_width (image); column++)
      if (memcmp (data + row * stride + 4 * column, data, 4) != 0)
        {
          left = MIN (left, column);
          right = MAX (right, column);
          top = MIN (top, row);
          bottom = MAX (bottom, row);
        }
  cairo_surface_destroy (image);
  *width = right < 0 ? 0 : right - left + 1;
  *height = bottom < 0 ? 0 : bottom - top + 1;
}

/* The dot of an arrow without a length can be seen if lines have round ends, as on PGPLOT's
 * pages: it is as high and as wide as a line is thick. With the flat ends that Giza's own pages
 * have no line without a length can be seen. */
static void
check_dot (int style)
{
  int width, height, length, thickness;

  CHECK (cpgopen ("a.png/PNG") > 0);
  cpgslw (20);
  cpgmove (0.2, 0.5);
  cpgdraw (0.8, 0.5);
  cpgclos ();
  measure_ink ("a.png", &length, &thickness);
  CHECK (thickness > 5 && length > 10 * thickness);

  CHECK (cpgopen ("a.png/PNG") > 0);
  cpgslw (20);
  if (style == GIZA_PAGE_STYLE_GIZA)
    giza_set_line_cap (CAIRO_LINE_CAP_ROUND);
  cpgarro (0.5, 0.5, 0.5, 0.5);
  cpgclos ();
  measure_ink ("a.png", &width, &height);
  CHECK (abs (width - thickness) <= 1 && abs (height - thickness) <= 1);
  if (abs (width - thickness) > 1 || abs (height - thickness) > 1)
    fprintf (stderr, "The dot has %d by %d pixels, and the line %d\n", width, height, thickness);
}

/* PGSAH takes all angles, and all numbers for the part of the head that is cut away: a
 * negative one gives a head with a tip at both ends. The head is solid or an outline. */
static void
check_style (void)
{
  static const struct { int fill; float angle, cutback; int result; } styles[] = {
    { 1, 120., 0.3, 1 }, { 2, -30., 0., 2 }, { 1, 45., -1., 1 }, { 1, 45., 1.5, 1 },
    { 3, 45., 0.3, 2 }, { 4, 45., 0.3, 2 }, { 0, 45., 0.3, 2 }, { 7, 45., 0.3, 2 },
  };
  int i;

  CHECK (cpgopen ("a.png/PNG") > 0);
  for (i = 0; i < (int) (sizeof (styles) / sizeof (styles[0])); i++)
    {
      float angle, cutback;
      char *messages;
      int fill;

      catch_messages ();
      cpgsah (styles[i].fill, styles[i].angle, styles[i].cutback);
      cpgarro (0.2, 0.2, 0.8, 0.8);
      messages = caught_messages ();
      CHECK (count (messages, "\n") == 0);
      free (messages);
      cpgqah (&fill, &angle, &cutback);
      CHECK (fill == styles[i].result);
      CHECK (angle == styles[i].angle && cutback == styles[i].cutback);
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
      check_fill_style ();
      check_steps ();
      check_dot (styles[style]);
      check_style ();
    }
  return failures != 0;
}
