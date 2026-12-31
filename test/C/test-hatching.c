/* giza - a scientific plotting library built on cairo
 *
 * The places of hatching lines, in the lists that are kept of what is drawn.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-transforms-private.h"

#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-hatching.dir"

/* The distance between two lines in inches, for a spacing of 1 */
static double
unit_spacing (void)
{
  float x1, x2, y1, y2;
  int style;

  giza_get_page_style (&style);
  if (style == GIZA_PAGE_STYLE_GIZA)
    return 8. / (Dev[id].deviceUnitsPermm * 25.4);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  return fmin (x2 - x1, y2 - y1) / 100.;
}

/* As pghtch.f counts lines: from a line through the zero of the world coordinates, moved to
 * the left by the phase, in distances between lines. Both places are in inches from zero. */
static double
line_number (double x, double y, double angle, double spacing, double phase)
{
  angle *= acos (-1.) / 180.;
  return (y * cos (angle) - x * sin (angle)) / spacing - phase;
}

/* Hatch a rectangle, and check that each line at an angle that crosses it is there once */
static void
check_rectangle (int fill, double angle, double spacing, double phase, int reversed,
                 double x1, double x2, double y1, double y2)
{
  enum { MOST = 2000 };
  const double distance = spacing * unit_spacing (), sign = reversed ? -1. : 1.;
  const giza_step_t *step;
  int i, family, nfamilies = fill == 4 ? 2 : 1, npoints = 0;
  int nmissing = 0;

  cpgswin (reversed ? 1. : -3., reversed ? -3. : 1., 10., 14.);
  cpgsfs (fill);
  cpgshs (angle, spacing, phase);
  cpgrect (x1, x2, y1, y2);

  step = &Dev[id].drawing->steps[Dev[id].drawing->nsteps - 1];
  CHECK (step->kind == GIZA_STEP_LINE && step->path && step->outline);
  if (!step->path)
    return;

  for (family = 0; family < nfamilies; family++)
    {
      const double turned = angle + 90. * family;
      double first = HUGE_VAL, last = -HUGE_VAL;
      char found[MOST] = "";

      for (i = 0; i < 4; i++)
        {
          const double n = line_number (sign * (i % 2 ? x1 : x2), i / 2 ? y1 : y2, turned,
                                        distance, phase);

          first = fmin (first, n);
          last = fmax (last, n);
        }
      first = ceil (first - 1.e-4);
      last = floor (last + 1.e-4);
      CHECK (last - first > 3. && last - first < MOST - 1.);

      for (i = 0; i < step->path->cairo.num_data; i += step->path->cairo.data[i].header.length)
        {
          double x = step->path->cairo.data[i + 1].point.x;
          double y = step->path->cairo.data[i + 1].point.y, n;

          _giza_set_trans (GIZA_TRANS_WORLD);
          cairo_device_to_user (Dev[id].context, &x, &y);
          _giza_set_trans (GIZA_TRANS_IDEN);
          n = line_number (sign * x, y, turned, distance, phase);
          if (fabs (n - floor (n + 0.5)) > 1.e-3)
            continue;
          npoints++;
          /* a line can be just outside of the rectangle, where nothing of it is drawn */
          if (n > first - 0.5 && n < last + 0.5)
            found[(int) floor (n + 0.5 - first)]++;
        }
      /* both ends of each line */
      for (i = 0; i <= last - first; i++)
        nmissing += found[i] < 2;
    }
  CHECK (nmissing == 0);
  /* there are no others */
  CHECK (npoints >= step->path->cairo.num_data / 2);
}

static void
check_places (void)
{
  giza_drawing_t *list = NULL;

  CHECK (cpgopen ("a.svg/SVG") > 0);
  /* PGPLOT's pages have a list, and Giza's own get one */
  if (!Dev[id].drawing)
    list = Dev[id].drawing = _giza_drawing_create (0);
  CHECK (Dev[id].drawing != NULL);
  /* a unit of the world coordinates is an inch, and zero is not on the page */
  cpgvsiz (1., 5., 1., 5.);

  check_rectangle (3, 0., 1., 0., 0, -2., 0., 11., 13.);
  check_rectangle (3, 0., 1., 0.5, 0, -2., 0., 11., 13.);
  check_rectangle (3, 30., 2., 0., 0, -2., 0., 11., 13.);
  check_rectangle (3, 30., 2., 0.25, 0, -2.52, -0.1, 11.3, 13.2);
  check_rectangle (3, 45., 1., 0.25, 1, -2., 0., 11., 13.);
  check_rectangle (3, 135., 3., 0.75, 0, -2., 0., 11., 13.);
  check_rectangle (4, 0., 1., 0.25, 0, -2., 0., 11., 13.);
  check_rectangle (4, 30., 2., 0.75, 0, -2.3, -0.7, 11.1, 13.4);

  if (list)
    {
      Dev[id].drawing = NULL;
      _giza_drawing_destroy (list);
    }
  cpgclos ();
}

/* A shape has no lines, and also no outline, if the distance is negative */
static void
check_negative_spacing (void)
{
  char *svg;

  CHECK (cpgopen ("b.svg/SVG") > 0);
  cpgshs (45., -1., 0.);
  cpgsfs (3);
  cpgrect (0.2, 0.8, 0.2, 0.8);
  cpgsfs (4);
  cpgcirc (0.5, 0.5, 0.3);
  /* a page with nothing on it can be left out */
  cpgmove (0., 0.);
  cpgdraw (1., 1.);
  cpgclos ();
  svg = slurp ("b.svg");
  CHECK (svg != NULL && count (svg, "stroke-width") == 1);
  free (svg);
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
      check_places ();
      check_negative_spacing ();
    }
  return failures != 0;
}
