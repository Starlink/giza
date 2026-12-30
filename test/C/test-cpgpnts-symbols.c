/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test that cpgpnts draws the points for which there is no symbol with the first one, as pgpnts.f
   does. The picture is the same as that of single points with these symbols. */
#include <cpgplot.h>
#include <giza.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"

#define N 5
#define FILE_NAME "test-cpgpnts-symbols.png"

/* What is in the file of a page with the points. The caller frees it. */
static char *
draw (const int *symbols, int ns, const int *single, long *size)
{
  const float x[N] = { 1.f, 3.f, 5.f, 7.f, 9.f }, y[N] = { 2.f, 8.f, 4.f, 6.f, 3.f };
  FILE *file;
  char *bytes;
  int i;

  CHECK (cpgopen (FILE_NAME "/png") > 0);
  cpgenv (0.f, 10.f, 0.f, 10.f, 0, 0);
  cpgsch (3.f);
  if (single)
    for (i = 0; i < N; i++)
      cpgpt1 (x[i], y[i], single[i]);
  else
    cpgpnts (N, x, y, symbols, ns);
  cpgclos ();

  bytes = slurp (FILE_NAME);
  CHECK (bytes != NULL);
  *size = 0;
  file = fopen (FILE_NAME, "rb");
  if (file)
    {
      fseek (file, 0, SEEK_END);
      *size = ftell (file);
      fclose (file);
    }
  return bytes;
}

static void
check (const char *page, const int *symbols, int ns, const int *expected)
{
  long size, expected_size;
  char *one = draw (symbols, ns, NULL, &size);
  char *other = draw (NULL, 0, expected, &expected_size);

  if (!one || !other || size != expected_size || memcmp (one, other, (size_t) size) != 0)
    {
      fprintf (stderr, "%s: %d symbols for %d points are not drawn as in PGPLOT\n", page, ns, N);
      failures++;
    }
  free (one);
  free (other);
}

int
main (void)
{
  /* cpgpnts gets the address of the second one, so that nothing before it is read */
  const int symbols[N + 3] = { 5, 3, 7, 4, 6, 11, 12, 8 };
  const int *given = symbols + 1;
  const int two[N] = { 3, 7, 3, 3, 3 }, one[N] = { 3, 3, 3, 3, 3 };
  int i;

  for (i = 0; i < 2; i++)
    {
      const char *page = i == 0 ? "Giza's page" : "PGPLOT's page";

      giza_set_page_style (i == 0 ? GIZA_PAGE_STYLE_GIZA : GIZA_PAGE_STYLE_PGPLOT);
      check (page, given, 2, two);
      check (page, given, 1, one);
      check (page, given, 0, one);
      check (page, given, N, given);
      check (page, given, N + 2, given);
    }

  return failures > 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}
