/* giza - a scientific plotting library built on cairo
 *
 * A giza built without X11 (configure --without-x) has no /xw device:
 * opening it fails and leaves the library usable.
 */
#include <giza.h>
#include "check.h"

int
main (void)
{
#ifndef GIZA_NO_X11
  return 77;                                   /* automake's "skipped" */
#else
  CHECK (giza_open_device ("/xw", "t") <= 0);
  CHECK (giza_open_device ("/null", "t") > 0); /* a failed open leaves giza usable */
  giza_close_device ();
  return failures;
#endif
}
