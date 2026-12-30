/* giza - a scientific plotting library built on cairo
 *
 * The arrows of PGARRO, by the list of what is drawn on the page.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-cpgarro.dir"

/* PGARRO fills the head in the style of PGSAH, and shapes after it are filled as before */
static void
check_fill_style (void)
{
  int fill;

  CHECK (cpgopen ("a.png/PNG") > 0);
  cpgsah (1, 45., 0.3);
  cpgsfs (3);
  cpgarro (0.2, 0.2, 0.8, 0.8);
  cpgqfs (&fill);
  CHECK (fill == 3);
  cpgclos ();
}

int
main (void)
{
  static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };
  int style;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      check_fill_style ();
    }
  return failures != 0;
}
