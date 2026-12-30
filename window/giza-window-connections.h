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
 * The connections of the programs that draw in windows, which a thread of its own serves, and what
 * that thread shares with the main thread
 */

#ifndef GIZA_WINDOW_CONNECTIONS_H
#define GIZA_WINDOW_CONNECTIONS_H

#include "giza-screen-connect-private.h"
#include "giza-window-server.h"
#include <pthread.h>
#include <sys/types.h>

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
  int had_cursor;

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
  size_t most_bytes;                   /* that the steps of a window can take */
  pthread_t thread;

  /* for the thread of the sockets */
  int listener;
  giza_connection_t *connections;
  int nconnections;
  int most_connections;                /* less than MAX_CONNECTIONS if the system allows less */

  /* for the main thread */
  giza_shown_t *windows;
  int is_dragged;                      /* the user drags the edge of a window */
  int has_shown;                       /* the screen has had a picture */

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

/* These are called by both threads */
void _giza_ring (giza_server_t *server);
void _giza_answer (giza_server_t *server, giza_connection_t *connection,
                   giza_message_type_t type, const giza_bytes_t *contents, int is_last);
void _giza_refuse (giza_server_t *server, giza_connection_t *connection, int is_last,
                   const char *format, ...);

/* These are for the start and the end of the server. The first two return nonzero with an errno
 * if they fail. */
int  _giza_listen (giza_server_t *server);
int  _giza_start_thread (giza_server_t *server);
int  _giza_most_connections (void);
void _giza_give_up_socket (giza_server_t *server);

#endif
