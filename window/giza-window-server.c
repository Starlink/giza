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
 * The windows of the window program, and what the programs that draw in them want
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-window-connections.h"
#include "giza-window-cursor.h"
#include "giza-window-defaults.h"
#include "giza-pgplot-text-private.h"
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Seconds without a window that is shown and without a connection until the program ends */
#define IDLE_SECONDS 3600.

/* The same in a session of ssh, which does not end before all programs that use its display */
#define REMOTE_IDLE_SECONDS 60.

/* Megabytes that the steps of a window can take */
#define MOST_MEGABYTES 500.

/* Seconds that a window has the same size until its picture is painted again at that size. While
 * the user changes it the picture is stretched, as painting many steps can take longer than the
 * time to the next size. */
#define STEADY_SECONDS 0.1

/* A screen can refuse the picture of a window for a moment, as while it or the window changes. The
 * window tries it again after some seconds, but not without end if nothing changes. If the screen
 * refuses it for the longer time, the program that draws is told. */
#define RETRY_SECONDS 0.1
#define MOST_RETRIES 20
#define REFUSED_SECONDS 2.

/* Seconds that another window program has to end, after it has given up its socket */
#define LOCK_SECONDS 5.

/* A program that does not buffer sends a message for every line. All that come one after the other
 * are drawn before the windows are painted, but the user does not wait for longer than the first
 * time. After the second time without a message the program has stopped to draw. */
#define WORK_SECONDS 0.04
#define NEXT_SECONDS 0.001

/* Ends a connection with the reason why. What else comes from it does not count. */
#define END_WITH(server, connection, ...)                               \
  do                                                                    \
    {                                                                   \
      (connection)->is_refused = 1;                                     \
      _giza_refuse (server, connection, 1, __VA_ARGS__);                \
    }                                                                   \
  while (0)

/*************************************************************
 *
 *  Windows
 *
 *************************************************************/

/* Counts the windows that keep this program from ending */
static void
_giza_count_shown (giza_server_t *server)
{
  const giza_shown_t *window;
  int n = 0;

  for (window = server->windows; window; window = window->next)
    n += !window->is_closed;
  pthread_mutex_lock (&server->mutex);
  server->nshown = n;
  pthread_mutex_unlock (&server->mutex);
  _giza_ring (server);
}

static giza_shown_t *
_giza_find_window (const giza_server_t *server, const char *name)
{
  giza_shown_t *window = server->windows;

  while (window && (window->is_private || strcmp (window->name, name) != 0))
    window = window->next;
  return window;
}

/* Whether a window can have a name: one that can be written on a line */
static int
_giza_is_sound_name (const char *name)
{
  const unsigned char *next;

  for (next = (const unsigned char *) name; *next; next++)
    if (*next < ' ' || *next == 0x7f)
      return 0;
  return name[0] != '\0';
}

/* The title of a window, without what the window system could not show. The arrays have the
 * same size. */
static void
_giza_set_title (char *title, const char *text)
{
  while (*text)
    {
      const int size = (unsigned char) *text < ' ' ? 0 : _giza_utf8_size (text);

      if (size > 0)
        memcpy (title, text, (size_t) size);
      else
        *title = '?';
      title += MAX (size, 1);
      text += MAX (size, 1);
    }
  *title = '\0';
}

static void
_giza_free_window (giza_shown_t *window)
{
  _giza_cursor_free (window);
  _giza_sheet_destroy (window->sheet);
  free (window);
}

/* Shows a window again that the user has closed, or that is hidden */
static void
_giza_show_window (giza_server_t *server, giza_shown_t *window)
{
  if (!window->is_closed && !server->display->is_hidden (window))
    return;
  window->is_closed = 0;
  window->is_changed = 1;
  server->display->show (window);
  _giza_fit_at_once (server, window);
  _giza_count_shown (server);
}

/* A program does not need the cursor of a window any more, which can be NULL if there is none
 * that the user sees. The keyboard goes back, unless another program waits. */
static void
_giza_leave_cursor (const giza_server_t *server, giza_shown_t *window)
{
  const giza_shown_t *other = server->windows;

  while (other && !_giza_cursor_is_wanted (other))
    other = other->next;
  if (!other)
    server->display->leave (window);
}

