/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test giza_axis with the same value at both ends */
#include <giza.h>
#include <unistd.h>

#include "check.h"

#define FILE_NAME "test-axis-ends.svg"

/* The number of paths and letters on a page with one axis */
static int
drawn (const char *options, double v1, double v2, double tick)
{
  char *text;
  int n;

  remove (FILE_NAME);
  CHECK (giza_open_device (FILE_NAME "/svg", "unused") > 0);
  giza_change_page ();
  giza_set_viewport (0.1, 0.9, 0.1, 0.9);
  giza_set_window (0., 1., 0., 1.);
  giza_axis (options, 0., 0.5, 1., 0.5, v1, v2, tick, 0,
             0.5, 0.5, 0.5, 1., 0.);
  giza_close_device ();

  text = slurp (FILE_NAME);
  CHECK (text != NULL);
  n = count (text, "<path") + count (text, "<use");
  free (text);
  remove (FILE_NAME);
  return n;
}

int
main (void)
{
  static const char *const options[] = { "", "T", "TS", "N", "TSN", "TSNL" };
  size_t i;

  /* the signal ends a program that is in a loop without end */
  alarm (20);
  for (i = 0; i < sizeof (options) / sizeof (options[0]); i++)
    {
      CHECK (drawn (options[i], 0., 3., 0.) > 0);
      CHECK (drawn (options[i], 3., 0., 0.) > 0);
      CHECK (drawn (options[i], 3., 3., 0.) == 0);
      CHECK (drawn (options[i], 0., 0., 0.) == 0);
      CHECK (drawn (options[i], 3., 3., 1.) == 0);
    }

  return failures;
}
