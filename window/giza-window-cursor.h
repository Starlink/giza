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
 * The cursor of each window, for the programs that wait until the user presses a key or a button
 * there. All functions are for the main thread.
 */

#ifndef GIZA_WINDOW_CURSOR_H
#define GIZA_WINDOW_CURSOR_H

#include "giza-window-connections.h"

/* A new window has its cursor in the middle of the page */
void _giza_cursor_start (giza_shown_t *window);

/* A program gets the cursor when those that have asked for it before are done. One that waits
 * for a click gets that if no program waits for the cursor. The request is the window's from then
 * on. */
void _giza_cursor_ask (giza_server_t *server, giza_connection_t *connection,
                       giza_shown_t *window, giza_cursor_request_t *request);

/* It does not wait any more, and gets an answer or, if it has ended, none */
void _giza_cursor_cancel (giza_server_t *server, giza_connection_t *connection);
void _giza_cursor_forget (giza_server_t *server, giza_connection_t *connection);

/* No program can wait in a window any more, as the user has closed it, or it is destroyed. These
 * return nonzero if one had the cursor. The last one tells nobody. */
int  _giza_cursor_close (giza_server_t *server, giza_shown_t *window);
int  _giza_cursor_destroy (giza_server_t *server, giza_shown_t *window);
void _giza_cursor_free (giza_shown_t *window);

int  _giza_cursor_count (const giza_shown_t *window);       /* the programs that wait */
int  _giza_cursor_is_wanted (const giza_shown_t *window);    /* one waits, and not for a click */
int  _giza_cursor_is_waiting (const giza_connection_t *connection);    /* this one, for either */

/* What the user does in a window, also if no program waits for that. Places are in pixels, which
 * the window system may have rounded to a multiple of some step. A step of the cursor is in units
 * of the page. */
void _giza_cursor_moved (giza_shown_t *window, double x, double y, double step);
void _giza_cursor_clicked (giza_server_t *server, giza_shown_t *window, int button, double x,
                           double y, double step);
void _giza_cursor_typed (giza_server_t *server, giza_shown_t *window, char key);
void _giza_cursor_stepped (giza_server_t *server, giza_shown_t *window, int dx, int dy);

/* A window that was minimized is on the screen again. If the pointer could not be put where a
 * program wants it, this does it. Until then no movement is one of the user: the window comes to
 * where the pointer is. */
void _giza_cursor_returned (giza_server_t *server, giza_shown_t *window);

/* Gives the picture of a page the size of its window, whose size the program or this one has
 * changed. While the user does that, it is done when the size stays the same. */
void _giza_fit_at_once (const giza_server_t *server, giza_shown_t *window);

/* What the window shows: the picture of its page, with a band over it if there is one. It is that
 * of the window, until it is changed. */
cairo_surface_t *_giza_cursor_picture (const giza_server_t *server, giza_shown_t *window);

#endif
