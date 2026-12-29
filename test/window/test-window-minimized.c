/* giza - a scientific plotting library built on cairo
 *
 * Test the cursor of the window program in a window that was minimized, and that takes some time
 * to come back when a program asks for its cursor. The window system is made up here, as SDL has
 * no such windows without a real one.
 */

/* the first file, as it includes giza-private.h, which can only be there once */
#include "giza-window-cursor.c"
#include <stdio.h>
#include "check.h"

static int is_minimized;
static int nplaced;                  /* how often the pointer was put somewhere, and where */
static double placed_x, placed_y;
static giza_screen_key_t key_given;

/* The cursor calls these two of the server */
void
_giza_answer (giza_server_t *server, giza_connection_t *connection, giza_message_type_t type,
              const giza_bytes_t *contents, int is_last)
{
  giza_reader_t reader = { contents->data, contents->length, 0 };

  (void) server;
  (void) connection;
  CHECK (type == GIZA_MESSAGE_KEY && !is_last);
  _giza_read_screen_key (&reader, &key_given);
}

void
_giza_refuse (giza_server_t *server, giza_connection_t *connection, int is_last,
              const char *format, ...)
{
  (void) server;
  (void) connection;
  (void) is_last;
  fprintf (stderr, "refused: %s\n", format);
  CHECK (0);
}

static void
have_size (const giza_shown_t *window, int *width, int *height)
{
  *width = window->page.width;
  *height = window->page.height;
}

static void
do_nothing (giza_shown_t *window, int only_clicks)
{
  (void) window;
  (void) only_clicks;
}

static void
do_nothing_more (giza_shown_t *window)
{
  (void) window;
}

static int
put_pointer (giza_shown_t *window, double x, double y)
{
  (void) window;
  if (is_minimized)
    return 1;
  nplaced++;
  placed_x = x;
  placed_y = y;
  return 0;
}

/* A program asks for the cursor, at a place if that is not negative */
static void
ask_here (giza_server_t *server, giza_connection_t *connection, double x, double y)
{
  giza_cursor_request_t request;

  memset (&request, 0, sizeof (request));
  request.has_position = x >= 0.;
  request.x = x;
  request.y = y;
  _giza_cursor_ask (server, connection, connection->window, &request);
  CHECK (_giza_cursor_is_wanted (connection->window));
}

/* The user presses a key, and the program gets that with a place */
static int
key_gives (giza_server_t *server, giza_shown_t *window, char key, double x, double y)
{
  memset (&key_given, 0, sizeof (key_given));
  _giza_cursor_typed (server, window, key);
  if (key_given.key == key && key_given.x == x && key_given.y == y)
    return 1;
  fprintf (stderr, "key %d at %g %g\n", key_given.key, key_given.x, key_given.y);
  return 0;
}

static int
is_placed_at (int n, double x, double y)
{
  if (nplaced == n && (n == 0 || (placed_x == x && placed_y == y)))
    return 1;
  fprintf (stderr, "the pointer was placed %d times, at %g %g\n", nplaced, placed_x, placed_y);
  return 0;
}

/* The window comes back to where the pointer is, which is no movement of the user. The place that
 * a program asks for is that of the cursor from the start, and of the pointer when the window is
 * back. */