/* Creates a window, or returns NULL and the reason */
static giza_shown_t *
_giza_create_window (giza_server_t *server, const giza_screen_make_t *make, const char **reason)
{
  const giza_screen_request_t *request = &make->window;
  giza_shown_t *window = calloc (1, sizeof (*window)), **place = &server->windows;

  *reason = "There is not enough memory";
  if (!window)
    return NULL;
  window->sheet = _giza_sheet_create (request->width, request->height, request->units_per_inch,
                                      request->background);
  if (!window->sheet)
    {
      free (window);
      return NULL;
    }
  _giza_sheet_limit (window->sheet, server->most_bytes);
  window->is_private = request->is_private;
  strcpy (window->name, request->is_private ? "" : request->name);
  _giza_set_title (window->title, request->title[0] ? request->title
                   : window->name[0] ? window->name : "giza");
  window->page.width = request->width;
  window->page.height = request->height;
  window->page.units_per_inch = request->units_per_inch;
  memcpy (window->page.background, request->background, sizeof (window->page.background));
  memcpy (window->page.foreground, request->foreground, sizeof (window->page.foreground));
  window->is_changed = 1;
  _giza_cursor_start (window);

  *reason = server->display->create (window, make);
  if (*reason)
    {
      _giza_free_window (window);
      return NULL;
    }
  _giza_fit_at_once (server, window);
  while (*place && strcmp ((*place)->name, window->name) < 0)
    place = &(*place)->next;
  window->next = *place;
  *place = window;
  _giza_count_shown (server);
  return window;
}

/* Takes a window away. Its connections still have it, to learn that it is gone. */
static void
_giza_destroy_window (giza_server_t *server, giza_shown_t *window)
{
  giza_shown_t **place = &server->windows;
  const int had_cursor = _giza_cursor_destroy (server, window);

  while (*place != window)
    place = &(*place)->next;
  *place = window->next;
  server->display->destroy (window);
  window->is_gone = 1;
  if (window->nconnections == 0)
    _giza_free_window (window);
  _giza_count_shown (server);
  if (had_cursor)
    _giza_leave_cursor (server, NULL);
}

/* Gives the picture of a page the size of its window, unless that has changed just before */
static void
_giza_fit_picture (const giza_server_t *server, giza_shown_t *window)
{
  cairo_surface_t *picture = _giza_sheet_picture (window->sheet);
  const double now = _giza_seconds ();
  int width, height;

  server->display->measure (window, &width, &height);
  if (cairo_image_surface_get_width (picture) == width
      && cairo_image_surface_get_height (picture) == height)
    {
      window->fit_time = 0.;
      return;
    }
  if (window->fit_time == 0. || window->seen_width != width || window->seen_height != height)
    {
      window->seen_width = width;
      window->seen_height = height;
      window->fit_time = now + STEADY_SECONDS;
    }
  if (now >= window->fit_time)
    _giza_fit_at_once (server, window);
}

/* Whether the screen gets a picture again that it has refused */
static int
_giza_is_retry_due (const giza_shown_t *window)
{
  return window->retry_time > 0. && _giza_seconds () >= window->retry_time;
}

/* Paints a window if it is changed, and returns what it shows */
static cairo_surface_t *
_giza_paint_window (giza_server_t *server, giza_shown_t *window)
{
  cairo_surface_t *picture;
  int is_shown = 0;

  if (!window->is_changed && !_giza_is_retry_due (window))
    return window->cursor.picture ? window->cursor.picture : _giza_sheet_picture (window->sheet);
  window->nretries = window->is_changed ? 0 : window->nretries + 1;
  _giza_fit_picture (server, window);
  window->is_changed = 0;
  picture = _giza_cursor_picture (server, window);
  window->refusal = server->display->paint (window, picture, &is_shown);
  window->retry_time = window->refusal && window->nretries < MOST_RETRIES
    ? _giza_seconds () + RETRY_SECONDS : 0.;
  server->has_shown |= is_shown;
  return picture;
}

/* Paints a window. Returns NULL, or the reason if the screen goes on to refuse the picture. A
 * window that the user drags changes all the time, so that this says nothing about the screen. */
static const char *
_giza_show_picture (giza_server_t *server, giza_shown_t *window)
{
  const double until = _giza_seconds () + REFUSED_SECONDS;

  window->is_changed |= window->refusal != NULL;
  _giza_paint_window (server, window);
  while (window->refusal && !server->is_dragged)
    {
      if (_giza_seconds () >= until)
        return window->refusal;
      server->display->settle (window);
      window->is_changed = 1;
      _giza_paint_window (server, window);
    }
  return NULL;
}

/*************************************************************
 *
 *  What messages say
 *
 *************************************************************/

