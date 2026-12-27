/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test the query of the user's name if the system has none, as for a program
 * that has no terminal */
#include <giza.h>
#include <unistd.h>

#include "check.h"

static int called;

/* Where symbols are looked up in the program first, as on Linux, the library
 * calls this one */
char *
getlogin (void)
{
  called = 1;
  return NULL;
}

int
main (void)
{
  char value[32] = "not set";
  int length = sizeof (value);

  CHECK (giza_open_device ("/null", "unused") > 0);
  giza_query_device ("user", value, &length);
  CHECK (strcmp (value, "not set") != 0);
  if (called)
    CHECK (value[0] == '\0');
  giza_close_device ();
  return failures;
}
