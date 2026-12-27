/* giza - a scientific plotting library built on cairo
 *
 * Contours are drawn as continuous lines: one closed path around each summit,
 * an open path where a line meets the edge or blanked data, and a dash pattern
 * that runs along the line. Values equal to the level count as above it.
 */
#include <giza.h>
#include <math.h>
#include "check.h"

#define N 201
#define BLANK -1000.

static double data[N * N];
static const double affine[6] = { 1., 0., 0., 1., 0., 0. };

/* Distance squared of a grid point from (x, y) */
static double
distance2 (int i, int j, double x, double y)
{
  return (i - x) * (i - x) + (j - y) * (j - y);
}

/* Add a Gaussian centered on (x, y) */
static void
add_gaussian (double height, double x, double y, double sigma)
{
  int i, j;

  for (j = 0; j < N; j++)
    for (i = 0; i < N; i++)
      data[j * N + i] += height * exp (-0.5 * distance2 (i, j, x, y)
                                       / (sigma * sigma));
}

static void
clear_data (void)
{
  int i;

  for (i = 0; i < N * N; i++)
    data[i] = 0.;
}

/* Two flat areas: a square block in the middle and the background around it */
static void
set_block (double background, double block, int first, int last)
{
  int i, j;

  for (j = 0; j < N; j++)
    for (i = 0; i < N; i++)
      data[j * N + i] = (i >= first && i <= last && j >= first && j <= last)
                        ? block : background;
}

/* Start a plot that has the axes only. The file is prefix.svg. The window is
 * larger than the data because cairo also writes a path for the clipping region
 * if a line comes close to its edge */
static void
open_plot (const char *prefix)
{
  CHECK (giza_open_device ("/svg", prefix) > 0);
  giza_set_environment (-10., N + 10., -10., N + 10., 1, 0);
}

/* Finish the plot and return the text of its file, which the caller frees */
static char *
close_plot (const char *prefix)
{
  char name[80];
  char *svg;

  giza_close_device ();
  snprintf (name, sizeof (name), "%s.svg", prefix);
  svg = slurp (name);
  CHECK (svg != NULL);
  return svg;
}

/* The file for contours of the data at the given levels */
static char *
contour_plot (const char *prefix, int ncont, const double *levels)
{
  open_plot (prefix);
  giza_contour (N, N, data, 0, N - 1, 0, N - 1, ncont, levels, affine);
  return close_plot (prefix);
}

/* How the element for a stroke starts, in cairo 1.18 and in older versions */
static const char *const strokes[2] = { "<path fill=\"none\"",
                                        "<path style=\"fill:none;" };

/* The number of strokes in a file */
static int
count_strokes (const char *svg)
{
  return count (svg, strokes[0]) + count (svg, strokes[1]);
}

/* Cuts the text of a file down to the last line that was stroked */
static char *
last_stroke (char *svg)
{
  char *last = NULL, *next, *end;
  int i;

  for (i = 0; i < 2; i++)
    for (next = svg; next && (next = strstr (next, strokes[i])) != NULL; next++)
      if (!last || next > last)
        last = next;

  CHECK (last != NULL);
  if (last && (end = strstr (last, "/>")) != NULL)
    *end = '\0';

  return last;
}

/* Ranges of grid points that are not inside the array, or have no cells, draw
 * nothing, and neither does a call with no levels. The device can still be used */
