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
 * A thread of its own waits for the sockets, so that a program which stops in the middle of a
 * message, or does not read its answers, keeps nobody waiting: it never waits for one of them.
 * It reads no more from a program that has several messages waiting, or an answer that it has
 * not read, and so the memory for each is limited.
 *
 * Whole messages go to the main thread as tasks. The end of a connection is one too, as what
 * the program has sent before that still counts.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-window-server.h"
#include "giza-pgplot-text-private.h"
#include "giza-screen-connect-private.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

/* Seconds without a window that is shown and without a connection until the program ends */
#define IDLE_SECONDS 3600.

/* Seconds that another window program has to end, after it has given up its socket */
#define LOCK_SECONDS 5.

/* Each device that is open in a program has a connection. Beyond the first number the thread
 * still reads what a program wants, to refuse it, unless that is to stop. */
#define MAX_CONNECTIONS (4 * GIZA_MAX_DEVICES)
#define MAX_SOCKETS (MAX_CONNECTIONS + 8)

/* Descriptors for everything but connections */
#define OTHER_DESCRIPTORS 50

/* Messages of a connection that wait for the main thread, while no more are read */
#define MAX_WAITING 2

/* Seconds until the next attempt, if there is no room for a connection or an event */
#define PAUSE 0.01

/* A program that does not buffer sends a message for every line. All that come one after the other
 * are drawn before the windows are painted, but the user does not wait for longer than the first
 * time. After the second time without a message the program has stopped to draw. */
#define WORK_SECONDS 0.04
#define NEXT_SECONDS 0.001

struct giza_connection;

typedef struct giza_task {
  struct giza_task *next;
  struct giza_connection *connection;
  giza_message_t message;              /* the type is 0 for the end of the connection */
} giza_task_t;

/* A connection is freed by the thread for the sockets, after the main thread has done the task
 * of its end */
typedef struct giza_connection {
  struct giza_connection *next;

  /* for the thread of the sockets */
  int fd;
  giza_message_t message;              /* what there is of the next one */
  uint32_t version;                    /* 0 before HELLO */
  int is_too_many;

  /* for the main thread */
  giza_shown_t *window;               /* the one that it has opened */
  int is_refused;                      /* its other messages do not count any more */

  /* for the thread that has the mutex */
  giza_bytes_t answers;
  size_t nsent;                        /* the bytes of them that have been written */
  int nwaiting;                        /* the messages that the main thread has */
  int is_ending;                       /* it is closed when it has its answers */
  int is_closed;
  int is_finished;                     /* the main thread is done with it */
  giza_task_t end;
} giza_connection_t;

struct giza_server {
  const giza_display_t *display;
  char path[GIZA_MAX_SOCKET_PATH];
  dev_t device;                        /* the file of the socket, or 0 and 0 */
  ino_t file;
  int lock;                            /* the file that says that this program is there */
  int is_test;                         /* pictures and events are allowed */
  int bell[2];                         /* a pipe that wakes the thread for the sockets */
  double idle_seconds;
  pthread_t thread;

  /* for the thread of the sockets */
  int listener;
  giza_connection_t *connections;
  int nconnections;
  int most_connections;                /* less than MAX_CONNECTIONS if the system allows less */

  /* for the main thread */
  giza_shown_t *windows;

  /* for the thread that has the mutex */
  pthread_mutex_t mutex;
  pthread_cond_t has_changed;          /* there is a task, or the server has ended */
  giza_task_t *first, *last;
  int is_woken;                        /* the main thread will look for tasks */
  int is_open;
  int is_ending;
  int has_ended;
  giza_connection_t *stopper;          /* the one that wants to know when it has ended */
  int nshown;                          /* windows that the user has not closed */
};

/*************************************************************
 *
 *  Answers
 *
 *************************************************************/

/* Makes the other thread look again at what there is to do. A full pipe does that too. */
static void
_giza_ring (giza_server_t *server)
{
  while (write (server->bell[1], "", 1) < 0 && errno == EINTR)
    ;
}

/* Adds an answer to those that the thread for the sockets writes, which is called too. The
 * connection ends after it if is_last is set. */