/* Whether the contents of a message were what they should be, and nothing more */
static int
_giza_is_read (const giza_reader_t *reader)
{
  return !reader->error && reader->left == 0;
}

/* The window that a connection draws in. If it has none any more, or never had one, that ends
 * the connection, and NULL is returned. */
static giza_shown_t *
_giza_window_of (giza_server_t *server, giza_connection_t *connection)
{
  giza_shown_t *window = connection->window;

  if (!window)
    END_WITH (server, connection, "The window program was not told which window to use");
  else if (window->is_gone)
    END_WITH (server, connection, "The window %s was destroyed", window->name);
  else
    return window;
  return NULL;
}

/* The window that a message names, or that of its connection. If there is none, that is
 * answered, and NULL is returned. */
static giza_shown_t *
_giza_named_window (giza_server_t *server, giza_connection_t *connection, const char *name)
{
  giza_shown_t *window = name[0] ? _giza_find_window (server, name) : connection->window;

  if (window && !window->is_gone)
    return window;
  _giza_refuse (server, connection, 0, "There is no window %s", name);
  return NULL;
}

/* Ends the server, and says so to the program that has a connection when another one can start */
static void
_giza_stop_for (giza_server_t *server, giza_connection_t *connection)
{
  pthread_mutex_lock (&server->mutex);
  server->stopper = connection;
  server->is_ending = 1;
  pthread_mutex_unlock (&server->mutex);
  _giza_ring (server);
}

/* Tells a program why nobody sees its window. If the screen has never had a picture this program
 * is of no use, and ends, as the next one can find another screen. */
static void
_giza_refuse_picture (giza_server_t *server, giza_connection_t *connection, const char *what,
                      const char *reason)
{
  if (server->has_shown)
    _giza_refuse (server, connection, 0, "The window cannot be %s: %s", what, reason);
  else
    {
      END_WITH (server, connection, "The window cannot be %s: %s", what, reason);
      _giza_stop_for (server, connection);
    }
}

/* Creates a window that the user sees. Returns NULL if that fails, which is answered. */
static giza_shown_t *
_giza_make_window (giza_server_t *server, giza_connection_t *connection,
                   const giza_screen_make_t *make, const char *what)
{
  const char *reason;
  giza_shown_t *window = _giza_create_window (server, make, &reason);

  if (!window)
    _giza_refuse (server, connection, 0, "The window cannot be %s: %s", what, reason);
  else if ((reason = _giza_show_picture (server, window)))
    {
      _giza_destroy_window (server, window);
      _giza_refuse_picture (server, connection, what, reason);
      window = NULL;
    }
  return window;
}

static void
_giza_do_open (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_screen_make_t make;
  giza_screen_request_t *request = &make.window;
  giza_shown_t *window = NULL;
  const char *reason = NULL;

  memset (&make, 0, sizeof (make));
  _giza_read_screen_request (reader, request);
  if (!_giza_is_read (reader) || connection->window)
    {
      END_WITH (server, connection, "The window program cannot open a window for this message");
      return;
    }
  if (!request->is_private && !_giza_is_sound_name (request->name))
    {
      _giza_refuse (server, connection, 0, "A window cannot have the name \"%s\"",
                    request->name);
      return;
    }

  if (!request->is_private)
    window = _giza_find_window (server, request->name);
  if (window && !request->append)
    {
      _giza_sheet_clear (window->sheet, window->page.width, window->page.height);
      window->is_changed = 1;
    }
  if (window)
    {
      _giza_show_window (server, window);
      reason = _giza_show_picture (server, window);
      if (reason)
        _giza_refuse_picture (server, connection, "opened", reason);
    }
  else
    {
      _giza_apply_window_defaults (&make);
      window = _giza_make_window (server, connection, &make, "opened");
    }
  if (!window || reason)
    return;

  window->nconnections++;
  connection->window = window;
  window->page.has_plot = _giza_sheet_has_plot (window->sheet);
  _giza_put_screen_page (&contents, &window->page);
  _giza_answer (server, connection, GIZA_MESSAGE_OPENED, &contents, 0);
  free (contents.data);
}

