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
 * Messages between a program and the window program, as bytes on a socket.
 *
 * All sockets are set not to wait. The window program reads and writes what it can on each of
 * them, and a program that draws waits with poll until its message has gone, or until the
 * answer is there. So a time can be set for that, and it goes on after a signal.
 */

/* for the credentials of the program at the other end of a socket */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-screen-protocol-private.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* The most bytes of the contents that each message can have. A list has the rules of
 * giza-drawing-limits.c. */
#define MAX_SHORT 65536
#define MAX_NAMES 16777216
#define MAX_PNG INT_MAX

/* The bytes of a list that are not counted for its rules: those before its first page */
#define LIST_HEADER 24

/* How much is read at a time, so that a long message does not keep others waiting */
#define MAX_READ 262144

/* Not every system has this. Those that do not have an option of the socket for it. */
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

/*************************************************************
 *
 *  Contents
 *
 *************************************************************/

/**
 * Puts a string, with its length first
 */
void
_giza_put_text (giza_bytes_t *bytes, const char *text)
{
  const size_t length = strlen (text);

  _giza_put_32 (bytes, (uint32_t) length);
  _giza_put_bytes (bytes, text, length);
}

/**
 * Reads a string, which is "" after an error. One that does not fit is an error.
 */
void
_giza_read_text (giza_reader_t *reader, char *text, size_t size)
{
  const size_t length = _giza_read_32 (reader);
  const unsigned char *data = _giza_take (reader, length);

  text[0] = '\0';
  if (!data)
    return;
  if (length >= size || memchr (data, 0, length))
    {
      _giza_reject (reader, GIZA_SAVED_DAMAGED);
      return;
    }
  memcpy (text, data, length);
  text[length] = '\0';
}

static int
_giza_read_int (giza_reader_t *reader)
{
  return (int) (int32_t) _giza_read_32 (reader);
}

static void
_giza_put_rgb (giza_bytes_t *bytes, const double colour[3])
{
  int i;

  for (i = 0; i < 3; i++)
    _giza_put_real (bytes, colour[i]);
}

static void
_giza_read_rgb (giza_reader_t *reader, double colour[3])
{
  int i;

  for (i = 0; i < 3; i++)
    {
      colour[i] = _giza_read_real (reader);
      if (colour[i] < 0. || colour[i] > 1.)
        _giza_reject (reader, GIZA_SAVED_DAMAGED);
    }
}

/* The size and the colors of a page */
static void
_giza_put_paper (giza_bytes_t *bytes, const giza_screen_page_t *page)
{
  _giza_put_32 (bytes, (uint32_t) page->width);
  _giza_put_32 (bytes, (uint32_t) page->height);
  _giza_put_real (bytes, page->units_per_inch);
  _giza_put_rgb (bytes, page->background);
  _giza_put_rgb (bytes, page->foreground);
}

void
_giza_put_screen_page (giza_bytes_t *bytes, const giza_screen_page_t *page)
{
  _giza_put_paper (bytes, page);
  _giza_put_byte (bytes, page->has_plot);
}

/**
 * Whether a window can have a page of some size
 */
int
_giza_is_screen_size (int width, int height)
{
  return width >= 1 && width <= GIZA_MAX_SCREEN_SIDE && height >= 1
    && height <= GIZA_MAX_SCREEN_SIDE && width <= GIZA_MAX_SCREEN_PIXELS / height;
}

/* Reads the size and the colors of a page, which are those that a window can have */
static void
_giza_read_paper (giza_reader_t *reader, giza_screen_page_t *page)
{
  page->width = _giza_read_int (reader);
  page->height = _giza_read_int (reader);
  page->units_per_inch = _giza_read_real (reader);
  _giza_read_rgb (reader, page->background);
  _giza_read_rgb (reader, page->foreground);
  if (!_giza_is_screen_size (page->width, page->height) || page->units_per_inch <= 0.)
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
}

/**
 * Reads a page, whose size is one that a window can have
 */
void
_giza_read_screen_page (giza_reader_t *reader, giza_screen_page_t *page)
{
  _giza_read_paper (reader, page);
  page->has_plot = _giza_read_byte (reader, 1);
}

void
_giza_put_screen_size (giza_bytes_t *bytes, const giza_screen_size_t *size)
{
  _giza_put_32 (bytes, (uint32_t) size->width);
  _giza_put_32 (bytes, (uint32_t) size->height);
  _giza_put_32 (bytes, (uint32_t) size->window_width);
  _giza_put_32 (bytes, (uint32_t) size->window_height);
}

