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
  return failures != 0;
}
