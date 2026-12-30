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
 * there.
 *
 * The cursor is where the pointer is, but after it was placed it stays there until the pointer
 * moves. Not every window system lets a program place the pointer, and those that do can say
 * later that it has moved there.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-window-cursor.h"
#include <giza.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

/* A program that waits for the cursor of a window */
struct giza_wait
{
  giza_wait_t *next;
  giza_connection_t *connection;
  giza_cursor_request_t request;
};

/* The program that has the cursor of a window, or NULL if there is none */
static const giza_wait_t *
_giza_cursor_owner (const giza_shown_t *window)
{
  const giza_wait_t *first = window->cursor.first;

  return first && !first->request.only_clicks ? first : NULL;
}

/* Whether the window shows where the cursor is */
static int
_giza_has_band (const giza_shown_t *window)
{
  const giza_wait_t *owner = _giza_cursor_owner (window);

  return owner && owner->request.shape.mode != GIZA_BAND_NONE;
}

/*************************************************************
 *
 *  Where the cursor is
 *
 *************************************************************/

/* The nearest place on the page. As in gwmdriv.c the last ones are those of its last pixels. */
static void
_giza_bound_cursor (const giza_shown_t *window, double *x, double *y)
{
  *x = _giza_set_in_range (*x, 0., window->page.width - 1.);
  *y = _giza_set_in_range (*y, 0., window->page.height - 1.);
}

void
_giza_cursor_start (giza_shown_t *window)
{
  giza_cursor_t *cursor = &window->cursor;

  cursor->is_placed = 1;
  cursor->x = window->page.width / 2.;
  cursor->y = window->page.height / 2.;
  cursor->pointer_x = cursor->pointer_y = -HUGE_VAL;
}

/**
 * Gives the picture of a page the size of its window. If there is too little memory for it the old
 * one stays and is stretched.
 */
void
_giza_fit_at_once (const giza_server_t *server, giza_shown_t *window)
{
  cairo_surface_t *picture = _giza_sheet_picture (window->sheet);
  int width, height;

  server->display->measure (window, &width, &height);
  window->fit_time = 0.;
  if (cairo_image_surface_get_width (picture) == width
      && cairo_image_surface_get_height (picture) == height)
    return;
  _giza_sheet_resize (window->sheet, width, height);
  window->is_changed = 1;
}

/* The size of a window in pixels, and how many pixels of its picture there are for one of them.
 * While the user changes the size the picture is stretched, and so is what the user points at. */
static void
_giza_measure (const giza_server_t *server, const giza_shown_t *window, int size[2],
               double scale[2])
{
  cairo_surface_t *picture = _giza_sheet_picture (window->sheet);

  server->display->measure (window, &size[0], &size[1]);
  scale[0] = (double) cairo_image_surface_get_width (picture) / size[0];
  scale[1] = (double) cairo_image_surface_get_height (picture) / size[1];
}

/* Finds the cursor on the page. It is at the nearest point if the pointer is outside. */
static void
_giza_find_cursor (const giza_server_t *server, const giza_shown_t *window, double *x, double *y)
{
  const giza_cursor_t *cursor = &window->cursor;
  double scale[2];
  int size[2];

  *x = cursor->x;
  *y = cursor->y;
  if (!cursor->is_placed)
    {
      _giza_measure (server, window, size, scale);
      *x = cursor->pointer_x * scale[0];
      *y = cursor->pointer_y * scale[1];
      _giza_sheet_to_page (window->sheet, x, y);
    }
  _giza_bound_cursor (window, x, y);
}

/* Puts the cursor at a place on the page, and the pointer too if that is possible. The pointer
 * stays there, so the picture has to have the size that it keeps, and not to be stretched. */
