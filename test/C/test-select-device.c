/* giza - a scientific plotting library built on cairo
 *
 * The color index is a setting of each device, like the line width, so what
 * is drawn on one device does not depend on the color last used on another.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>

/* The number of times an SVG file has something in one of the two spellings
 * of cairo */
static int
count_either (const char *file, const char *one, const char *other)
{
  char *svg = slurp (file);
  const int n = count (svg, one) + count (svg, other);

  CHECK (svg != NULL);
  free (svg);
  return n;
}

static int
current_index (void)
{
  int ci = -1;

  cpgqci (&ci);
  return ci;
}

int
main (void)
{
  const int first = cpgopen ("test-select-device-1.svg/SVG");
  const int second = cpgopen ("test-select-device-2.svg/SVG");

  CHECK (first > 0 && second > 0);

  cpgslct (first);
  CHECK (current_index () == 1);
  cpgsci (3);
  cpgslct (second);
  CHECK (current_index () == 1);
  cpgsci (2);
  cpgslct (first);
  CHECK (current_index () == 3);

  /* hatching is drawn in the current color */
  cpgswin (0., 1., 0., 1.);
  cpgsfs (3);
  cpgrect (0.2, 0.8, 0.2, 0.8);

  cpgclos ();
  cpgslct (second);
  CHECK (current_index () == 2);
  cpgclos ();

  /* color 3 is green, and 2 red */
  CHECK (count_either ("test-select-device-1.svg", "rgb(0%, 100%, 0%)",
                       "rgb(0%,100%,0%)") == 1);
  CHECK (count_either ("test-select-device-1.svg", "rgb(100%, 0%, 0%)",
                       "rgb(100%,0%,0%)") == 0);
  return failures;
}