void
_giza_read_screen_size (giza_reader_t *reader, giza_screen_size_t *size)
{
  size->width = _giza_read_int (reader);
  size->height = _giza_read_int (reader);
  size->window_width = _giza_read_int (reader);
  size->window_height = _giza_read_int (reader);
  if (size->width < 1 || size->height < 1 || size->window_width < 1 || size->window_height < 1)
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
}

void
_giza_put_screen_request (giza_bytes_t *bytes, const giza_screen_request_t *request)
{
  giza_screen_page_t page;

  page.width = request->width;
  page.height = request->height;
  page.units_per_inch = request->units_per_inch;
  memcpy (page.background, request->background, sizeof (page.background));
  memcpy (page.foreground, request->foreground, sizeof (page.foreground));
  _giza_put_text (bytes, request->name);
  _giza_put_text (bytes, request->title);
  _giza_put_byte (bytes, request->is_private != 0);
  _giza_put_byte (bytes, request->append != 0);
  _giza_put_byte (bytes, (int) request->chosen);
  _giza_put_paper (bytes, &page);
}

void
_giza_read_screen_request (giza_reader_t *reader, giza_screen_request_t *request)
{
  giza_screen_page_t page;

  _giza_read_text (reader, request->name, sizeof (request->name));
  _giza_read_text (reader, request->title, sizeof (request->title));
  request->is_private = _giza_read_byte (reader, 1);
  request->append = _giza_read_byte (reader, 1);
  request->chosen = (unsigned int) _giza_read_byte (reader, GIZA_CHOSEN_ALL);
  _giza_read_paper (reader, &page);
  request->width = page.width;
  request->height = page.height;
  request->units_per_inch = page.units_per_inch;
  memcpy (request->background, page.background, sizeof (page.background));
  memcpy (request->foreground, page.foreground, sizeof (page.foreground));
}

void
_giza_put_screen_make (giza_bytes_t *bytes, const giza_screen_make_t *make)
{
  _giza_put_screen_request (bytes, &make->window);
  _giza_put_byte (bytes, make->has_position != 0);
  _giza_put_32 (bytes, (uint32_t) make->x);
  _giza_put_32 (bytes, (uint32_t) make->y);
  _giza_put_byte (bytes, make->is_iconic != 0);
}

void
_giza_read_screen_make (giza_reader_t *reader, giza_screen_make_t *make)
{
  _giza_read_screen_request (reader, &make->window);
  make->has_position = _giza_read_byte (reader, 1);
  make->x = _giza_read_int (reader);
  make->y = _giza_read_int (reader);
  make->is_iconic = _giza_read_byte (reader, 1);
}

void
_giza_put_screen_name (giza_bytes_t *bytes, const giza_screen_name_t *name)
{
  _giza_put_text (bytes, name->name);
  _giza_put_byte (bytes, name->is_private != 0);
  _giza_put_byte (bytes, name->is_closed != 0);
  _giza_put_32 (bytes, (uint32_t) name->nwaiting);
}

void
_giza_read_screen_name (giza_reader_t *reader, giza_screen_name_t *name)
{
  _giza_read_text (reader, name->name, sizeof (name->name));
  name->is_private = _giza_read_byte (reader, 1);
  name->is_closed = _giza_read_byte (reader, 1);
  name->nwaiting = _giza_read_int (reader);
}

void
_giza_put_cursor_request (giza_bytes_t *bytes, const giza_cursor_request_t *request)
{
  const giza_band_shape_t *shape = &request->shape;
  int i;

  _giza_put_byte (bytes, shape->mode);
  _giza_put_rgb (bytes, shape->colour);
  _giza_put_real (bytes, shape->line_width);
  _giza_put_byte (bytes, shape->ndashes);
  for (i = 0; i < shape->ndashes; i++)
    _giza_put_real (bytes, shape->dashes[i]);
  _giza_put_real (bytes, shape->dash_offset);
  _giza_put_byte (bytes, request->has_position != 0);
  _giza_put_real (bytes, request->x);
  _giza_put_real (bytes, request->y);
  _giza_put_byte (bytes, request->only_clicks != 0);
  _giza_put_32 (bytes, (uint32_t) shape->nanchors);
  for (i = 0; i < shape->nanchors; i++)
    {
      _giza_put_real (bytes, shape->x[i]);
      _giza_put_real (bytes, shape->y[i]);
    }
}

