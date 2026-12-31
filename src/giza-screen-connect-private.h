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
 * Finding the program that shows a window, starting it, and drawing in the window.
 *
 * A function that fails returns nonzero, or NULL, and _giza_screen_error then has the reason
 * as a sentence. Nothing is printed.
 */
#ifndef GIZA_SCREEN_CONNECT_PRIVATE_H
#define GIZA_SCREEN_CONNECT_PRIVATE_H

#include "giza-screen-protocol-private.h"

/* A window that this program draws in. Its connection is closed if this program ends. */
typedef struct giza_screen giza_screen_t;

giza_screen_t *_giza_screen_open (const giza_screen_request_t *request,
                                  giza_screen_page_t *page);      /* NULL if it fails */
int  _giza_screen_send (giza_screen_t *screen, const giza_drawing_t *steps,
                        double width, double height);             /* inches */
#define GIZA_SCREEN_TOO_MUCH 2      /* not sent, as it could take too much to draw them */
int  _giza_screen_change_page (giza_screen_t *screen, int width, int height);
int  _giza_screen_measure (giza_screen_t *screen, int width, int height,
                           giza_screen_size_t *size);             /* changes nothing */
/* These wait for the user. They return GIZA_SCREEN_CLOSED if the user has closed the window. */
int  _giza_screen_cursor (giza_screen_t *screen, const giza_cursor_request_t *request,
                          double *x, double *y, char *ch);
int  _giza_screen_click (giza_screen_t *screen, int fd, char *ch);    /* or for fd: 0 in ch */
#define GIZA_SCREEN_CLOSED 3        /* there is no reason to be reported */
void _giza_screen_end_wait (giza_screen_t *screen);   /* before the last steps, if there is one */
int  _giza_screen_finish (giza_screen_t *screen);     /* waits until all is painted */
void _giza_screen_free (giza_screen_t *screen);       /* does not wait */
const char *_giza_screen_error (void);
int  _giza_screen_directory (char *path, size_t size);   /* creates it, for its user only */

/* What the window program and the tests use too */

/* The socket for a window that has a program of its own, or with NULL that of the window
 * program for this display. Other files of the window program have its name and one of these. */
int  _giza_screen_socket (const char *window, char *path, size_t size);

/* The bytes of the name of an X display that tell it from others: "host:0.0" is "host:0" */
size_t _giza_display_length (const char *display);

#define GIZA_SCREEN_START ".start"    /* locked by a program that starts the window program */
#define GIZA_SCREEN_RUN ".run"        /* locked by the window program until it ends */

/* The most that a path of a socket can have on every system, with its zero byte */
#define GIZA_MAX_SOCKET_PATH 104

/* Locks a file, which is created, and returns its descriptor. The lock goes when that is
 * closed. It is -1 if another program has had the lock for so many seconds, with an errno of
 * EAGAIN, or if the file cannot be locked. */
int  _giza_screen_lock (const char *socket_path, const char *name, double seconds);

/* How _giza_screen_connect looks for a window program. giza-screen-connect.c has a value of its own
 * besides these: IS_FAR is 4. */
#define GIZA_SCREEN_MAY_START 1       /* starts it if it does not run */
#define GIZA_SCREEN_ANY_VERSION 2     /* one of another version will do: to stop it */

/* A connection to the program that shows the window of a name, or for NULL to the window
 * program, after HELLO. The result is a socket, or -1 if that fails, or without
 * GIZA_SCREEN_MAY_START, GIZA_SCREEN_NOBODY if there is no such program. If GIZA_WINDOW_SOCKET is
 * set it is the window program that this socket leads to, or -1. */
#define GIZA_SCREEN_NOBODY -2
int  _giza_screen_connect (const char *window, int how);

/* Sends a message and waits for an answer, which has to have one type. The contents and the
 * answer can be NULL. */
int  _giza_screen_ask (int fd, giza_message_type_t type, const giza_bytes_t *contents,
                       giza_message_type_t wanted, giza_message_t *answer);

/* The window program is started with this argument. It then has one descriptor beyond the
 * standard ones, a pipe on which it says one of these bytes, and closes it. After the second
 * one comes the reason why it cannot start, and after the third errno, from before it ran. */
#define GIZA_SCREEN_SERVE "serve"
#define GIZA_SCREEN_PIPE 3
#define GIZA_SCREEN_IS_READY 'R'
#define GIZA_SCREEN_IS_REFUSED 'F'
#define GIZA_SCREEN_IS_MISSING 'E'

#endif