static void
_giza_place_cursor (const giza_server_t *server, giza_shown_t *window, double x, double y)
{
  giza_cursor_t *cursor = &window->cursor;
  double scale[2];
  int size[2];

  _giza_fit_at_once (server, window);
  _giza_bound_cursor (window, &x, &y);
  cursor->is_placed = 1;
  cursor->x = x;
  cursor->y = y;
  window->is_changed |= _giza_has_band (window);

  _giza_measure (server, window, size, scale);
  _giza_sheet_to_picture (window->sheet, &x, &y);
  /* in a small window the last pixel of the page can end up outside */
  cursor->pointer_x = MIN (x / scale[0], size[0] - 1.);
  cursor->pointer_y = MIN (y / scale[1], size[1] - 1.);
  cursor->is_pointer_due = server->display->place (window, cursor->pointer_x, cursor->pointer_y);
}

/*************************************************************
 *
 *  Programs that wait
 *
 *************************************************************/

int
_giza_cursor_count (const giza_shown_t *window)
{
  const giza_wait_t *wait;
  int n = 0;

  for (wait = window->cursor.first; wait; wait = wait->next)
    n++;
  return n;
}

static void
_giza_give_key (giza_server_t *server, giza_connection_t *connection, double x, double y, int key)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_screen_key_t answer;

  answer.x = x;
  answer.y = y;
  answer.key = key;
  _giza_put_screen_key (&contents, &answer);
  _giza_answer (server, connection, GIZA_MESSAGE_KEY, &contents, 0);
  free (contents.data);
}

static void
_giza_free_wait (giza_wait_t *wait)
{
  _giza_free_cursor_request (&wait->request);
  free (wait);
}

/* The first of the programs that wait gets what the user does from now on, but not while this one
 * ends */
static void
_giza_begin_wait (giza_server_t *server, giza_shown_t *window)
{
  const giza_cursor_request_t *request = &window->cursor.first->request;
  int is_ending;

  pthread_mutex_lock (&server->mutex);
  is_ending = server->is_ending;
  pthread_mutex_unlock (&server->mutex);
  if (is_ending)
    return;

  server->display->begin_input (window, request->only_clicks);
  if (!request->only_clicks && request->has_position)
    _giza_place_cursor (server, window, request->x, request->y);
  window->is_changed |= _giza_has_band (window);
}

/* Ends one wait. If the program had the cursor, its band goes, and the next one gets it. */
static void
_giza_end_wait (giza_server_t *server, giza_shown_t *window, giza_wait_t **place)
{
  giza_wait_t *wait = *place;
  const int is_first = wait == window->cursor.first;
  const int is_owner = wait == _giza_cursor_owner (window);

  window->is_changed |= is_owner && _giza_has_band (window);
  *place = wait->next;
  _giza_free_wait (wait);
  if (is_owner)
    server->display->end_input (window);
  if (is_first && window->cursor.first)
    _giza_begin_wait (server, window);
}

/* Where the wait of a connection is in the list of its window, or NULL if it does not wait */
static giza_wait_t **
_giza_find_wait (const giza_connection_t *connection)
{
  giza_wait_t **place = connection->window ? &connection->window->cursor.first : NULL;

  while (place && *place && (*place)->connection != connection)
    place = &(*place)->next;
  return place && *place ? place : NULL;
}

int
_giza_cursor_is_waiting (const giza_connection_t *connection)
{
  return _giza_find_wait (connection) != NULL;
}

void
_giza_cursor_ask (giza_server_t *server, giza_connection_t *connection, giza_shown_t *window,
                  giza_cursor_request_t *request)
{
  giza_wait_t **place = &window->cursor.first, *wait;

  /* nobody can click in a window that is closed */
  if (request->only_clicks && server->display->is_hidden (window))
    {
      _giza_give_key (server, connection, 0., 0., 0);
      _giza_free_cursor_request (request);
      return;
    }
  wait = calloc (1, sizeof (*wait));
  if (!wait || _giza_find_wait (connection))
    {
      connection->is_refused = 1;
      _giza_refuse (server, connection, 1, wait ? "The program waits for the cursor already"
                    : "The window program has not enough memory");
      _giza_free_cursor_request (request);
      free (wait);
      return;
    }
  wait->connection = connection;
  wait->request = *request;
  connection->had_cursor |= !request->only_clicks;

  /* those that wait for a click keep nobody from the cursor */
  while (*place && (request->only_clicks || !(*place)->request.only_clicks))
    place = &(*place)->next;
  wait->next = *place;
  *place = wait;
  if (wait == window->cursor.first)
    _giza_begin_wait (server, window);
}