static void
_giza_answer (giza_server_t *server, giza_connection_t *connection, giza_message_type_t type,
              const giza_bytes_t *contents, int is_last)
{
  giza_bytes_t *answers = &connection->answers;

  pthread_mutex_lock (&server->mutex);
  if (!connection->is_closed && !connection->is_ending)
    {
      _giza_start_message (answers, type, contents ? contents->length : 0);
      if (contents)
        _giza_put_bytes (answers, contents->data, contents->length);
      if (answers->failed || (contents && contents->failed))
        {
          /* some of it is missing, so the other end sees only the end */
          answers->length = connection->nsent = 0;
          is_last = 1;
        }
      connection->is_ending = is_last;
    }
  pthread_mutex_unlock (&server->mutex);
  _giza_ring (server);
}

/* Answers with the reason why something was not done */
static void
_giza_refuse (giza_server_t *server, giza_connection_t *connection, int is_last,
              const char *format, ...)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  char reason[1024];
  va_list arguments;

  va_start (arguments, format);
  vsnprintf (reason, sizeof (reason), format, arguments);
  va_end (arguments);
  _giza_put_text (&contents, reason);
  _giza_put_byte (&contents, is_last);
  _giza_answer (server, connection, GIZA_MESSAGE_FAILED, &contents, is_last);
  free (contents.data);
}

/* The same for the main thread. What else comes from the connection does not count. */
#define END_WITH(server, connection, ...)                               \
  do                                                                    \
    {                                                                   \
      (connection)->is_refused = 1;                                     \
      _giza_refuse (server, connection, 1, __VA_ARGS__);                \
    }                                                                   \
  while (0)

/*************************************************************
 *
 *  The thread for the sockets
 *
 *************************************************************/

/* Hands something to the main thread. The mutex is locked. */
static void
_giza_add_task (giza_server_t *server, giza_task_t *task)
{
  task->next = NULL;
  if (server->first)
    server->last->next = task;
  else
    server->first = task;
  server->last = task;
  pthread_cond_signal (&server->has_changed);
}

/* Wakes the main thread if it does not know that there is something to do. Returns nonzero if
 * that has to be tried again. */
static int
_giza_wake_main_thread (giza_server_t *server)
{
  int is_needed;

  /* it can look for tasks as soon as the mutex is free, and has to be woken for the next one
   * then, so this has to say before that it is woken */
  pthread_mutex_lock (&server->mutex);
  is_needed = !server->is_woken && (server->first || server->has_ended);
  server->is_woken |= is_needed;
  pthread_mutex_unlock (&server->mutex);
  if (!is_needed || server->display->wake () == 0)
    return 0;

  pthread_mutex_lock (&server->mutex);
  server->is_woken = 0;
  pthread_mutex_unlock (&server->mutex);
  return 1;
}

static void
_giza_accept (giza_server_t *server, double *accept_after)
{
  const int fd = accept (server->listener, NULL, NULL);
  giza_connection_t *connection;

  if (fd < 0)
    {
      /* such as too many open files, which would be the case again at once */
      if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK && errno != ECONNABORTED)
        *accept_after = _giza_seconds () + PAUSE;
      return;
    }
  connection = _giza_prepare_socket (fd) == 0 && _giza_is_same_user (fd) == 1
    ? calloc (1, sizeof (*connection)) : NULL;
  if (!connection)
    {
      close (fd);
      return;
    }
  connection->fd = fd;
  connection->is_too_many = server->nconnections >= server->most_connections;
  connection->end.connection = connection;
  connection->next = server->connections;
  server->connections = connection;
  server->nconnections++;
}

static void
_giza_close_connection (giza_server_t *server, giza_connection_t *connection)
{
  close (connection->fd);
  connection->fd = -1;
  _giza_message_free (&connection->message);

  pthread_mutex_lock (&server->mutex);
  connection->is_closed = 1;
  _giza_add_task (server, &connection->end);
  pthread_mutex_unlock (&server->mutex);
}