/* Reads a place that a band can have */
static double
_giza_read_place (giza_reader_t *reader)
{
  const double place = _giza_read_real (reader);

  if (!_giza_is_sound_place (place))
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  return place;
}

/**
 * Reads what a program waits for. The anchor points are in memory of their own, which there can
 * be also after an error.
 */
void
_giza_read_cursor_request (giza_reader_t *reader, giza_cursor_request_t *request)
{
  giza_band_shape_t *shape = &request->shape;
  double *x, *y, length = 0.;
  size_t n, i;

  memset (request, 0, sizeof (*request));
  shape->mode = _giza_read_byte (reader, GIZA_MAX_BAND_MODES);
  _giza_read_rgb (reader, shape->colour);
  shape->line_width = _giza_read_place (reader);
  shape->ndashes = _giza_read_byte (reader, GIZA_MAX_DASHES);
  for (i = 0; i < (size_t) shape->ndashes; i++)
    {
      shape->dashes[i] = _giza_read_place (reader);
      length += shape->dashes[i];
      if (shape->dashes[i] < 0.)
        _giza_reject (reader, GIZA_SAVED_DAMAGED);
    }
  shape->dash_offset = _giza_read_place (reader);
  if (shape->line_width < 0. || (shape->ndashes > 0 && !(length > 0.)))
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  request->has_position = _giza_read_byte (reader, 1);
  request->x = _giza_read_place (reader);
  request->y = _giza_read_place (reader);
  request->only_clicks = _giza_read_byte (reader, 1);

  n = _giza_read_32 (reader);
  if (n > reader->left / 16)
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  if (n == 0 || reader->error)
    return;
  x = malloc (2 * n * sizeof (*x));
  if (!x)
    {
      _giza_reject (reader, GIZA_SAVED_NO_MEMORY);
      return;
    }
  y = x + n;
  for (i = 0; i < n; i++)
    {
      x[i] = _giza_read_place (reader);
      y[i] = _giza_read_place (reader);
    }
  shape->nanchors = (int) n;
  shape->x = x;
  shape->y = y;
}

void
_giza_free_cursor_request (giza_cursor_request_t *request)
{
  free ((double *) request->shape.x);
  request->shape.x = request->shape.y = NULL;
}

void
_giza_put_screen_key (giza_bytes_t *bytes, const giza_screen_key_t *key)
{
  _giza_put_real (bytes, key->x);
  _giza_put_real (bytes, key->y);
  _giza_put_byte (bytes, key->key);
}

void
_giza_read_screen_key (giza_reader_t *reader, giza_screen_key_t *key)
{
  key->x = _giza_read_real (reader);
  key->y = _giza_read_real (reader);
  key->key = _giza_read_byte (reader, 255);
}

void
_giza_put_screen_event (giza_bytes_t *bytes, const giza_screen_event_t *event)
{
  _giza_put_text (bytes, event->name);
  _giza_put_byte (bytes, (int) event->kind);
  _giza_put_32 (bytes, (uint32_t) event->code);
  _giza_put_32 (bytes, (uint32_t) event->modifiers);
  _giza_put_text (bytes, event->text);
  _giza_put_real (bytes, event->x);
  _giza_put_real (bytes, event->y);
  _giza_put_32 (bytes, (uint32_t) event->width);
  _giza_put_32 (bytes, (uint32_t) event->height);
  _giza_put_byte (bytes, event->is_queued != 0);
}

void
_giza_read_screen_event (giza_reader_t *reader, giza_screen_event_t *event)
{
  _giza_read_text (reader, event->name, sizeof (event->name));
  event->kind = (giza_screen_event_kind_t) _giza_read_byte (reader, GIZA_EVENT_REFUSE);
  event->code = _giza_read_int (reader);
  event->modifiers = _giza_read_int (reader);
  _giza_read_text (reader, event->text, sizeof (event->text));
  event->x = _giza_read_real (reader);
  event->y = _giza_read_real (reader);
  event->width = _giza_read_int (reader);
  event->height = _giza_read_int (reader);
  event->is_queued = _giza_read_byte (reader, 1);
  if (event->kind < GIZA_EVENT_KEY
      || (event->kind == GIZA_EVENT_RESIZE
          && !_giza_is_screen_size (event->width, event->height)))
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
}