static void
_giza_do_steps (giza_server_t *server, giza_connection_t *connection,
                const giza_message_t *message)
{
  giza_shown_t *window = _giza_window_of (server, connection);
  giza_saved_file_t file;
  giza_drawing_t *steps;
  int error;

  if (!window)
    return;
  error = _giza_saved_decode (message->contents.data, message->contents.length, &file);
  if (error == 0 && file.npages != 1)
    error = GIZA_SAVED_DAMAGED;
  if (error == 0)
    {
      steps = file.pages[0].drawing;
      file.pages[0].drawing = NULL;
      if (_giza_sheet_add (window->sheet, steps) != 0)
        error = GIZA_SAVED_NO_MEMORY;
      window->is_changed = 1;
    }
  _giza_saved_free (&file);
  if (error == GIZA_SAVED_NO_MEMORY)
    END_WITH (server, connection, "The window program has not enough memory to draw this");
  else if (error == GIZA_SAVED_NEWER)
    END_WITH (server, connection, GIZA_OTHER_VERSION);
  else if (error != 0)
    END_WITH (server, connection, "The window program cannot read what is to be drawn");
}

static void
_giza_do_page (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  const int width = (int) (int32_t) _giza_read_32 (reader);
  const int height = (int) (int32_t) _giza_read_32 (reader);
  giza_shown_t *window = _giza_window_of (server, connection);

  if (!window)
    return;
  if (!_giza_is_read (reader) || !_giza_is_screen_size (width, height))
    {
      _giza_refuse (server, connection, 0, "A window cannot have a page of %d by %d pixels",
                    width, height);
      return;
    }
  _giza_sheet_clear (window->sheet, width, height);
  window->is_changed = 1;
  if (window->page.width != width || window->page.height != height)
    {
      window->page.width = width;
      window->page.height = height;
      server->display->fit (window);
      _giza_fit_at_once (server, window);
    }
  _giza_answer (server, connection, GIZA_MESSAGE_DONE, NULL, 0);
}

/* Says how large a page is on the screen, and its window. The page can be one that the program has
 * not begun yet. That gives a window its size, if this is not the size of the page before. */
static void
_giza_do_measure (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  const int width = (int) (int32_t) _giza_read_32 (reader);
  const int height = (int) (int32_t) _giza_read_32 (reader);
  giza_shown_t *window = _giza_window_of (server, connection);
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_screen_size_t size;
  int pixels_across, pixels_down;

  if (!window)
    return;
  if (!_giza_is_read (reader) || !_giza_is_screen_size (width, height))
    {
      END_WITH (server, connection, "The window program cannot measure a page for this message");
      return;
    }
  if (window->is_closed)
    {
      _giza_refuse (server, connection, 0, "The window %s is closed", window->name);
      return;
    }

  server->display->measure (window, &pixels_across, &pixels_down);
  server->display->measure_units (window, &size.window_width, &size.window_height);
  if ((window->page.width != width || window->page.height != height)
      && server->display->can_fit (window))
    {
      pixels_across = (int) ceil ((double) width * pixels_across / size.window_width);
      pixels_down = (int) ceil ((double) height * pixels_down / size.window_height);
    }
  _giza_cover_picture (width, height, pixels_across, pixels_down, &size.width, &size.height);
  _giza_put_screen_size (&contents, &size);
  _giza_answer (server, connection, GIZA_MESSAGE_MEASURED, &contents, 0);
  free (contents.data);
}

static void
_giza_do_cursor (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  giza_shown_t *window = _giza_window_of (server, connection);
  giza_cursor_request_t request;
  const char *reason;

  if (!window)
    return;
  _giza_read_cursor_request (reader, &request);
  if (!_giza_is_read (reader))
    {
      END_WITH (server, connection, "The window program cannot read what the cursor is to be");
      _giza_free_cursor_request (&request);
      return;
    }
  if (!request.only_clicks)
    _giza_show_window (server, window);
  /* the user does not use a window without a picture */
  reason = window->refusal ? _giza_show_picture (server, window) : NULL;
  if (!reason)
    {
      _giza_cursor_ask (server, connection, window, &request);
      return;
    }
  _giza_refuse_picture (server, connection, "shown", reason);
  _giza_free_cursor_request (&request);
}

static void
_giza_do_make (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_screen_make_t make;

  memset (&make, 0, sizeof (make));
  _giza_read_screen_make (reader, &make);
  if (!_giza_is_read (reader) || make.window.is_private)
    END_WITH (server, connection, "The window program cannot make a window for this message");
  else if (!_giza_is_sound_name (make.window.name))
    _giza_refuse (server, connection, 0, "A window cannot have the name \"%s\"",
                  make.window.name);
  else if (_giza_find_window (server, make.window.name))
    _giza_refuse (server, connection, 0, "There is already a window %s", make.window.name);
  else
    {
      _giza_apply_window_defaults (&make);
      if (_giza_make_window (server, connection, &make, "made"))
        {
          _giza_put_text (&contents, _giza_unusable_defaults ());
          _giza_answer (server, connection, GIZA_MESSAGE_MADE, &contents, 0);
          free (contents.data);
        }
    }
}