static void
check_minimized (void)
{
  static const double background[3] = { 0., 0., 0. };
  giza_display_t display;
  giza_server_t server;
  giza_shown_t window;
  giza_connection_t connection;

  memset (&display, 0, sizeof (display));
  display.measure = have_size;
  display.begin_input = do_nothing;
  display.end_input = do_nothing_more;
  display.place = put_pointer;
  memset (&server, 0, sizeof (server));
  server.display = &display;
  CHECK (pthread_mutex_init (&server.mutex, NULL) == 0);
  memset (&window, 0, sizeof (window));
  window.page.width = 780;
  window.page.height = 512;
  window.sheet = _giza_sheet_create (780, 512, 85., background);
  CHECK (window.sheet != NULL);
  if (!window.sheet)
    return;
  _giza_cursor_start (&window);
  memset (&connection, 0, sizeof (connection));
  connection.window = &window;

  /* the user does nothing until the window is back, and after that moves the pointer or not */
  is_minimized = 1;
  ask_here (&server, &connection, 30., 40.);
  _giza_cursor_moved (&window, 300., 200., 1.);
  CHECK (is_placed_at (0, 0., 0.));
  is_minimized = 0;
  _giza_cursor_moved (&window, 310., 200., 1.);
  _giza_cursor_returned (&server, &window);
  CHECK (is_placed_at (1, 30., 40.));
  _giza_cursor_moved (&window, 30., 40., 1.);
  CHECK (key_gives (&server, &window, 'a', 30., 40.));
  is_minimized = 1;
  ask_here (&server, &connection, 50., 60.);
  is_minimized = 0;
  _giza_cursor_returned (&server, &window);
  CHECK (is_placed_at (2, 50., 60.));
  _giza_cursor_moved (&window, 300., 200., 1.);
  _giza_cursor_returned (&server, &window);
  CHECK (is_placed_at (2, 50., 60.));
  CHECK (key_gives (&server, &window, 'b', 300., 200.));

  /* a key before the window is back, when no program waits any more, or another one does */
  is_minimized = 1;
  ask_here (&server, &connection, 30., 40.);
  _giza_cursor_moved (&window, 300., 200., 1.);
  CHECK (key_gives (&server, &window, 'c', 30., 40.));
  is_minimized = 0;
  _giza_cursor_returned (&server, &window);
  CHECK (is_placed_at (2, 50., 60.));
  _giza_cursor_moved (&window, 310., 210., 1.);
  ask_here (&server, &connection, -1., -1.);
  CHECK (key_gives (&server, &window, 'd', 310., 210.));
  is_minimized = 1;
  ask_here (&server, &connection, 30., 40.);
  CHECK (key_gives (&server, &window, 'e', 30., 40.));
  ask_here (&server, &connection, 70., 80.);
  is_minimized = 0;
  _giza_cursor_returned (&server, &window);
  CHECK (is_placed_at (3, 70., 80.));
  CHECK (key_gives (&server, &window, 'f', 70., 80.));

  /* a key that moves the cursor, and a button, which is where the user sees the window */
  is_minimized = 1;
  ask_here (&server, &connection, 30., 40.);
  _giza_cursor_stepped (&server, &window, 10, -1);
  is_minimized = 0;
  _giza_cursor_returned (&server, &window);
  CHECK (is_placed_at (4, 40., 39.));
  CHECK (key_gives (&server, &window, 'g', 40., 39.));
  is_minimized = 1;
  ask_here (&server, &connection, 30., 40.);
  memset (&key_given, 0, sizeof (key_given));
  _giza_cursor_clicked (&server, &window, 1, 200., 100., 1.);
  CHECK (key_given.key == GIZA_LEFT_CLICK && key_given.x == 200. && key_given.y == 100.);
  is_minimized = 0;
  _giza_cursor_returned (&server, &window);
  CHECK (is_placed_at (4, 40., 39.));

  /* the window is closed on its way back, and the next program asks for the cursor in it when it
   * is shown again, which is not a window that comes back */
  is_minimized = 1;
  ask_here (&server, &connection, 30., 40.);
  CHECK (_giza_cursor_close (&server, &window) == 1);
  CHECK (key_given.key == 0);
  is_minimized = 0;
  ask_here (&server, &connection, -1., -1.);
  _giza_cursor_moved (&window, 300., 200., 1.);
  _giza_cursor_returned (&server, &window);
  CHECK (is_placed_at (4, 40., 39.));
  CHECK (key_gives (&server, &window, 'h', 300., 200.));

  /* the window system says that it is back before the program asks, or later than it is */
  _giza_cursor_returned (&server, &window);
  ask_here (&server, &connection, 30., 40.);
  CHECK (is_placed_at (5, 30., 40.));
  _giza_cursor_moved (&window, 300., 200., 1.);
  _giza_cursor_returned (&server, &window);
  CHECK (is_placed_at (5, 30., 40.));
  CHECK (key_gives (&server, &window, 'i', 300., 200.));

  _giza_cursor_free (&window);
  _giza_sheet_destroy (window.sheet);
  pthread_mutex_destroy (&server.mutex);
}

int
main (void)
{
  check_minimized ();
  return failures;
}
