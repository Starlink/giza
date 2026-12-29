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
 * The connections of the programs that draw in the windows of the window program.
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
#include "giza-window-connections.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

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

/*************************************************************
 *
 *  Answers
 *
 *************************************************************/

/**
 * Makes the other thread look again at what there is to do. A full pipe does that too.
 */
void
_giza_ring (giza_server_t *server)
{
  while (write (server->bell[1], "", 1) < 0 && errno == EINTR)
    ;
}

/**
 * Adds an answer to those that the thread for the sockets writes, which is called too. The
 * connection ends after it if is_last is set.
 */
void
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

/**
 * Answers with the reason why something was not done
 */
void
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

/**
 * Removes the file of the socket and closes it. If the directory was removed and there is a new
 * one, the path can be that of the socket of another window program, which stays. The number of
 * a file is not used again as long as the socket is open, and says nothing after that, so this
 * does nothing if the socket is closed.
 */
void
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
 *  The start
 *
 *************************************************************/

/**
 * Takes the socket, whose file can be left from a program that was killed. Only the one that
 * has the lock may do that. Returns nonzero with an errno if it fails.
 */
int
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

/**
 * The number of connections that there can be. The system may have to be asked for as many
 * descriptors.
 */
int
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

/**
 * Starts the thread for the sockets, which gets no signals. Returns nonzero with an errno if
 * it fails.
 */
int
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