static void
_giza_do_destroy (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  char name[GIZA_MAX_DEVSTRING];
  giza_shown_t *window;

  _giza_read_text (reader, name, sizeof (name));
  window = _giza_find_window (server, name);
  if (!window)
    {
      _giza_refuse (server, connection, 0, "There is no window %s", name);
      return;
    }
  _giza_destroy_window (server, window);
  _giza_answer (server, connection, GIZA_MESSAGE_DONE, NULL, 0);
}

static void
_giza_do_list (giza_server_t *server, giza_connection_t *connection)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  const giza_shown_t *window;
  giza_screen_name_t name;

  for (window = server->windows; window; window = window->next)
    {
      strcpy (name.name, window->name);
      name.is_private = window->is_private;
      name.is_closed = window->is_closed;
      name.nwaiting = _giza_cursor_count (window);
      _giza_put_screen_name (&contents, &name);
    }
  _giza_answer (server, connection, GIZA_MESSAGE_NAMES, &contents, 0);
  free (contents.data);
}

static cairo_status_t
_giza_write_picture (void *closure, const unsigned char *data, unsigned int length)
{
  giza_bytes_t *bytes = closure;

  _giza_put_bytes (bytes, data, length);
  return bytes->failed ? CAIRO_STATUS_WRITE_ERROR : CAIRO_STATUS_SUCCESS;
}

static void
_giza_do_picture (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  char name[GIZA_MAX_DEVSTRING];
  giza_shown_t *window;

  _giza_read_text (reader, name, sizeof (name));
  window = _giza_named_window (server, connection, name);
  if (!window)
    return;
  if (cairo_surface_write_to_png_stream (_giza_paint_window (server, window),
                                         _giza_write_picture, &contents)
      != CAIRO_STATUS_SUCCESS)
    _giza_refuse (server, connection, 0, "The window program has not enough memory");
  else
    _giza_answer (server, connection, GIZA_MESSAGE_PNG, &contents, 0);
  free (contents.data);
}

static void
_giza_do_event (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  giza_screen_event_t event;
  giza_shown_t *window;

  _giza_read_screen_event (reader, &event);
  if (!_giza_is_read (reader))
    {
      END_WITH (server, connection, "The window program cannot read what the user is to do");
      return;
    }
  window = event.kind == GIZA_EVENT_REFUSE ? NULL
    : _giza_named_window (server, connection, event.name);
  if (!window && event.kind != GIZA_EVENT_REFUSE)
    return;
  server->display->act (window, &event);
  if (window)
    _giza_paint_window (server, window);
  _giza_answer (server, connection, GIZA_MESSAGE_DONE, NULL, 0);
}

/* The end of a connection, which takes a private window with it */
static void
_giza_do_end (giza_server_t *server, giza_connection_t *connection)
{
  giza_shown_t *window = connection->window;

  if (window)
    {
      const int is_seen = !window->is_private && !window->is_gone
        && !server->display->is_hidden (window);

      _giza_cursor_forget (server, connection);
      window->nconnections--;
      if (window->is_private && !window->is_gone)
        _giza_destroy_window (server, window);
      else if (window->is_gone && window->nconnections == 0)
        _giza_free_window (window);
      if (connection->had_cursor)
        _giza_leave_cursor (server, is_seen ? window : NULL);
      connection->window = NULL;
    }
  pthread_mutex_lock (&server->mutex);
  connection->is_finished = 1;
  pthread_mutex_unlock (&server->mutex);
  _giza_ring (server);
}

/* Does what a message says, and answers it. The end of the connection comes only after that,
 * so it is still there. */