/*************************************************************
 *
 *  Sockets
 *
 *************************************************************/

/**
 * Seconds of a clock that only goes on
 */
double
_giza_seconds (void)
{
  struct timespec now;

  clock_gettime (CLOCK_MONOTONIC, &now);
  return (double) now.tv_sec + 1.e-9 * (double) now.tv_nsec;
}

/**
 * Sets a socket not to wait, not to stay open in another program that this one starts, and
 * not to cause SIGPIPE. Returns nonzero if that fails.
 */
int
_giza_prepare_socket (int fd)
{
#ifdef SO_NOSIGPIPE
  const int yes = 1;

  if (setsockopt (fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof (yes)) != 0)
    return 1;
#endif
  return fcntl (fd, F_SETFD, FD_CLOEXEC) != 0 || fcntl (fd, F_SETFL, O_NONBLOCK) != 0;
}

/**
 * Whether the program at the other end of a connection belongs to the user of this one.
 * Returns 1 if it does, 0 if it does not, and -1 if the system does not say, which is so if
 * the other end is closed.
 */
int
_giza_is_same_user (int fd)
{
#ifdef HAVE_GETPEEREID
  uid_t user;
  gid_t group;

  if (getpeereid (fd, &user, &group) != 0)
    return -1;
  return user == geteuid ();
#else
  struct ucred who;
  socklen_t size = sizeof (who);

  if (getsockopt (fd, SOL_SOCKET, SO_PEERCRED, &who, &size) != 0 || size != sizeof (who))
    return -1;
  return who.uid == geteuid ();
#endif
}

/**
 * Whether there can be a message of some type with contents of some length
 */
int
_giza_is_sound_message (uint32_t type, size_t length)
{
  giza_costs_t costs;
  size_t left;

  switch (type)
    {
    case GIZA_MESSAGE_STEPS:
      left = length - MIN (length, LIST_HEADER);
      _giza_start_costs (&costs, left);
      return _giza_costs_are_fine (&costs, 1, left);
    case GIZA_MESSAGE_NAMES:
      return length <= MAX_NAMES;
    case GIZA_MESSAGE_PNG:
      return length <= MAX_PNG;
    default:
      return length <= MAX_SHORT
        && ((type >= GIZA_MESSAGE_HELLO && type <= GIZA_MESSAGE_MEASURE)
            || (type >= GIZA_MESSAGE_WELCOME && type <= GIZA_MESSAGE_MADE));
    }
}

/* Reads up to some bytes, and returns their number in the last argument */
static giza_socket_status_t
_giza_read_bytes (int fd, unsigned char *data, size_t length, size_t *n)
{
  ssize_t result;

  *n = 0;
  do
    result = recv (fd, data, length, 0);
  while (result < 0 && errno == EINTR);

  if (result > 0)
    {
      *n = (size_t) result;
      return GIZA_SOCKET_FINE;
    }
  if (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
    return GIZA_SOCKET_WAIT;
  return GIZA_SOCKET_ENDED;
}

/**
 * Goes on to read a message that has begun, or an empty one. FINE is for a complete one, and
 * WAIT if there is more to come.
 */
giza_socket_status_t
_giza_message_read (int fd, giza_message_t *message)
{
  giza_socket_status_t status;
  size_t n, wanted;

  while (message->nheader < GIZA_MESSAGE_HEADER)
    {
      status = _giza_read_bytes (fd, message->header + message->nheader,
                                 GIZA_MESSAGE_HEADER - message->nheader, &n);
      if (status != GIZA_SOCKET_FINE)
        return status;
      message->nheader += n;
      if (message->nheader == GIZA_MESSAGE_HEADER)
        {
          message->type = _giza_get_32 (message->header);
          message->length = _giza_get_32 (message->header + 4);
          if (!_giza_is_sound_message (message->type, message->length))
            return GIZA_SOCKET_BAD;
        }
    }

  wanted = MIN (message->length - message->contents.length, MAX_READ);
  if (wanted > 0)
    {
      if (!_giza_reserve (&message->contents, wanted))
        return GIZA_SOCKET_NO_MEMORY;
      status = _giza_read_bytes (fd, message->contents.data + message->contents.length, wanted,
                                 &n);
      if (status != GIZA_SOCKET_FINE)
        return status;
      message->contents.length += n;
    }
  return message->contents.length == message->length ? GIZA_SOCKET_FINE : GIZA_SOCKET_WAIT;
}

/**
 * Writes what there is room for of some bytes, from the number on that have been written, and
 * adds to that. FINE is for all of them.
 */
giza_socket_status_t
_giza_write_bytes (int fd, const unsigned char *data, size_t length, size_t *written)
{
  while (*written < length)
    {
      const ssize_t n = send (fd, data + *written, length - *written, MSG_NOSIGNAL);

      if (n >= 0)
        *written += (size_t) n;
      else if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS)
        return GIZA_SOCKET_WAIT;
      else if (errno != EINTR)
        return GIZA_SOCKET_ENDED;
    }
  return GIZA_SOCKET_FINE;
}

