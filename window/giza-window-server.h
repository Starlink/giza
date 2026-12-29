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
 * The windows of the window program, and the connections of the programs that draw in them.
 *
 * All functions are for the main thread, which is the only one that has to do with windows.
 * Another one waits for connections, reads whole messages, and hands them over in their order.
 * It ends when the last window has been closed for some time and nobody is connected, or when
 * a message says so.
 */

#ifndef GIZA_WINDOW_SERVER_H
#define GIZA_WINDOW_SERVER_H

#include "giza-screen-protocol-private.h"
#include "giza-window-sheet.h"

typedef struct giza_shown {
  char name[GIZA_MAX_DEVSTRING];       /* "" for a private one */
  char title[GIZA_MAX_DEVSTRING];      /* always sound UTF-8 */
  giza_screen_page_t page;
  giza_sheet_t *sheet;
  void *display;                       /* what the display has for it */
  int is_private;
  int is_changed;                      /* it has to be painted */
  int is_gone;                         /* it is only there for its connections */
  int nconnections;
  struct giza_shown *next;            /* in the order of their names */
} giza_shown_t;

/* What shows the windows. The server calls these in the main thread, but for wake. */
typedef struct {
  /* These return NULL, or the reason why there can be no window */
  const char *(*create) (giza_shown_t *window, const giza_screen_make_t *make);
  void (*destroy) (giza_shown_t *window);
  int  (*is_hidden) (const giza_shown_t *window);   /* as the user has closed it */
  void (*show) (giza_shown_t *window);         /* again */
  void (*fit) (giza_shown_t *window);         /* it gets the size of its page */
  void (*measure) (const giza_shown_t *window, int *width, int *height);    /* pixels */
  void (*paint) (giza_shown_t *window);       /* the picture of its sheet, if it can be seen */
  /* Does something as if the user had, and all that follows from it */
  void (*act) (giza_shown_t *window, const giza_screen_event_t *event);
  /* Ends the wait for the user in the main thread. Returns nonzero if it cannot. */
  int  (*wake) (void);
} giza_display_t;

typedef struct giza_server giza_server_t;

/* Takes the place of the window program, and returns NULL with the reason if there can be no
 * other one. Nobody gets an answer before it is open. */
giza_server_t *_giza_server_create (const giza_display_t *display, char *reason, size_t size);
void _giza_server_open (giza_server_t *server);
void _giza_server_destroy (giza_server_t *server);   /* also the windows; can be NULL */

/* Does what the messages say that have come, and paints what is changed. Returns nonzero if
 * there is more to do, and it has to be called again without a wait for the user, who has a turn
 * in between. */
int  _giza_server_work (giza_server_t *server);
int  _giza_server_is_running (giza_server_t *server);

/* Without a window nothing comes from the user, and this waits for messages, but not longer
 * than some seconds */
int  _giza_server_has_windows (const giza_server_t *server);
void _giza_server_wait (giza_server_t *server, double seconds);

/* The user has closed a window. Its drawing stays until the program ends. */
void _giza_server_window_closed (giza_server_t *server);
void _giza_server_stop (giza_server_t *server);

#endif