static void
_giza_do_message (giza_server_t *server, giza_connection_t *connection,
                  const giza_message_t *message)
{
  giza_reader_t reader = _giza_message_contents (message);
  giza_shown_t *window;
  const char *reason;

  switch (message->type)
    {
    case GIZA_MESSAGE_OPEN:
      _giza_do_open (server, connection, &reader);
      break;
    case GIZA_MESSAGE_STEPS:
      _giza_do_steps (server, connection, message);
      break;
    case GIZA_MESSAGE_PAGE:
      _giza_do_page (server, connection, &reader);
      break;
    case GIZA_MESSAGE_MEASURE:
      _giza_do_measure (server, connection, &reader);
      break;
    case GIZA_MESSAGE_CURSOR:
      _giza_do_cursor (server, connection, &reader);
      break;
    case GIZA_MESSAGE_CANCEL:
      _giza_cursor_cancel (server, connection);
      break;
    case GIZA_MESSAGE_CLOSE:
      window = _giza_window_of (server, connection);
      if (window)
        {
          reason = _giza_show_picture (server, window);
          if (reason)
            _giza_refuse_picture (server, connection, "shown", reason);
          else
            _giza_answer (server, connection, GIZA_MESSAGE_DONE, NULL, 0);
          /* the program does not wait for this */
          _giza_sheet_tidy (window->sheet);
        }
      break;
    case GIZA_MESSAGE_MAKE:
      _giza_do_make (server, connection, &reader);
      break;
    case GIZA_MESSAGE_DESTROY:
      _giza_do_destroy (server, connection, &reader);
      break;
    case GIZA_MESSAGE_LIST:
      _giza_do_list (server, connection);
      break;
    case GIZA_MESSAGE_STOP:
      _giza_stop_for (server, connection);
      break;
    case GIZA_MESSAGE_PICTURE:
    case GIZA_MESSAGE_EVENT:
      if (!server->is_test)
        _giza_refuse (server, connection, 0, "The window program allows this only for tests, "
                      "if GIZA_WINDOW_TEST is 1 when it starts");
      else if (message->type == GIZA_MESSAGE_PICTURE)
        _giza_do_picture (server, connection, &reader);
      else
        _giza_do_event (server, connection, &reader);
      break;
    default:
      END_WITH (server, connection, "The window program got an answer instead of a question");
    }

  pthread_mutex_lock (&server->mutex);
  connection->nwaiting--;
  pthread_mutex_unlock (&server->mutex);
  _giza_ring (server);
}

/* Whether a message leaves all windows and the keyboard as they are, if it is not a wrong one */
static int
_giza_only_draws (const giza_server_t *server, const giza_shown_t *window,
                  const giza_message_t *message)
{
  giza_reader_t reader = _giza_message_contents (message);
  giza_screen_request_t request;
  int width, height;

  switch (message->type)
    {
    case GIZA_MESSAGE_STEPS:
    case GIZA_MESSAGE_CLOSE:
    case GIZA_MESSAGE_LIST:
    case GIZA_MESSAGE_PICTURE:
    case GIZA_MESSAGE_MEASURE:
      return 1;
    case GIZA_MESSAGE_OPEN:
      memset (&request, 0, sizeof (request));
      _giza_read_screen_request (&reader, &request);
      window = request.is_private ? NULL : _giza_find_window (server, request.name);
      return window && !server->display->is_hidden (window);
    case GIZA_MESSAGE_PAGE:
      width = (int) (int32_t) _giza_read_32 (&reader);
      height = (int) (int32_t) _giza_read_32 (&reader);
      return window && window->page.width == width && window->page.height == height;
    default:
      return 0;
    }
}

/* Whether a task can be done while the user drags the edge of a window. The window system is in the
 * middle of that then, and no window can come or go, or get another size, and the keyboard and the
 * pointer are the user's. */
static int
_giza_fits_in_drag (const giza_server_t *server, const giza_task_t *task)
{
  const giza_connection_t *connection = task->connection;
  const giza_shown_t *window = connection->window;

  if (task != &connection->end)
    return _giza_only_draws (server, window, &task->message);
  return !window || (!window->is_private && !connection->had_cursor
                     && !_giza_cursor_is_waiting (connection));
}

/* Puts tasks that have been taken, but not done, before those that have come since then */
static void
_giza_return_tasks (giza_server_t *server, giza_task_t *task)
{
  giza_task_t *last = task;

  while (last->next)
    last = last->next;
  pthread_mutex_lock (&server->mutex);
  last->next = server->first;
  if (!server->first)
    server->last = last;
  server->first = task;
  pthread_mutex_unlock (&server->mutex);
}

/* Does the tasks that are there. While the user drags the edge of a window it ends before the first
 * one that has to wait for the end of that, and returns nonzero then. */