static void
check_nothing_drawn (const char *empty_svg)
{
#define SIZE 50
  static const int ranges[][4] = {
    { 0, SIZE, 0, SIZE - 1 }, { 0, SIZE + 10, 0, SIZE - 1 },
    { -1, SIZE - 1, 0, SIZE - 1 }, { 5, 5, 0, SIZE - 1 }, { 6, 5, 0, SIZE - 1 },
    { 0, SIZE - 1, 0, SIZE }, { 0, SIZE - 1, 0, SIZE + 10 },
    { 0, SIZE - 1, -1, SIZE - 1 }, { 0, SIZE - 1, 5, 5 }, { 0, SIZE - 1, 6, 5 }
  };
  static float fdata[N * N];
  const double level = 0.5, *start = data + N;
  const float flevel = 0.5, *fstart = fdata + N;
  const float faffine[6] = { 1., 0., 0., 1., 0., 0. };
  char *svg;
  size_t k;
  int i;

  /* stripes, which have a contour between every two columns. The arrays start
   * inside the data so that there are values on all sides of them */
  for (i = 0; i < N * N; i++)
    fdata[i] = data[i] = i % 2;

  open_plot ("test-contour-lines-nothing");
  giza_stop_warnings ();
  for (k = 0; k < sizeof (ranges) / sizeof (ranges[0]); k++)
    {
      const int i1 = ranges[k][0], i2 = ranges[k][1];
      const int j1 = ranges[k][2], j2 = ranges[k][3];

      giza_contour (SIZE, SIZE, start, i1, i2, j1, j2, 1, &level, affine);
      giza_contour_float (SIZE, SIZE, fstart, i1, i2, j1, j2, 1, &flevel,
                          faffine);
      giza_contour_blanked (SIZE, SIZE, start, i1, i2, j1, j2, 1, &level,
                            affine, BLANK);
      giza_contour_blanked_float (SIZE, SIZE, fstart, i1, i2, j1, j2, 1,
                                  &flevel, faffine, BLANK);
      giza_contour_labelled (SIZE, SIZE, start, i1, i2, j1, j2, level, affine,
                             "o", 20, 10);
      giza_contour_labelled_float (SIZE, SIZE, fstart, i1, i2, j1, j2, flevel,
                                   faffine, "o", 20, 10);
    }
  giza_start_warnings ();

  giza_contour (SIZE, SIZE, start, 0, SIZE - 1, 0, SIZE - 1, 0, &level, affine);
  giza_contour_float (SIZE, SIZE, fstart, 0, SIZE - 1, 0, SIZE - 1, 0, &flevel,
                      faffine);

  /* two columns, so one line */
  giza_contour (SIZE, SIZE, start, 0, 1, 0, SIZE - 1, 1, &level, affine);
  svg = close_plot ("test-contour-lines-nothing");
  CHECK (count_strokes (svg) - count_strokes (empty_svg) == 1);
  CHECK (count (svg, "<use") == count (empty_svg, "<use"));
  free (svg);
#undef SIZE
}

