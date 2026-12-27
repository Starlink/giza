/* giza test program — see COPYING.LESSER in the top-level directory.
 * Copyright (c) 2026 Keith Arnaud
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test cpgconf (fill between two contour levels) */
#include <cpgplot.h>
#include <giza.h>
#include <math.h>

#include "check.h"

#define NX 100
#define NY 100

#define RANGE_FILE "test-cpgconf-range.svg"

/* The number of paths on a page after filling the given range, counted from 1,
 * of an array of 10 by 10 points */
static int
paths_of_range (int i1, int i2, int j1, int j2, int use_double)
{
  /* the points after the array have values that would be filled */
  static float data[30 * 30];
  static double ddata[30 * 30];
  const float tr[6] = { 0.f, 0.05f, 0.f, 0.f, 0.f, 0.05f };
  const double affine[6] = { 0.05, 0., 0., 0.05, 0., 0. };
  char *text;
  int i, npaths;

  for (i = 0; i < 30 * 30; i++)
    ddata[i] = data[i] = (float) (i % 2);

  remove (RANGE_FILE);
  CHECK (cpgopen (RANGE_FILE "/svg") > 0);
  cpgpage ();
  if (use_double)
    giza_contour_fill (10, 10, ddata, i1 - 1, i2 - 1, j1 - 1, j2 - 1,
                       0.2, 0.8, affine);
  else
    cpgconf (data, 10, 10, i1, i2, j1, j2, 0.2f, 0.8f, tr);
  cpgclos ();

  text = slurp (RANGE_FILE);
  CHECK (text != NULL);
  npaths = count (text, "<path");
  free (text);
  remove (RANGE_FILE);
  return npaths;
}

/* Nothing is drawn if the range is not inside the array */
static void
check_range (void)
{
  int use_double;

  for (use_double = 0; use_double <= 1; use_double++)
    {
      CHECK (paths_of_range (1, 10, 1, 10, use_double) > 0);
      CHECK (paths_of_range (2, 5, 3, 4, use_double) > 0);
      CHECK (paths_of_range (0, 10, 1, 10, use_double) == 0);
      CHECK (paths_of_range (1, 11, 1, 10, use_double) == 0);
      CHECK (paths_of_range (1, 10, 0, 10, use_double) == 0);
      CHECK (paths_of_range (1, 10, 1, 20, use_double) == 0);
      CHECK (paths_of_range (5, 5, 1, 10, use_double) == 0);
      CHECK (paths_of_range (1, 10, 6, 2, use_double) == 0);
    }
}

int main()
{
  float data[NX * NY];
  float tr[6];
  int i, j;

  /* data = x * cos(3*x*y) over [-1.5, 1.5] */
  tr[0] = -1.5f - 3.0f / NX;
  tr[1] = 3.0f / NX;
  tr[2] = 0.0f;
  tr[3] = -1.5f - 3.0f / NY;
  tr[4] = 0.0f;
  tr[5] = 3.0f / NY;

  for (j = 0; j < NY; j++) {
    for (i = 0; i < NX; i++) {
      float x = tr[0] + tr[1] * (i + 1);
      float y = tr[3] + tr[5] * (j + 1);
      data[j * NX + i] = x * cosf(3.0f * x * y);
    }
  }

  check_range ();

  if (cpgopen("test-cpgconf.png/png") <= 0) return 1;

  cpgenv(-1.5f, 1.5f, -1.5f, 1.5f, 1, 0);
  cpglab("X", "Y", "cpgconf: filled contours");

  /* Fill bands with different colors */
  float levels[] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
  int colors[]   = {2, 3, 5, 7};  /* red, green, cyan, yellow */
  int nlev = 5;

  for (i = 0; i < nlev - 1; i++) {
    cpgsci(colors[i]);
    cpgconf(data, NX, NY, 1, NX, 1, NY, levels[i], levels[i + 1], tr);
  }

  /* Overlay line contours in black */
  cpgsci(1);
  float cont[] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
  cpgcont(data, NX, NY, 1, NX, 1, NY, cont, 5, tr);

  cpgbox("BCNTS", 0.0f, 0, "BCNTS", 0.0f, 0);

  cpgend();
  return failures;
}
