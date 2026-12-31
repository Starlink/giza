/* giza - a scientific plotting library built on cairo
 *
 * What PGQID and PGQINF say about the current device and about the system.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-cpgqinf.dir"

/* No device is current after the current one has been closed, also if others are open */
static void
check_identifier (void)
{
  int first, second, current;

  cpgqid (&current);
  CHECK (current == 0);
  first = cpgopen ("/null");
  second = cpgopen ("/null");
  CHECK (first > 0 && second > 0);
  cpgqid (&current);
  CHECK (current == second);
  cpgclos ();
  cpgqid (&current);
  CHECK (current == 0);
  cpgslct (first);
  cpgqid (&current);
  CHECK (current == first);
  cpgend ();
  cpgqid (&current);
  CHECK (current == 0);
}

/* Whether PGQINF returns a text, and its length */
static int
is_text (const char *item, const char *text)
{
  char value[80];
  int length = sizeof (value);

  cpgqinf (item, value, &length);
  if (strcmp (value, text) == 0 && length == (int) strlen (text))
    return 1;
  fprintf (stderr, "%s: '%s' of length %d and not '%s'\n", item, value, length, text);
  return 0;
}

/* The answer is a question mark if the item is not known, or if it is one of a device and
 * none is open. An item can be in lower case. */
static void
check_unknown (void)
{
  static const char *const of_device[] = {
    "DEVICE", "FILE", "TYPE", "DEV/TYPE", "HARDCOPY", "TERMINAL", "CURSOR", "SCROLL",
    "PAGE PIXELS", "WINDOW SIZE"
  };
  int i;

  for (i = 0; i < (int) (sizeof (of_device) / sizeof (of_device[0])); i++)
    CHECK (is_text (of_device[i], "?"));
  CHECK (is_text ("no item", "?"));
  CHECK (is_text ("STATE", "CLOSED"));

  CHECK (cpgopen ("a.png/PNG") > 0);
  CHECK (is_text ("no item", "?"));
  CHECK (is_text ("STATE", "OPEN") && is_text ("State", "OPEN"));
  CHECK (is_text ("FILE", "a.png") && is_text ("Dev/Type", "a.png/PNG"));
  CHECK (is_text ("HARDCOPY", "YES") && is_text ("CURSOR", "NO"));
  CHECK (is_text ("TERMINAL", "NO") && is_text ("SCROLL", "NO"));
  /* only a window has these */
  CHECK (is_text ("PAGE PIXELS", "?") && is_text ("Window Size", "?"));
  cpgclos ();
  CHECK (is_text ("TYPE", "?"));
}

/* The time is in the form 17-Feb-1986 10:04 */
static void
check_time (void)
{
  char value[80], month[4];
  int length = sizeof (value), day, year, hour, minute;

  cpgqinf ("NOW", value, &length);
  CHECK (length == 17 && value[2] == '-' && value[6] == '-' && value[11] == ' ');
  CHECK (sscanf (value, "%2d-%3[A-Za-z]-%4d %2d:%2d", &day, month, &year, &hour, &minute) == 5);
  CHECK (strstr ("Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec", month) != NULL);
  CHECK (day > 0 && year > 2000);

  /* only what the caller has room for */
  length = 7;
  cpgqinf ("NOW", value, &length);
  CHECK (length == 6 && value[2] == '-' && value[6] == '\0');
}

int
main (void)
{
  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  check_identifier ();
  check_unknown ();
  check_time ();
  return failures != 0;
}
