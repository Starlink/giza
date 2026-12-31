/* giza - a scientific plotting library built on cairo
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
 * The devices that draw in windows of the window program: /GWM, /XSERVE, and /XWINDOW where
 * that is not Giza's own X window. These functions are for the current device. Include
 * giza-private.h first, which defines GIZA_MAX_DEVSTRING.
 */
#ifndef GIZA_DRIVER_SCREEN_PRIVATE_H
#define GIZA_DRIVER_SCREEN_PRIVATE_H

/* configure defines _GIZA_HAS_SCREEN when the window program is built */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

struct giza_screen;   /* the connection, in giza-screen-connect-private.h */

/* What Dev[id].screen points to for these devices only */
typedef struct giza_screen_device {
  struct giza_screen *connection;
  char window[GIZA_MAX_DEVSTRING];   /* its name in messages */
  int number;               /* of a /GWM device, by which gwmdriv.c names the next window */
  double background[3];     /* the colors 0 and 1 that the window was made with */
  double foreground[3];
  double paper[3];          /* what is under the current page */
  int is_new_page;          /* the window still has the page before the current one */
  char *failure;            /* the last one that was reported, or NULL */
} giza_screen_device_t;

#ifdef _GIZA_HAS_SCREEN
int  _giza_open_device_screen (double width, double height, int units);
void _giza_flush_device_screen (void);    /* sends what is new, also while it is buffered */
void _giza_flush_last_page_screen (void); /* before the device is closed */
void _giza_end_page_screen (void);        /* the next one has the device's size */
void _giza_change_page_screen (void);
int  _giza_measure_screen (int *width, int *height, double *window_width,
                           double *window_height);   /* nonzero if it cannot be asked */
void _giza_finish_device_screen (void);   /* waits before the device is closed */
void _giza_close_device_screen (void);
int  _giza_get_key_press_screen (int mode, int moveCurs, int nanc, const double *xanc,
                                 const double *yanc, double *x, double *y, char *ch);
int  _giza_wait_fd_or_click_screen (int fd);
#endif

#endif