void
_giza_cursor_cancel (giza_server_t *server, giza_connection_t *connection)
{
  giza_wait_t **place = _giza_find_wait (connection);

  if (!place)
    return;
  _giza_give_key (server, connection, 0., 0., 0);
  _giza_end_wait (server, connection->window, place);
}

void
_giza_cursor_forget (giza_server_t *server, giza_connection_t *connection)
{
  giza_wait_t **place = _giza_find_wait (connection);

  if (place)
    _giza_end_wait (server, connection->window, place);
}

/* Ends all waits, whose programs have been told. Returns whether one had the cursor. */
static int
_giza_end_all_waits (const giza_server_t *server, giza_shown_t *window)
{
  const int had_owner = _giza_cursor_owner (window) != NULL;

  window->is_changed |= _giza_has_band (window);
  window->cursor.is_pointer_due = 0;
  _giza_cursor_free (window);
  if (had_owner)
    server->display->end_input (window);
  return had_owner;
}

int
_giza_cursor_close (giza_server_t *server, giza_shown_t *window)
{
  const giza_wait_t *wait;

  for (wait = window->cursor.first; wait; wait = wait->next)
    _giza_give_key (server, wait->connection, 0., 0., 0);
  return _giza_end_all_waits (server, window);
}

int
_giza_cursor_destroy (giza_server_t *server, giza_shown_t *window)
{
  const giza_wait_t *wait;

  for (wait = window->cursor.first; wait; wait = wait->next)
    {
      wait->connection->is_refused = 1;
      _giza_refuse (server, wait->connection, 1, "The window %s was destroyed", window->name);
    }
  return _giza_end_all_waits (server, window);
}

void
_giza_cursor_free (giza_shown_t *window)
{
  giza_wait_t *wait;

  while ((wait = window->cursor.first))
    {
      window->cursor.first = wait->next;
      _giza_free_wait (wait);
    }
  if (window->cursor.picture)
    cairo_surface_destroy (window->cursor.picture);
  window->cursor.picture = NULL;
}

/*************************************************************
 *
 *  What the user does
 *
 *************************************************************/

/**
 * The pointer is at a place in a window, in pixels. The window system may have rounded that to a
 * multiple of some step.
 */
void
_giza_cursor_moved (giza_shown_t *window, double x, double y, double step)
{
  giza_cursor_t *cursor = &window->cursor;

  if (cursor->is_pointer_due)
    return;
  if (cursor->is_placed && fabs (x - cursor->pointer_x) < step
      && fabs (y - cursor->pointer_y) < step)
    return;

  cursor->is_placed = 0;
  cursor->pointer_x = x;
  cursor->pointer_y = y;
  window->is_changed |= _giza_has_band (window);
}

/**
 * A window is back on the screen. A program that waits for its cursor may have asked for a place
 * while it was still minimized.
 */
void
_giza_cursor_returned (giza_server_t *server, giza_shown_t *window)
{
  giza_cursor_t *cursor = &window->cursor;
  const int is_due = cursor->is_pointer_due;

  cursor->is_pointer_due = 0;
  if (is_due && _giza_cursor_owner (window))
    _giza_place_cursor (server, window, cursor->x, cursor->y);
}

