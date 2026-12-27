/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test a default for file names that is too long: it is cut, with an error */
#include <giza.h>

#include "check.h"

/* The largest number of characters that is kept */
#define MAX_PREFIX 255

static void
check_length (int length)
{
  char prefix[600], name[600];
  const int kept = length < MAX_PREFIX ? length : MAX_PREFIX;
  int size = sizeof (name);

  memset (prefix, 'x', (size_t) length);
  prefix[length] = '\0';
  CHECK (giza_open_device ("/null", prefix) > 0);
  giza_query_device ("device", name, &size);
  if ((int) strlen (name) != kept || strncmp (name, prefix, (size_t) kept) != 0)
    {
      fprintf (stderr, "%d characters: the name has %d\n", length, (int) strlen (name));
      failures++;
    }
  giza_close_device ();
}

int
main (void)
{
  char *messages;

  CHECK (freopen ("test-long-prefix.txt", "w", stderr) != NULL);
  check_length (1);
  check_length (MAX_PREFIX);
  fflush (stderr);
  CHECK (ftell (stderr) == 0);

  check_length (MAX_PREFIX + 1);
  check_length (MAX_PREFIX + 2);
  check_length (500);
  fflush (stderr);
  messages = slurp ("test-long-prefix.txt");
  CHECK (count (messages, "giza_set_prefix") == 3);
  if (failures && messages)
    puts (messages);
  free (messages);
  remove ("test-long-prefix.txt");
  return failures;
}