static int
_giza_do_tasks (giza_server_t *server, int is_dragged)
{
  giza_task_t *task, *next;
  int is_ending;

  pthread_mutex_lock (&server->mutex);
  task = server->first;
  server->first = server->last = NULL;
  is_ending = server->is_ending;
  pthread_mutex_unlock (&server->mutex);

  for (; task; task = next)
    {
      giza_connection_t *connection = task->connection;

      if (is_dragged && !_giza_fits_in_drag (server, task))
        {
          _giza_return_tasks (server, task);
          return 1;
        }
      next = task->next;
      if (task == &connection->end)
        {
          _giza_do_end (server, connection);
          continue;
        }
      if (!is_ending && !connection->is_refused)
        _giza_do_message (server, connection, &task->message);
      _giza_message_free (&task->message);
      free (task);
    }
  return 0;
}

/* Whether another task comes at once, for which it is worth to wait with the painting */
static int
_giza_has_next_task (giza_server_t *server)
{
  const giza_shown_t *window = server->windows;
  int has_next;

  while (window && !window->is_changed)
    window = window->next;
  if (window)
    _giza_server_wait (server, NEXT_SECONDS);
  pthread_mutex_lock (&server->mutex);
  has_next = server->first && !server->has_ended;
  pthread_mutex_unlock (&server->mutex);
  return has_next;
}

/**
 * Does the tasks that are there and those that follow at once, and then paints the windows that
 * they or the user have changed. After some time others have to wait until the user had a turn.
 */
int
_giza_server_work (giza_server_t *server, int is_dragged)
{
  const double until = _giza_seconds () + WORK_SECONDS;
  giza_shown_t *window;
  int has_more, has_to_wait;

  server->is_dragged = is_dragged;
  /* nobody has to wake this thread while it looks for tasks by itself */
  pthread_mutex_lock (&server->mutex);
  server->is_woken = 1;
  pthread_mutex_unlock (&server->mutex);

  do
    has_to_wait = _giza_do_tasks (server, is_dragged);
  while (!has_to_wait && _giza_has_next_task (server) && _giza_seconds () < until);
  for (window = server->windows; window; window = window->next)
    {
      window->is_changed |= window->fit_time > 0. && _giza_seconds () >= window->fit_time;
      _giza_paint_window (server, window);
    }

  pthread_mutex_lock (&server->mutex);
  server->is_woken = 0;
  has_more = server->first || server->has_ended;
  pthread_mutex_unlock (&server->mutex);
  return has_more;
}

/*************************************************************
 *
 *  The server
 *
 *************************************************************/

int
_giza_server_is_running (giza_server_t *server)
{
  int is_running;

  pthread_mutex_lock (&server->mutex);
  is_running = !server->has_ended;
  pthread_mutex_unlock (&server->mutex);
  return is_running;
}

int
_giza_server_has_windows (const giza_server_t *server)
{
  return server->windows != NULL;
}

int
_giza_server_is_used (const giza_server_t *server)
{
  const giza_shown_t *window = server->windows;

  while (window && window->nconnections == 0 && server->display->is_hidden (window))
    window = window->next;
  return window != NULL;
}

/**
 * The time until the first picture gets the size of its window, if that does not change again, or
 * until the screen gets one that it has refused
 */
int
_giza_server_pause (const giza_server_t *server)
{
  const double now = _giza_seconds ();
  const giza_shown_t *window;
  double pause = HUGE_VAL;

  for (window = server->windows; window; window = window->next)
    {
      if (window->fit_time > 0.)
        pause = MIN (pause, window->fit_time - now);
      if (window->retry_time > 0.)
        pause = MIN (pause, window->retry_time - now);
    }
  return pause == HUGE_VAL ? -1 : (int) ceil (1000. * MAX (pause, 0.));
}

/**
 * Waits until there is something to do, or some seconds have passed
 */
void
_giza_server_wait (giza_server_t *server, double seconds)
{
  struct timespec until;
  double whole;

  clock_gettime (CLOCK_REALTIME, &until);
  until.tv_nsec += (long) (1.e9 * modf (seconds, &whole));
  until.tv_sec += (time_t) whole + until.tv_nsec / 1000000000;
  until.tv_nsec %= 1000000000;

  pthread_mutex_lock (&server->mutex);
  if (!server->first && !server->has_ended)
    pthread_cond_timedwait (&server->has_changed, &server->mutex, &until);
  pthread_mutex_unlock (&server->mutex);
}

/**
 * The user has closed a window, which can be the last one that kept this program from ending.
 * The programs that wait for its cursor go on without it.
 */
void
_giza_server_window_closed (giza_server_t *server, giza_shown_t *window)
{
  window->is_closed = 1;
  if (_giza_cursor_close (server, window))
    _giza_leave_cursor (server, NULL);
  _giza_count_shown (server);
}