/* Tells the first program that waits what the user has done */
static void
_giza_finish (giza_server_t *server, giza_shown_t *window, int key)
{
  double x, y;

  _giza_find_cursor (server, window, &x, &y);
  _giza_give_key (server, window->cursor.first->connection, x, y, key);
  _giza_end_wait (server, window, &window->cursor.first);
}

/**
 * The user has pressed a button at a place in a window
 */
void
_giza_cursor_clicked (giza_server_t *server, giza_shown_t *window, int button, double x, double y,
                      double step)
{
  static const char keys[] = { GIZA_LEFT_CLICK, GIZA_MIDDLE_CLICK, GIZA_RIGHT_CLICK };

  /* unlike a movement this is always the user, who sees the window then */
  window->cursor.is_pointer_due = 0;
  _giza_cursor_moved (window, x, y, step);
  if (window->cursor.first && button >= 1 && button <= (int) sizeof (keys))
    _giza_finish (server, window, keys[button - 1]);
}

/**
 * The user has pressed a key that stands for a character of one byte
 */
void
_giza_cursor_typed (giza_server_t *server, giza_shown_t *window, char key)
{
  if (_giza_cursor_owner (window) && key != '\0')
    _giza_finish (server, window, (unsigned char) key);
}

/**
 * The user has pressed a key that moves the cursor by some units of the page. As in gwmdriv.c it
 * stays where it is if it would leave the page.
 */
void
_giza_cursor_stepped (giza_server_t *server, giza_shown_t *window, int dx, int dy)
{
  double x, y;

  if (!_giza_cursor_owner (window))
    return;
  _giza_find_cursor (server, window, &x, &y);
  x += dx;
  y += dy;
  if (x >= 0. && x < window->page.width && y >= 0. && y < window->page.height)
    _giza_place_cursor (server, window, x, y);
}

/**
 * Whether a program waits for the cursor, which is not so if it waits only for a click
 */
int
_giza_cursor_is_wanted (const giza_shown_t *window)
{
  return _giza_cursor_owner (window) != NULL;
}

/*************************************************************
 *
 *  The band
 *
 *************************************************************/

/* A picture of the same size, which is the old one if that has it, or NULL without memory */
static cairo_surface_t *
_giza_similar_picture (cairo_surface_t *old, cairo_surface_t *picture)
{
  const int width = cairo_image_surface_get_width (picture);
  const int height = cairo_image_surface_get_height (picture);

  if (old && cairo_image_surface_get_width (old) == width
      && cairo_image_surface_get_height (old) == height)
    return old;
  if (old)
    cairo_surface_destroy (old);
  old = cairo_image_surface_create (cairo_image_surface_get_format (picture), width, height);
  if (cairo_surface_status (old) == CAIRO_STATUS_SUCCESS)
    return old;
  cairo_surface_destroy (old);
  return NULL;
}

cairo_surface_t *
_giza_cursor_picture (const giza_server_t *server, giza_shown_t *window)
{
  const giza_wait_t *owner = _giza_cursor_owner (window);
  cairo_surface_t *picture = _giza_sheet_picture (window->sheet), *copy = window->cursor.picture;
  giza_band_shape_t shape;
  cairo_t *context;
  double x, y;

  if (!_giza_has_band (window))
    {
      if (copy)
        cairo_surface_destroy (copy);
      window->cursor.picture = NULL;
      return picture;
    }

  copy = window->cursor.picture = _giza_similar_picture (copy, picture);
  if (!copy)
    return picture;
  context = cairo_create (copy);
  cairo_set_operator (context, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_surface (context, picture, 0., 0.);
  cairo_paint (context);
  cairo_destroy (context);

  shape = owner->request.shape;
  shape.width = window->page.width;
  shape.height = window->page.height;
  _giza_find_cursor (server, window, &x, &y);
  context = _giza_sheet_context (window->sheet, copy);
  _giza_draw_band (context, &shape, x, y);
  cairo_destroy (context);
  return copy;
}