/* The first message, which says the version of the other program */
static void
_giza_welcome (giza_server_t *server, giza_connection_t *connection)
{
  giza_reader_t reader = _giza_message_contents (&connection->message);
  giza_bytes_t version = { NULL, 0, 0, 0 };

  connection->version = _giza_read_32 (&reader);
  _giza_put_32 (&version, GIZA_SCREEN_PROTOCOL);
  _giza_answer (server, connection, GIZA_MESSAGE_WELCOME, &version, 0);
  free (version.data);
}

/* Does what a whole message says, or hands it over */
static void
_giza_take_message (giza_server_t *server, giza_connection_t *connection)
{
  const uint32_t type = connection->message.type;
  giza_task_t *task;

  if (type == GIZA_MESSAGE_HELLO)
    _giza_welcome (server, connection);
  else if (connection->version == 0)
    _giza_refuse (server, connection, 1,
                  "The first message to the window program has to say its version");
  else if (connection->version != GIZA_SCREEN_PROTOCOL && type != GIZA_MESSAGE_STOP)
    _giza_refuse (server, connection, 1, GIZA_OTHER_VERSION);
  else if (connection->is_too_many && type != GIZA_MESSAGE_STOP)
    _giza_refuse (server, connection, 1, "There are too many programs that draw in windows, or "
                  "devices that they have open: there can be %d", server->most_connections);
  else if (!(task = calloc (1, sizeof (*task))))
    _giza_refuse (server, connection, 1, "The window program has not enough memory");
  else
    {
      task->connection = connection;
      task->message = connection->message;
      memset (&connection->message, 0, sizeof (connection->message));
      pthread_mutex_lock (&server->mutex);
      connection->nwaiting++;
      _giza_add_task (server, task);
      pthread_mutex_unlock (&server->mutex);
      return;
    }
  _giza_message_free (&connection->message);
}

static void
_giza_read_connection (giza_server_t *server, giza_connection_t *connection)
{
  switch (_giza_message_read (connection->fd, &connection->message))
    {
    case GIZA_SOCKET_FINE:
      _giza_take_message (server, connection);
      break;
    case GIZA_SOCKET_WAIT:
      break;
    case GIZA_SOCKET_BAD:
      _giza_refuse (server, connection, 1, "The window program got something that is not a "
                    "message, or is longer than one can be");
      break;
    case GIZA_SOCKET_NO_MEMORY:
      _giza_refuse (server, connection, 1, "The window program has not enough memory");
      break;
    default:
      _giza_close_connection (server, connection);
    }
}

/* Writes what there is room for of the answers. FINE is for all of them. */
static giza_socket_status_t
_giza_write_answers (giza_server_t *server, giza_connection_t *connection)
{
  giza_bytes_t *answers = &connection->answers;
  giza_socket_status_t status;

  pthread_mutex_lock (&server->mutex);
  status = _giza_write_bytes (connection->fd, answers->data, answers->length,
                              &connection->nsent);
  if (status == GIZA_SOCKET_FINE)
    {
      free (answers->data);
      memset (answers, 0, sizeof (*answers));
      connection->nsent = 0;
    }
  pthread_mutex_unlock (&server->mutex);
  return status;
}

/* Frees the connections that the main thread is done with. The mutex is locked. */
static void
_giza_drop_finished_connections (giza_server_t *server)
{
  giza_connection_t **place = &server->connections, *connection;

  while ((connection = *place))
    if (connection->is_finished)
      {
        *place = connection->next;
        server->nconnections--;
        free (connection->answers.data);
        free (connection);
      }
    else
      place = &connection->next;
}

/* What to wait for on a connection. If it is nothing, its end has to wait too: a socket whose
 * other end is closed is always ready. The mutex is locked. */
static short
_giza_wanted_events (const giza_connection_t *connection)
{
  if (connection->is_closed)
    return 0;
  if (connection->answers.length > 0)
    return POLLOUT;
  return connection->nwaiting < MAX_WAITING ? POLLIN : 0;
}

/* Waits for a change on any socket, for no longer than some seconds unless that is negative,
 * and does what there is to do */
