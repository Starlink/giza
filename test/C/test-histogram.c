/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test which values giza_histogram counts */
#include <giza.h>
#include <math.h>

#include "check.h"

/* The top of the window for a histogram from 0 to 10 in 5 bins of n times the
 * same value and once the value 5. It depends on the number in the fullest bin */
static double
top_of_window (int n, double value)
{
  double data[41], x1, x2, y1, y2;
  int i;

  for (i = 0; i < n; i++)
    data[i] = value;
  data[n] = 5.;

  giza_histogram (n + 1, data, 0., 10., 5, 0);
  giza_get_window (&x1, &x2, &y1, &y2);
  CHECK (x1 == 0. && x2 == 10. && y1 == 0.);
  return y2;
}

int
main (void)
{
  CHECK (giza_open_device ("/null", "unused") > 0);

  const double one = top_of_window (0, 0.);

  /* values in a bin, with one at its start */
  CHECK (top_of_window (40, 0.) > one);
  CHECK (top_of_window (40, 1.9) > one);
  CHECK (top_of_window (40, 9.9) > one);

  /* values below the range, by less and by more than the width of a bin */
  CHECK (top_of_window (40, -0.1) == one);
  CHECK (top_of_window (40, -1.9) == one);
  CHECK (top_of_window (40, -2.1) == one);

  /* values above the range, and what is not a number or too large for an int */
  CHECK (top_of_window (40, 10.1) == one);
  CHECK (top_of_window (40, 1.e30) == one);
  CHECK (top_of_window (40, -1.e30) == one);
  CHECK (top_of_window (40, NAN) == one);
  CHECK (top_of_window (40, INFINITY) == one);

  giza_close_device ();
  return failures;
}