/**
 * Waits until something can be read or written, or a time has come. Without a time, which is
 * 0 then, it waits for as long as it takes. An end of the connection counts as something.
 */
giza_socket_status_t
_giza_wait_for_socket (int fd, short events, double until)
{
  struct pollfd waiting;
  int n;

  do
    {
      const double left = until > 0. ? MAX (0., until - _giza_seconds ()) : -1.;

      waiting.fd = fd;
      waiting.events = events;
      waiting.revents = 0;
      n = poll (&waiting, 1, left < 0. ? -1 : (int) MIN (1000. * left + 1., 1.e6));
      if (n == 0 && until > 0. && _giza_seconds () >= until)
        return GIZA_SOCKET_SLOW;
    }
  while (n == 0 || (n < 0 && (errno == EINTR || errno == EAGAIN)));
  return n > 0 ? GIZA_SOCKET_FINE : GIZA_SOCKET_ENDED;
}

/**
 * Puts what is before the contents of a message
 */
void
_giza_start_message (giza_bytes_t *bytes, giza_message_type_t type, size_t length)
{
  _giza_put_32 (bytes, (uint32_t) type);
  _giza_put_32 (bytes, (uint32_t) length);
}

/* Writes all of some bytes */
static giza_socket_status_t
_giza_send_bytes (int fd, const unsigned char *data, size_t length, double until)
{
  giza_socket_status_t status;
  size_t written = 0;

  while ((status = _giza_write_bytes (fd, data, length, &written)) == GIZA_SOCKET_WAIT)
    {
      status = _giza_wait_for_socket (fd, POLLOUT, until);
      if (status != GIZA_SOCKET_FINE)
        break;
    }
  return status;
}

/**
 * Sends a message, and waits until all of it has gone, which can take until the other program
 * has read earlier ones. The contents can be NULL if there are none. If it gives up at a time,
 * which is not 0 then, nothing more can be sent, as a part of the message can have gone.
 */
giza_socket_status_t
_giza_message_send (int fd, giza_message_type_t type, const giza_bytes_t *contents, double until)
{
  const size_t length = contents ? contents->length : 0;
  unsigned char header[GIZA_MESSAGE_HEADER];
  giza_socket_status_t status;

  if (contents && contents->failed)
    return GIZA_SOCKET_NO_MEMORY;
  if (!_giza_is_sound_message ((uint32_t) type, length))
    return GIZA_SOCKET_BAD;

  _giza_set_32 (header, (uint32_t) type);
  _giza_set_32 (header + 4, (uint32_t) length);
  status = _giza_send_bytes (fd, header, sizeof (header), until);
  if (status == GIZA_SOCKET_FINE && length > 0)
    status = _giza_send_bytes (fd, contents->data, length, until);
  return status;
}

/**
 * Waits for a message, which is empty after an error
 */
giza_socket_status_t
_giza_message_receive (int fd, giza_message_t *message, double until)
{
  giza_socket_status_t status;

  _giza_message_free (message);
  while ((status = _giza_message_read (fd, message)) == GIZA_SOCKET_WAIT)
    {
      status = _giza_wait_for_socket (fd, POLLIN, until);
      if (status != GIZA_SOCKET_FINE)
        break;
    }
  if (status != GIZA_SOCKET_FINE)
    _giza_message_free (message);
  return status;
}

void
_giza_message_free (giza_message_t *message)
{
  free (message->contents.data);
  memset (message, 0, sizeof (*message));
}

/**
 * A reader for the contents of a message
 */
giza_reader_t
_giza_message_contents (const giza_message_t *message)
{
  const giza_reader_t reader = { message->contents.data, message->contents.length, 0 };

  return reader;
}