static void
_giza_serve_once (giza_server_t *server, double seconds, double *accept_after)
{
  struct pollfd polled[MAX_SOCKETS + 2];
  giza_connection_t *connections[MAX_SOCKETS + 2], *connection, *next;
  char rings[64];
  nfds_t n = 2, i;

  polled[0].fd = server->bell[0];
  polled[0].events = polled[1].events = POLLIN;
  pthread_mutex_lock (&server->mutex);
  polled[1].fd = server->is_open && server->nconnections < MAX_SOCKETS
    && _giza_seconds () >= *accept_after ? server->listener : -1;
  for (connection = server->connections; connection; connection = connection->next)
    if ((polled[n].events = _giza_wanted_events (connection)) != 0)
      {
        polled[n].fd = connection->fd;
        connections[n++] = connection;
      }
  pthread_mutex_unlock (&server->mutex);
  for (i = 0; i < n; i++)
    polled[i].revents = 0;

  if (poll (polled, n, seconds < 0. ? -1 : (int) ceil (1000. * MIN (seconds, 1.e5))) <= 0)
    return;

  if (polled[0].revents)
    while (read (server->bell[0], rings, sizeof (rings)) == (ssize_t) sizeof (rings))
      ;
  for (i = 2; i < n; i++)
    if (polled[i].revents == 0)
      continue;
    else if (polled[i].events == POLLIN)
      _giza_read_connection (server, connections[i]);
    else if (_giza_write_answers (server, connections[i]) == GIZA_SOCKET_ENDED)
      _giza_close_connection (server, connections[i]);

  for (connection = server->connections; connection; connection = next)
    {
      int is_done;

      next = connection->next;
      pthread_mutex_lock (&server->mutex);
      is_done = connection->is_ending && !connection->is_closed
        && connection->answers.length == 0;
      pthread_mutex_unlock (&server->mutex);
      if (is_done)
        _giza_close_connection (server, connection);
    }
  if (polled[1].revents)
    _giza_accept (server, accept_after);
}

/* Removes the file of the socket and closes it. If the directory was removed and there is a new
 * one, the path can be that of the socket of another window program, which stays. The number of
 * a file is not used again as long as the socket is open, and says nothing after that, so this
 * does nothing if the socket is closed. */
static void
_giza_give_up_socket (giza_server_t *server)
{
  struct stat info;

  if (server->listener < 0)
    return;
  if (lstat (server->path, &info) == 0 && info.st_dev == server->device
      && info.st_ino == server->file)
    unlink (server->path);
  close (server->listener);
  server->listener = -1;
}

/* Gives up the socket, so that another window program can start, and then says so to the
 * program that has asked for it */
static void
_giza_end_serving (giza_server_t *server)
{
  const double until = _giza_seconds () + 1.;
  giza_connection_t *stopper, *connection;

  _giza_give_up_socket (server);
  close (server->lock);
  server->lock = -1;

  pthread_mutex_lock (&server->mutex);
  stopper = server->stopper;
  pthread_mutex_unlock (&server->mutex);
  if (stopper && stopper->fd >= 0)
    {
      _giza_answer (server, stopper, GIZA_MESSAGE_DONE, NULL, 1);
      while (_giza_write_answers (server, stopper) == GIZA_SOCKET_WAIT
             && _giza_wait_for_socket (stopper->fd, POLLOUT, until) == GIZA_SOCKET_FINE)
        ;
    }
  for (connection = server->connections; connection; connection = connection->next)
    if (connection->fd >= 0)
      close (connection->fd);

  pthread_mutex_lock (&server->mutex);
  server->has_ended = 1;
  server->is_woken = 0;
  pthread_cond_signal (&server->has_changed);
  pthread_mutex_unlock (&server->mutex);
}

