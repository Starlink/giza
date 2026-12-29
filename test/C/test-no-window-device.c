/* giza - a scientific plotting library built on cairo
 *
 * A giza built without X11 (configure --without-x) and without the window
 * program has no /xw device: opening it fails and leaves the library usable.
 */
#include <giza.h>
#include "check.h"
#include "giza-private.h"
#include "giza-driver-screen-private.h"

int
main (void)
{
#if !defined (GIZA_NO_X11) || defined (_GIZA_HAS_SCREEN)
  return 77;                                   /* automake's "skipped" */
#else
  CHECK (giza_open_device ("/xw", "t") <= 0);
  CHECK (giza_open_device ("/null", "t") > 0); /* a failed open leaves giza usable */
  giza_close_device ();
  return failures;
#endif
}
