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

typedef struct giza_wait giza_wait_t;

/* The cursor of a window */
typedef struct {
  giza_wait_t *first;                  /* the programs that wait: those for the cursor, which the
                                          first one has, and then those for a click */
  int is_placed;                       /* it is at (x, y), and not where the pointer is */
  double x, y;                         /* units of the page */
  double pointer_x, pointer_y;         /* where the pointer is or was put, in pixels */
  int is_pointer_due;                  /* it is put there when the window is back on the screen */
  cairo_surface_t *picture;            /* that of the page with a band, or NULL */
} giza_cursor_t;

typedef struct giza_shown {
  char name[GIZA_MAX_DEVSTRING];       /* "" for a private one */
  char title[GIZA_MAX_DEVSTRING];      /* always sound UTF-8 */
  giza_screen_page_t page;
  giza_sheet_t *sheet;
  void *display;                       /* what the display has for it */
  int is_private;
  int is_changed;                      /* it has to be painted */
  int seen_width, seen_height;         /* the size in pixels to which the picture is stretched
                                          until that has been the same for some time */
  double fit_time;                     /* when the picture gets it, or 0 if it has it */
  const char *refusal;                 /* why the screen has refused its picture, or NULL */
  int nretries;                        /* how often it got the same picture again */
  double retry_time;                   /* when it gets that again, or 0 */
  int is_closed;                       /* by the user, until it is shown again. One that is not
                                          can still be hidden, as macOS does it. */
  int is_gone;                         /* it is only there for its connections */
  int nconnections;
  giza_cursor_t cursor;
  struct giza_shown *next;            /* in the order of their names */
} giza_shown_t;

/* What shows the windows. The server calls these in the main thread, but for wake. */
typedef struct {
  /* These return NULL, or the reason why there can be no window */
  const char *(*create) (giza_shown_t *window, const giza_screen_make_t *make);
  void (*destroy) (giza_shown_t *window);
  int  (*is_hidden) (const giza_shown_t *window);   /* now, closed by the user or not */
  void (*show) (giza_shown_t *window);         /* again */
  void (*fit) (giza_shown_t *window);         /* it gets the size of its page */
  int  (*can_fit) (const giza_shown_t *window);   /* not one that fills the screen */
  void (*measure) (const giza_shown_t *window, int *width, int *height);    /* pixels */
  void (*measure_units) (const giza_shown_t *window, int *width, int *height);   /* of a page */
  /* Shows a picture if the window can be seen, and sets whether it was. Returns NULL, or the
   * reason why the screen refuses it, which can be for a moment only. */
  const char *(*paint) (giza_shown_t *window, cairo_surface_t *picture, int *is_shown);
  /* Waits a moment in which the window system goes on with what it does with a window */
  void (*settle) (giza_shown_t *window);
  /* The keys and buttons that are pressed from now on are for a program. Those from before are
   * dropped, but the cursor follows the pointer to where it is. A window that waits only for a
   * click stays as it is. Another one comes to the front and gets the keyboard, until the end. */
  void (*begin_input) (giza_shown_t *window, int only_clicks);
  void (*end_input) (giza_shown_t *window);
  /* Moves the pointer, if it can. What the user did with it before does not count any more. This
   * returns nonzero if the window is still minimized, and _giza_cursor_returned is called later. */
  int  (*place) (giza_shown_t *window, double x, double y);
  /* Nobody needs the keyboard any more. The window, which can be NULL, stays in front. */
  void (*leave) (giza_shown_t *window);
  /* Does something as if the user had, and all that follows from it. The window is NULL if it is
   * the screen that does it. */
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
 * in between. While the user drags the edge of a window it does only what leaves all windows and
 * the keyboard as they are. */
int  _giza_server_work (giza_server_t *server, int is_dragged);
int  _giza_server_is_running (giza_server_t *server);

/* Milliseconds until it has to be called also if nothing happens, or -1 if it has not */
int  _giza_server_pause (const giza_server_t *server);

/* Whether there is a window that the user sees, or that a program has open */
int  _giza_server_is_used (const giza_server_t *server);

/* Without a window nothing comes from the user, and this waits for messages, but not longer
 * than some seconds */
int  _giza_server_has_windows (const giza_server_t *server);
void _giza_server_wait (giza_server_t *server, double seconds);

/* The user has closed a window. Its drawing stays until the program ends. */
void _giza_server_window_closed (giza_server_t *server, giza_shown_t *window);
void _giza_server_stop (giza_server_t *server);

#endif