/**
 * Lets the server end. It goes on for the short time that this takes.
 */
void
_giza_server_stop (giza_server_t *server)
{
  pthread_mutex_lock (&server->mutex);
  server->is_ending = 1;
  pthread_mutex_unlock (&server->mutex);
  _giza_ring (server);
}

/* Frees a server that has no thread. The socket is given up while there still is the lock. */
static void
_giza_free_server (giza_server_t *server)
{
  int i;

  _giza_give_up_socket (server);
  if (server->lock >= 0)
    close (server->lock);
  for (i = 0; i < 2; i++)
    if (server->bell[i] >= 0)
      close (server->bell[i]);
  pthread_cond_destroy (&server->has_changed);
  pthread_mutex_destroy (&server->mutex);
  free (server);
}

/* The value of a variable of the environment, or another one if that is not a positive number */
static double
_giza_number_of (const char *variable, double otherwise)
{
  const char *text = _giza_environment (variable);
  const double number = text ? strtod (text, NULL) : 0.;

  return number > 0. ? number : otherwise;
}

/**
 * Creates the server, which is the only one of this user and display until it is destroyed
 */
giza_server_t *
_giza_server_create (const giza_display_t *display, char *reason, size_t size)
{
  const char *test = _giza_environment ("GIZA_WINDOW_TEST");
  const double most_bytes = _giza_number_of ("GIZA_WINDOW_MEMORY", MOST_MEGABYTES) * 1048576.;
  giza_server_t *server = calloc (1, sizeof (*server));

  if (!server)
    {
      snprintf (reason, size, "The window program has not enough memory");
      return NULL;
    }
  pthread_mutex_init (&server->mutex, NULL);
  pthread_cond_init (&server->has_changed, NULL);
  server->display = display;
  server->is_test = test && strcmp (test, "1") == 0;
  server->idle_seconds = _giza_number_of ("GIZA_WINDOW_IDLE", _giza_environment ("SSH_CONNECTION")
                                          ? REMOTE_IDLE_SECONDS : IDLE_SECONDS);
  server->most_bytes = most_bytes < (double) SIZE_MAX ? (size_t) most_bytes : SIZE_MAX;
  server->lock = server->listener = server->bell[0] = server->bell[1] = -1;
  server->most_connections = _giza_most_connections ();

  if (_giza_screen_socket (NULL, server->path, sizeof (server->path)) != 0)
    snprintf (reason, size, "%s", _giza_screen_error ());
  else if ((server->lock = _giza_screen_lock (server->path, GIZA_SCREEN_RUN, LOCK_SECONDS)) < 0)
    {
      if (errno == EAGAIN)
        snprintf (reason, size, "Another window program is running, but does not answer");
      else
        snprintf (reason, size, "The file %s%s cannot be locked: %s", server->path,
                  GIZA_SCREEN_RUN, strerror (errno));
    }
  else if (_giza_listen (server) != 0)
    snprintf (reason, size, "The socket %s of the window program cannot be created: %s",
              server->path, strerror (errno));
  else if (_giza_start_thread (server) != 0)
    snprintf (reason, size, "The window program cannot start: %s", strerror (errno));
  else
    return server;

  _giza_free_server (server);
  return NULL;
}

/**
 * Lets the server answer
 */
void
_giza_server_open (giza_server_t *server)
{
  pthread_mutex_lock (&server->mutex);
  server->is_open = 1;
  pthread_mutex_unlock (&server->mutex);
  _giza_ring (server);
}

/**
 * Waits for the end of the server, and frees it with its windows
 */
void
_giza_server_destroy (giza_server_t *server)
{
  giza_connection_t *connection;
  giza_shown_t *window;
  giza_task_t *task;

  if (!server)
    return;
  _giza_server_stop (server);
  pthread_join (server->thread, NULL);

  /* these have the connections that are freed next */
  for (window = server->windows; window; window = window->next)
    _giza_cursor_free (window);

  while ((task = server->first))
    {
      server->first = task->next;
      if (task != &task->connection->end)
        {
          _giza_message_free (&task->message);
          free (task);
        }
    }
  while ((connection = server->connections))
    {
      server->connections = connection->next;
      window = connection->window;
      if (window && --window->nconnections == 0 && window->is_gone)
        _giza_free_window (window);
      _giza_message_free (&connection->message);
      free (connection->answers.data);
      free (connection);
    }
  while (server->windows)
    _giza_destroy_window (server, server->windows);
  _giza_free_server (server);
}
