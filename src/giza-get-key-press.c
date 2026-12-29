/* giza - a scientific plotting library built on cairo
 *
 * Copyright (c) 2010      James Wetter and Daniel Price
 * Copyright (c) 2010-2012 Daniel Price
 *
 * This library is free software; and you are welcome to redistribute
 * it under the terms of the GNU Lesser General Public License
 * (LGPL, see COPYING.LESSER file for details) and the provision that
 * this notice remains intact. If you modify this file, please
 * note section 2 of the LGPLv3 states that:
 *
 *  a) The work must carry prominent notices stating that you modified
 *  it, and giving a relevant date.
 *
 * This software is distributed "AS IS", with ABSOLUTELY NO WARRANTY.
 * See the LGPL for specific language governing rights and limitations.
 *
 * The Original code is the giza plotting library.
 *
 * Contributor(s):
 *      James Wetter <wetter.j@gmail.com>
 *      Daniel Price <daniel.price@monash.edu> (main contact)
 */

#include "giza-private.h"
#include "giza-drivers-private.h"
#include "giza-io-private.h"
#include "giza-driver-screen-private.h"
#include "giza-driver-xw-private.h"
#include <string.h>
#include <giza.h>

/**
 * Interactive: giza_get_key_press
 *
 * Synopsis: Returns the cursor position and key press after a key press.
 *
 * Input:
 *  -x  :- Gets set to the x world coord of the cursor.
 *  -y  :- Gets set to the y world coord of the cursor.
 *  -ch :- Gets set to the character pressed.
 *
 * Return value:
 *  -0 :- If the call was successful
 *  -1 :- If the device has no cursor, or the user has closed the window
 */
int
giza_get_key_press (double *x, double *y, char *ch)
{
  if (!_giza_check_device_ready ("giza_get_key_press"))
    return 1;

  double xanc[1], yanc[1];
  xanc[0] = 0.;
  yanc[0] = 0.;
  return _giza_get_key_press (0, 0, 1, xanc, yanc, x, y, ch);
}

/**
 * Interactive giza_get_key_press_float
 *
 * Synopsis: Same functionality as giza_get_key_press, but uses floats.
 *
 * See Also: giza_get_key_press
 */
int
giza_get_key_press_float (float *x, float *y,char *ch)
{
  int failed;
  double dx;
  double dy;

  double xanc[1], yanc[1];
  xanc[0] = 0.;
  yanc[0] = 0.;
  failed = _giza_get_key_press (0, 0, 1, xanc, yanc, &dx, &dy, ch);
  if (failed)
    return failed;
  *x = (float) dx;
  *y = (float) dy;

  return 0;
}

/**
 * What PGCURS does. It returns 1, or 0 and a character of 0 if there is no cursor, and then the
 * position stays. In a window of the window program the cursor starts at the position.
 */
int
_giza_read_pgplot_cursor (float *x, float *y, char *ch)
{
  int failed;

  if (Dev[id].deviceOpen && Dev[id].screen)
    return _giza_read_pgplot_band (GIZA_BAND_NONE, 1, 0.f, 0.f, x, y, ch);

  failed = giza_get_key_press_float (x, y, ch);
  if (failed)
    *ch = '\0';
  return !failed;
}

/**
 * What PGBAND does, with the same results
 */
int
_giza_read_pgplot_band (int mode, int posn, float xref, float yref, float *x, float *y, char *ch)
{
  const int failed = giza_band_float (mode, posn, xref, yref, x, y, ch);

  if (failed)
    *ch = '\0';
  return !failed;
}

/**
 * Interactive: giza_wait_fd_or_click
 *
 * Synopsis: Blocks until the file descriptor fd is readable, a mouse
 * button is clicked in the current interactive window or the window's
 * close button is pressed, redrawing the window as needed while it
 * waits. Lets a terminal prompt also watch the plot window. Key presses
 * and scrolling in the window are ignored.
 *
 * Input:
 *  -fd :- file descriptor to watch, e.g. 0 for standard input
 *
 * Return:
 *  -1  :- a left, middle or right click in the window
 *  -0  :- fd is readable, or the device has no window to watch
 *  --1 :- the window's close button was pressed
 */
int
giza_wait_fd_or_click (int fd)
{
  if (!_giza_check_device_ready ("giza_wait_fd_or_click"))
    return 0;

#ifdef _GIZA_HAS_XW
  if (Dev[id].type == GIZA_DEVICE_XW)
    return _giza_wait_fd_or_click_xw (fd);
#endif
#ifdef _GIZA_HAS_SCREEN
  if (Dev[id].type == GIZA_DEVICE_SCREEN)
    return _giza_wait_fd_or_click_screen (fd);
#endif
  return 0;
}
