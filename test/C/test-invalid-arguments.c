/* giza - a scientific plotting library built on cairo
 *
 * What PGPLOT's routines do with arguments that make no sense: most are ignored, with a
 * message, so that a program goes on with the viewport or the window that it had before.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-invalid-arguments.dir"

/* Whether four numbers, in the order in which PGPLOT returns them, are near to those expected */
static int
are_four (const float *found, double x1, double x2, double y1, double y2)
{
  return fabs (found[0] - x1) < 1.e-5 && fabs (found[1] - x2) < 1.e-5
    && fabs (found[2] - y1) < 1.e-5 && fabs (found[3] - y2) < 1.e-5;
}

/* Check that the viewport is still the one that was set before, after one message */
static void
check_viewport_stays (int units, void (*set) (float, float, float, float), float left,
                      float right, float bottom, float top)
{
  float v[4];
  char *messages;

  set (0.5, 2., 1., 3.);
  catch_messages ();
  set (left, right, bottom, top);
  messages = caught_messages ();
  CHECK (count (messages, "\n") == 1 && count (messages, "giza_set_viewport") == 1);
  free (messages);
  cpgqvp (units, &v[0], &v[1], &v[2], &v[3]);
  CHECK (are_four (v, 0.5, 2., 1., 3.));
}

/* The left edge has to be to the left of the right one, and the bottom below the top */
static void
check_viewport (void)
{
  float v[4], w[4];

  CHECK (cpgopen ("viewport.png/PNG") > 0);

  check_viewport_stays (0, cpgsvp, 0.5, 0.5, 0.1, 0.9);
  check_viewport_stays (0, cpgsvp, 0.1, 0.9, 0.5, 0.5);
  check_viewport_stays (0, cpgsvp, 0.9, 0.1, 0.1, 0.9);
  check_viewport_stays (0, cpgsvp, 0.1, 0.9, 0.9, 0.1);
  check_viewport_stays (1, cpgvsiz, 1., 1., 1., 2.);
  check_viewport_stays (1, cpgvsiz, 2., 1., 1., 2.);
  check_viewport_stays (1, cpgvsiz, 1., 2., 2., 1.);

  /* there is no standard viewport if its margins take the whole page */
  cpgsvp (0.2, 0.4, 0.3, 0.6);
  cpgsch (10.);
  catch_messages ();
  cpgvstd ();
  free (caught_messages ());
  cpgqvp (0, &v[0], &v[1], &v[2], &v[3]);
  CHECK (are_four (v, 0.2, 0.4, 0.3, 0.6));

  /* the window stays as well */
  cpgswin (3., 4., 6., 5.);
  catch_messages ();
  cpgsvp (0.9, 0.1, 0.1, 0.9);
  free (caught_messages ());
  cpgqwin (&w[0], &w[1], &w[2], &w[3]);
  CHECK (are_four (w, 3., 4., 6., 5.));
  cpgclos ();
}

/* Check that the window is still the one that was set before, after one message */
static void
check_window_stays (void (*set) (float, float, float, float), float x1, float x2, float y1,
                    float y2)
{
  float v[4], w[4];
  char *messages;

  cpgsvp (0.2, 0.8, 0.2, 0.6);
  cpgswin (3., 4., 6., 5.);
  catch_messages ();
  set (x1, x2, y1, y2);
  messages = caught_messages ();
  CHECK (count (messages, "\n") == 1 && count (messages, "giza_set_window") == 1);
  free (messages);
  cpgqwin (&w[0], &w[1], &w[2], &w[3]);
  CHECK (are_four (w, 3., 4., 6., 5.));
  cpgqvp (0, &v[0], &v[1], &v[2], &v[3]);
  CHECK (are_four (v, 0.2, 0.8, 0.2, 0.6));
}

/* PGENV takes the standard viewport, but keeps the window and draws no box */
static void
check_environment_stays (float x1, float x2, float y1, float y2, int just)
{
  float v[4], w[4], standard[4];
  char *messages, *svg;

  CHECK (cpgopen ("environment.svg/SVG") > 0);
  cpgvstd ();
  cpgqvp (0, &standard[0], &standard[1], &standard[2], &standard[3]);
  cpgsvp (0.2, 0.8, 0.2, 0.6);
  cpgswin (3., 4., 6., 5.);
  catch_messages ();
  cpgenv (x1, x2, y1, y2, just, 0);
  messages = caught_messages ();
  CHECK (count (messages, "\n") == 1 && count (messages, "giza_set_environment") == 1);
  free (messages);
  cpgqwin (&w[0], &w[1], &w[2], &w[3]);
  CHECK (are_four (w, 3., 4., 6., 5.));
  cpgqvp (0, &v[0], &v[1], &v[2], &v[3]);
  CHECK (are_four (v, standard[0], standard[1], standard[2], standard[3]));
  /* a page with nothing on it can be left out */
  cpgmove (3., 5.);
  cpgdraw (4., 6.);
  cpgclos ();
  svg = slurp ("environment.svg");
  CHECK (svg != NULL && count (svg, "stroke-width") == 1);
  free (svg);
}