int
main (void)
{
  const double half = 0.5, minus_half = -0.5, column = 100., radius2 = 2500.;
  const double zero = 0.;
  const double unordered[3] = { 0.8, 0.2, 0.5 };
  char *empty_svg, *svg, *negative_svg, *own_style_svg, *two_svg, *ramp_svg;
  char *blanked_svg, *circle_svg, *unordered_svg, *labelled_svg;
  char *raised_svg, *lowered_svg, *top_svg, *point_svg;
  int i, j, style;

  open_plot ("test-contour-lines-empty");
  empty_svg = close_plot ("test-contour-lines-empty");

  /* one circular contour of a Gaussian */
  clear_data ();
  add_gaussian (1., 100., 100., 30.);
  svg = contour_plot ("test-contour-lines", 1, &half);
  CHECK (count (svg, "<path") - count (empty_svg, "<path") == 1);
  CHECK (count (svg, " Z") - count (empty_svg, " Z") == 1);
  CHECK (count (svg, "stroke-dasharray") == 0);

  /* the levels can be in any order */
  unordered_svg = contour_plot ("test-contour-lines-unordered", 3, unordered);
  CHECK (count (unordered_svg, "<path") - count (empty_svg, "<path") == 3);

  /* negative levels are dashed if the number of levels is positive, and the
   * line style is the same afterwards */
  clear_data ();
  add_gaussian (-1., 100., 100., 30.);
  open_plot ("test-contour-lines-negative");
  giza_contour (N, N, data, 0, N - 1, 0, N - 1, 1, &minus_half, affine);
  giza_get_line_style (&style);
  CHECK (style == GIZA_LS_SOLID);
  negative_svg = close_plot ("test-contour-lines-negative");
  CHECK (count (negative_svg, "stroke-dasharray") == 1);

  /* otherwise they have the current line style */
  own_style_svg = contour_plot ("test-contour-lines-own-style", -1, &minus_half);
  CHECK (count (own_style_svg, "<path") - count (empty_svg, "<path") == 1);
  CHECK (count (own_style_svg, "stroke-dasharray") == 0);

  /* two separate Gaussians at one level */
  clear_data ();
  add_gaussian (1., 50., 100., 12.);
  add_gaussian (1., 150., 100., 12.);
  two_svg = contour_plot ("test-contour-lines-two", 1, &half);
  CHECK (count (two_svg, "<path") - count (empty_svg, "<path") == 2);

  /* a level that passes exactly through a column of grid points */
  for (j = 0; j < N; j++)
    for (i = 0; i < N; i++)
      data[j * N + i] = i;
  ramp_svg = contour_plot ("test-contour-lines-ramp", 1, &column);
  CHECK (count (ramp_svg, "<path") - count (empty_svg, "<path") == 1);
  CHECK (count (ramp_svg, " Z") == count (empty_svg, " Z"));

  /* a circle that passes exactly through some grid points, such as those 30
   * and 40 from the center, and between the others */
  for (j = 0; j < N; j++)
    for (i = 0; i < N; i++)
      data[j * N + i] = distance2 (i, j, 100., 100.);
  circle_svg = contour_plot ("test-contour-lines-circle", 1, &radius2);
  CHECK (count (circle_svg, "<path") - count (empty_svg, "<path") == 1);
  CHECK (count (circle_svg, " Z") - count (empty_svg, " Z") == 1);

  /* The same circle labeled with one character. Its length is 314 cells, so
   * there are 16 labels at 10, 30, ... 310. They leave 16 gaps in a single
   * stroke. The shape of each character is a path too, but a filled one */
  open_plot ("test-contour-lines-labelled");
  giza_contour_labelled (N, N, data, 0, N - 1, 0, N - 1, radius2, affine,
                         "o", 20, 10);
  labelled_svg = close_plot ("test-contour-lines-labelled");
  CHECK (count (labelled_svg, "<use") - count (empty_svg, "<use") == 16);
  CHECK (count_strokes (labelled_svg) - count_strokes (empty_svg) == 1);
  CHECK (count (last_stroke (labelled_svg), " M ") == 16);

  /* a blanked column through the center leaves two open lines */
  for (j = 0; j < N; j++)
    data[j * N + 100] = BLANK;
  open_plot ("test-contour-lines-blanked");
  giza_contour_blanked (N, N, data, 0, N - 1, 0, N - 1, 1, &radius2, affine,
                        BLANK);
  blanked_svg = close_plot ("test-contour-lines-blanked");
  CHECK (count (blanked_svg, "<path") - count (empty_svg, "<path") == 2);
  CHECK (count (blanked_svg, " Z") == count (empty_svg, " Z"));

  /* a background at the level is above it, and so is a raised block */
  set_block (0., 1., 80, 120);
  raised_svg = contour_plot ("test-contour-lines-raised", 1, &zero);
  CHECK (count (raised_svg, "<path") == count (empty_svg, "<path"));

  /* a lowered block has an outline, which is at the 168 grid points around it
   * because the values there are equal to the level */
  set_block (0., -1., 80, 120);
  lowered_svg = contour_plot ("test-contour-lines-lowered", 1, &zero);
  CHECK (count (lowered_svg, "<path") - count (empty_svg, "<path") == 1);
  CHECK (count (lowered_svg, " Z") - count (empty_svg, " Z") == 1);
  CHECK (count (last_stroke (lowered_svg), " L ") <= 168);

  /* so has a block with a flat top at the level: the 160 points on its edge */
  set_block (-1., 0., 80, 120);
  top_svg = contour_plot ("test-contour-lines-top", 1, &zero);
  CHECK (count (top_svg, "<path") - count (empty_svg, "<path") == 1);
  CHECK (count (top_svg, " Z") - count (empty_svg, " Z") == 1);
  CHECK (count (last_stroke (top_svg), " L ") <= 160);

  /* the outline of a single point at the level has no length */
  set_block (-1., 0., 100, 100);
  point_svg = contour_plot ("test-contour-lines-point", 1, &zero);
  CHECK (count (point_svg, "<path") == count (empty_svg, "<path"));

  check_nothing_drawn (empty_svg);

  free (empty_svg);
  free (svg);
  free (unordered_svg);
  free (negative_svg);
  free (own_style_svg);
  free (two_svg);
  free (ramp_svg);
  free (circle_svg);
  free (labelled_svg);
  free (blanked_svg);
  free (raised_svg);
  free (lowered_svg);
  free (top_svg);
  free (point_svg);

  return failures;
}