static void *
_giza_serve (void *closure)
{
  giza_server_t *server = closure;
  double idle_since = 0., accept_after = 0., left, now;
  int is_idle, was_idle = 0, is_ending = 0;

  while (!is_ending)
    {
      const int is_late = _giza_wake_main_thread (server);

      now = _giza_seconds ();
      pthread_mutex_lock (&server->mutex);
      is_ending = server->is_ending;
      if (!is_ending)
        _giza_drop_finished_connections (server);
      is_idle = server->is_open && !server->connections && server->nshown == 0;
      pthread_mutex_unlock (&server->mutex);

      if (is_idle && !was_idle)
        idle_since = now;
      was_idle = is_idle;
      left = is_idle ? idle_since + server->idle_seconds - now : -1.;
      if (is_ending || (is_idle && left <= 0.))
        break;
      if (is_late || now < accept_after)
        left = PAUSE;
      _giza_serve_once (server, left, &accept_after);
    }

  _giza_end_serving (server);
  while (_giza_wake_main_thread (server) != 0)
    {
      const struct timespec pause = { 0, (long) (1.e9 * PAUSE) };

      nanosleep (&pause, NULL);
    }
  return NULL;
}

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
    n += !server->display->is_hidden (window);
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
  _giza_sheet_destroy (window->sheet);
  free (window);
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

  *reason = server->display->create (window, make);
  if (*reason)
    {
      _giza_free_window (window);
      return NULL;
    }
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

  while (*place != window)
    place = &(*place)->next;
  *place = window->next;
  server->display->destroy (window);
  window->is_gone = 1;
  if (window->nconnections == 0)
    _giza_free_window (window);
  _giza_count_shown (server);
}

/* Paints a window if it is changed. It can have got another size, for which there may be too
 * little memory. Then its picture keeps the old one, which the display scales. */
static void
_giza_paint_window (giza_server_t *server, giza_shown_t *window)
{
  cairo_surface_t *picture;
  int width, height;

  if (!window->is_changed)
    return;
  window->is_changed = 0;
  server->display->measure (window, &width, &height);
  picture = _giza_sheet_picture (window->sheet);
  if (cairo_image_surface_get_width (picture) != width
      || cairo_image_surface_get_height (picture) != height)
    _giza_sheet_resize (window->sheet, width, height);
  server->display->paint (window);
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

static void
_giza_do_open (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_screen_make_t make;
  giza_screen_request_t *request = &make.window;
  giza_shown_t *window = NULL;
  const char *reason;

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
  if (window && server->display->is_hidden (window))
    {
      window->is_changed = 1;
      server->display->show (window);
      _giza_count_shown (server);
    }
  if (!window && !(window = _giza_create_window (server, &make, &reason)))
    {
      _giza_refuse (server, connection, 0, "The window cannot be opened: %s", reason);
      return;
    }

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
    }
  _giza_answer (server, connection, GIZA_MESSAGE_DONE, NULL, 0);
}

