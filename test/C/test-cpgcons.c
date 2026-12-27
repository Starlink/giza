/* giza - a scientific plotting library built on cairo
 *
 * cpgcont chooses the line style if the number of levels is positive, and
 * dashes the contours at negative levels. cpgcons and cpgconb always draw in
 * the current line style.
 */
#include <cpgplot.h>
#include "check.h"

#define N 20

static float data[N * N];
static const float tr[6] = { 0., 1., 0., 0., 0., 1. };
static const float level = -5.;

/* Draw a contour at a negative level, with the current line style solid, and
 * return the number of dashed lines */
static int
count_dashed (const char *routine)
{
  char name[80], device[90];
  char *svg;
  int dashed;

  snprintf (name, sizeof (name), "test-cpgcons-%s.svg", routine);
  snprintf (device, sizeof (device), "%s/svg", name);
  CHECK (cpgopen (device) > 0);
  cpgenv (0., N, 0., N, 1, 0);
  cpgsls (1);
  if (strcmp (routine, "cpgcont") == 0)
    cpgcont (data, N, N, 1, N, 1, N, &level, 1, tr);
  else if (strcmp (routine, "cpgcons") == 0)
    cpgcons (data, N, N, 1, N, 1, N, &level, 1, tr);
  else
    cpgconb (data, N, N, 1, N, 1, N, &level, 1, tr, -1000.);
  cpgclos ();

  svg = slurp (name);
  CHECK (svg != NULL);
  dashed = count (svg, "stroke-dasharray");
  free (svg);
  return dashed;
}

int
main (void)
{
  int i;

  for (i = 0; i < N * N; i++)
    data[i] = -(i % N);

  CHECK (count_dashed ("cpgcont") == 1);
  CHECK (count_dashed ("cpgcons") == 0);
  CHECK (count_dashed ("cpgconb") == 0);

  return failures;
}