/* PGENV makes the viewport smaller, for scales of the same length, only for JUST = 1 */
static void
check_scales (void)
{
  float v[4];
  int just;

  CHECK (cpgopen ("scales.png/PNG") > 0);
  for (just = -1; just <= 2; just++)
    {
      cpgenv (0., 100., 0., 1., just, -2);
      cpgqvp (1, &v[0], &v[1], &v[2], &v[3]);
      CHECK ((v[1] - v[0] > 50. * (v[3] - v[2])) == (just == 1));
    }
  cpgclos ();
}

/* Neither axis can have equal ends */
static void
check_window (void)
{
  CHECK (cpgopen ("window.png/PNG") > 0);
  check_window_stays (cpgswin, 1., 1., 0., 2.);
  check_window_stays (cpgswin, 0., 2., 1., 1.);
  check_window_stays (cpgswin, 0., 0., 0., 0.);
  check_window_stays (cpgwnad, 1., 1., 0., 2.);
  check_window_stays (cpgwnad, 0., 2., 1., 1.);
  cpgclos ();

  check_environment_stays (1., 1., 0., 2., 0);
  check_environment_stays (0., 2., 1., 1., 1);
}

/* A fill style that does not exist is an outline. The distance of hatching lines cannot be
 * zero, but the other numbers of PGSHS are taken as they are, although not all are useful. */
static void
check_fill (void)
{
  static const int no_styles[] = { 0, 5, -1, 100 };
  static const struct { float set[3], spacing; int nmessages; } hatching[] = {
    { { 30., 0., 0.5 }, 1., 1 }, { { 45., 2., 1.5 }, 2., 1 }, { { 45., 2., -0.5 }, 2., 1 },
    { { 400., -2., 0. }, -2., 0 }, { { 45., 1., 1. }, 1., 0 }
  };
  float angle, spacing, phase;
  char *messages;
  int i, fill;

  CHECK (cpgopen ("fill.png/PNG") > 0);
  for (i = 0; i < (int) (sizeof (no_styles) / sizeof (no_styles[0])); i++)
    {
      cpgsfs (3);
      catch_messages ();
      cpgsfs (no_styles[i]);
      messages = caught_messages ();
      CHECK (count (messages, "\n") == 1 && count (messages, "giza_set_fill") == 1);
      free (messages);
      cpgqfs (&fill);
      CHECK (fill == 2);
    }
  for (i = 0; i < (int) (sizeof (hatching) / sizeof (hatching[0])); i++)
    {
      const float *set = hatching[i].set;

      catch_messages ();
      cpgshs (set[0], set[1], set[2]);
      messages = caught_messages ();
      CHECK (count (messages, "\n") == hatching[i].nmessages);
      free (messages);
      cpgqhs (&angle, &spacing, &phase);
      CHECK (angle == set[0] && spacing == hatching[i].spacing && phase == set[2]);
    }
  cpgclos ();
}

/* A color index that does not exist is the foreground, and not the color set before */
static void
check_color_index (void)
{
  static const int no_colors[] = { -1, 336, 500 };
  int i, color;

  CHECK (cpgopen ("color.png/PNG") > 0);
  for (i = 0; i < (int) (sizeof (no_colors) / sizeof (no_colors[0])); i++)
    {
      cpgsci (3);
      catch_messages ();
      cpgsci (no_colors[i]);
      free (caught_messages ());
      cpgqci (&color);
      CHECK (color == 1);
    }
  cpgclos ();
}

/* The number of lines with which a routine answers a range beyond the array */
static int
count_contour_messages (int routine, int i1, int i2)
{
  static const float a[4] = { 0.f, 1.f, 0.f, 1.f }, level = 0.5f;
  static const float tr[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };
  char *messages;
  int n;

  catch_messages ();
  if (routine == 0)
    cpgcont (a, 2, 2, i1, i2, 1, 2, &level, 1, tr);
  else if (routine == 1)
    cpgcons (a, 2, 2, i1, i2, 1, 2, &level, 1, tr);
  else
    cpgconb (a, 2, 2, i1, i2, 1, 2, &level, 1, tr, -1.f);
  messages = caught_messages ();
  n = count (messages, "\n");
  free (messages);
  return n;
}

/* Only PGCONT has a message if the range is not inside the array */
static void
check_contour_range (void)
{
  int routine;

  CHECK (cpgopen ("contour.png/PNG") > 0);
  for (routine = 0; routine < 3; routine++)
    {
      CHECK (count_contour_messages (routine, 1, 2) == 0);
      CHECK (count_contour_messages (routine, 0, 2) == (routine == 0));
      CHECK (count_contour_messages (routine, 1, 3) == (routine == 0));
      CHECK (count_contour_messages (routine, 2, 2) == (routine == 0));
    }
  cpgclos ();
}

int
main (void)
{
  static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };
  int style;

  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      check_viewport ();
      check_window ();
      check_scales ();
      check_fill ();
      check_color_index ();
      check_contour_range ();
    }
  return failures != 0;
}
