/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test that cpghist without data, without a range or without bins gives one warning and does nothing
   else, as pghist.f: it draws nothing, does not start a page, and the window and the pen stay. */
#include <cpgplot.h>
#include <giza.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"

#define FILE_NAME "test-cpghist-arguments.png"
#define N 5

typedef struct
{
  const char *name;
  int n;
  float min, max;
  int nbin;
} arguments_t;

static const float data[N] = { 1.f, 3.f, 3.5f, 6.f, 8.f };

/* Returns 1 if two files are the same */
static int
is_same_file (const char *one, const char *other)
{
  FILE *a = fopen (one, "rb"), *b = fopen (other, "rb");
  int c, same = a && b;

  while (same && (c = getc (a)) != EOF)
    same = c == getc (b);
  same = same && getc (b) == EOF;
  if (a)
    fclose (a);
  if (b)
    fclose (b);
  return same;
}

/* A page with a line that ends where the pen is, and a call of cpghist unless it has no arguments */
static void
draw (const char *device, const arguments_t *arguments, int flag)
{
  float x1, x2, y1, y2, x, y;
  char *messages;

  CHECK (cpgopen (device) > 0);
  cpgask (0);
  cpgenv (0.f, 10.f, 0.f, 4.f, 0, 0);
  cpgmove (2.f, 1.f);
  if (arguments)
    {
      catch_messages ();
      cpghist (arguments->n, data, arguments->min, arguments->max, arguments->nbin, flag);
      messages = caught_messages ();
      CHECK (count (messages, "PGHIST") == 1);
      CHECK (count (messages, "\n") == 1);
      free (messages);

      cpgqwin (&x1, &x2, &y1, &y2);
      CHECK (x1 == 0.f && x2 == 10.f && y1 == 0.f && y2 == 4.f);
      cpgqpos (&x, &y);
      CHECK (x > 1.999f && x < 2.001f && y > 0.999f && y < 1.001f);
    }
  cpgdraw (7.f, 3.f);
  cpgclos ();
}

int
main (void)
{
  static const arguments_t arguments[] = {
    { "no data", 0, 0.f, 10.f, 5 }, { "a negative number of data", -1, 0.f, 10.f, 5 },
    { "no range", N, 3.f, 3.f, 5 }, { "a reversed range", N, 10.f, 0.f, 5 },
    { "no bins", N, 0.f, 10.f, 0 }, { "a negative number of bins", N, 0.f, 10.f, -1 }
  };
  char *messages;
  int i, j, flag;

  for (i = 0; i < 2; i++)
    {
      giza_set_page_style (i == 0 ? GIZA_PAGE_STYLE_GIZA : GIZA_PAGE_STYLE_PGPLOT);
      draw ("test-cpghist-without.png/png", NULL, 0);
      for (j = 0; j < (int) (sizeof (arguments) / sizeof (arguments[0])); j++)
        for (flag = 0; flag <= 5; flag++)
          {
            const int before = failures;

            draw (FILE_NAME "/png", &arguments[j], flag);
            CHECK (is_same_file (FILE_NAME, "test-cpghist-without.png"));
            if (failures > before)
              fprintf (stderr, "%s's page, %s, option %d\n", i == 0 ? "Giza" : "PGPLOT",
                       arguments[j].name, flag);
          }
    }

  /* what can be drawn has no warning */
  CHECK (cpgopen (FILE_NAME "/png") > 0);
  catch_messages ();
  cpghist (N, data, 0.f, 10.f, 5, 0);
  cpghist (1, data, 0.f, 10.f, 1, 1);
  messages = caught_messages ();
  CHECK (messages && messages[0] == '\0');
  free (messages);
  cpgclos ();
  CHECK (!is_same_file (FILE_NAME, "test-cpghist-without.png"));

  return failures > 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}
