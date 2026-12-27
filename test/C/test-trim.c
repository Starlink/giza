/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test the removal of blanks from a string: those at its end go, those at its
 * start stay, and what is in memory after the string is left alone */
#include "giza-private.h"
#include "giza-drivers-private.h"

#include "check.h"

/* Trims a string that has blanks after its end */
static int
gives (const char *text, const char *expected)
{
  const size_t length = strlen (text);
  char memory[32];
  size_t i;
  int same;

  memset (memory, ' ', sizeof (memory));
  strcpy (memory, text);
  _giza_trim (memory);
  same = strcmp (memory, expected) == 0;
  for (i = length + 1; i < sizeof (memory); i++)
    same = same && memory[i] == ' ';
  if (!same)
    fprintf (stderr, "'%s' gives '%s' with '%.*s' after it\n", text, memory,
             (int) (sizeof (memory) - length - 1), memory + length + 1);
  return same;
}

int
main (void)
{
  CHECK (gives ("", ""));
  CHECK (gives ("name", "name"));
  CHECK (gives ("name  ", "name"));
  CHECK (gives ("two words \t\n", "two words"));
  CHECK (gives ("  name", "  name"));
  CHECK (gives ("  name  ", "  name"));
  CHECK (gives ("    ", ""));
  CHECK (gives ("  \303\240 ", "  \303\240"));
  return failures;
}