static void
_giza_do_make (giza_server_t *server, giza_connection_t *connection, giza_reader_t *reader)
{
  giza_screen_make_t make;
  const char *reason;

  memset (&make, 0, sizeof (make));
  _giza_read_screen_make (reader, &make);
  if (!_giza_is_read (reader) || make.window.is_private)
    END_WITH (server, connection, "The window program cannot make a window for this message");
  else if (!_giza_is_sound_name (make.window.name))
    _giza_refuse (server, connection, 0, "A window cannot have the name \"%s\"",
                  make.window.name);
  else if (_giza_find_window (server, make.window.name))
    _giza_refuse (server, connection, 0, "There is already a window %s", make.window.name);
  else if (!_giza_create_window (server, &make, &reason))
    _giza_refuse (server, connection, 0, "The window cannot be made: %s", reason);
  else
    _giza_answer (server, connection, GIZA_MESSAGE_DONE, NULL, 0);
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
      name.is_hidden = server->display->is_hidden (window);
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
  _giza_paint_window (server, window);
  if (cairo_surface_write_to_png_stream (_giza_sheet_picture (window->sheet),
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
  window = _giza_named_window (server, connection, event.name);
  if (!window)
    return;
  server->display->act (window, &event);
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
      window->nconnections--;
      if (window->is_private && !window->is_gone)
        _giza_destroy_window (server, window);
      else if (window->is_gone && window->nconnections == 0)
        _giza_free_window (window);
      connection->window = NULL;
    }
  pthread_mutex_lock (&server->mutex);
  connection->is_finished = 1;
  pthread_mutex_unlock (&server->mutex);
  _giza_ring (server);
}

static void
_giza_do_stop (giza_server_t *server, giza_connection_t *connection)
{
  pthread_mutex_lock (&server->mutex);
  server->stopper = connection;
  server->is_ending = 1;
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
    case GIZA_MESSAGE_CURSOR:
      _giza_refuse (server, connection, 0, "The windows of this window program have no cursor");
      break;
    case GIZA_MESSAGE_CLOSE:
      window = _giza_window_of (server, connection);
      if (window)
        {
          _giza_paint_window (server, window);
          _giza_answer (server, connection, GIZA_MESSAGE_DONE, NULL, 0);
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
      _giza_do_stop (server, connection);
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

/* Does the tasks that are there */
static void
_giza_do_tasks (giza_server_t *server)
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
_giza_server_work (giza_server_t *server)
{
  const double until = _giza_seconds () + WORK_SECONDS;
  giza_shown_t *window;
  int has_more;

  /* nobody has to wake this thread while it looks for tasks by itself */
  pthread_mutex_lock (&server->mutex);
  server->is_woken = 1;
  pthread_mutex_unlock (&server->mutex);

  do
    _giza_do_tasks (server);
  while (_giza_has_next_task (server) && _giza_seconds () < until);
  for (window = server->windows; window; window = window->next)
    _giza_paint_window (server, window);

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
 * The user has closed a window, which can be the last one that kept this program from ending
 */
void
_giza_server_window_closed (giza_server_t *server)
{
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

/* Takes the socket, whose file can be left from a program that was killed. Only the one that
 * has the lock may do that. Returns nonzero with an errno if it fails. */
static int
_giza_listen (giza_server_t *server)
{
  struct sockaddr_un address;
  struct stat info;

  memset (&address, 0, sizeof (address));
  address.sun_family = AF_UNIX;
  strcpy (address.sun_path, server->path);

  if (unlink (server->path) != 0 && errno != ENOENT)
    return 1;
  server->listener = socket (AF_UNIX, SOCK_STREAM, 0);
  if (server->listener < 0 || _giza_prepare_socket (server->listener) != 0
      || bind (server->listener, (const struct sockaddr *) &address, sizeof (address)) != 0
      || lstat (server->path, &info) != 0)
    return 1;
  server->device = info.st_dev;
  server->file = info.st_ino;
  return listen (server->listener, SOMAXCONN) != 0;
}

/* The number of connections that there can be. The system may have to be asked for as many
 * descriptors. */
static int
_giza_most_connections (void)
{
  const rlim_t wanted = MAX_SOCKETS + OTHER_DESCRIPTORS;
  struct rlimit limit;

  if (getrlimit (RLIMIT_NOFILE, &limit) != 0 || limit.rlim_cur >= wanted)
    return MAX_CONNECTIONS;
  limit.rlim_cur = MIN (wanted, limit.rlim_max);
  if (setrlimit (RLIMIT_NOFILE, &limit) != 0)
    getrlimit (RLIMIT_NOFILE, &limit);
  return MAX (1, MAX_CONNECTIONS - (int) (wanted - MIN (wanted, limit.rlim_cur)));
}

/* Starts the thread for the sockets, which gets no signals. Returns nonzero with an errno if
 * it fails. */
static int
_giza_start_thread (giza_server_t *server)
{
  sigset_t all, before;
  int i;

  if (pipe (server->bell) != 0)
    return 1;
  for (i = 0; i < 2; i++)
    if (fcntl (server->bell[i], F_SETFD, FD_CLOEXEC) != 0
        || fcntl (server->bell[i], F_SETFL, O_NONBLOCK) != 0)
      return 1;

  sigfillset (&all);
  pthread_sigmask (SIG_SETMASK, &all, &before);
  errno = pthread_create (&server->thread, NULL, _giza_serve, server);
  pthread_sigmask (SIG_SETMASK, &before, NULL);
  return errno != 0;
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

/**
 * Creates the server, which is the only one of this user and display until it is destroyed
 */
giza_server_t *
_giza_server_create (const giza_display_t *display, char *reason, size_t size)
{
  const char *idle = _giza_environment ("GIZA_WINDOW_IDLE");
  const char *test = _giza_environment ("GIZA_WINDOW_TEST");
  const double idle_seconds = idle ? strtod (idle, NULL) : 0.;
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
  server->idle_seconds = idle_seconds > 0. ? idle_seconds : IDLE_SECONDS;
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
