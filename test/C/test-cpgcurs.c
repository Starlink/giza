/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test cpgcurs and cpgband on a device without a cursor: they return 0 with a character of 0,
   and the position stays, as in PGPLOT. */
#include <cpgplot.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"

int
main (void)
{
  float x = 2.f, y = 3.f;
  char key = 'k';

  if (cpgopen ("/null") <= 0)
    return EXIT_FAILURE;

  CHECK (cpgcurs (&x, &y, &key) == 0);
  CHECK (key == '\0');
  CHECK (x == 2.f && y == 3.f);

  key = 'k';
  CHECK (cpgband (2, 1, 1.f, 1.f, &x, &y, &key) == 0);
  CHECK (key == '\0');
  CHECK (x == 2.f && y == 3.f);

  cpgend ();
  return failures > 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}
