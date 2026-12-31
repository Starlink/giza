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
 * Messages between a program that draws in a window and the one that shows it, giza-window.
 * They are on the same machine, or ssh connects their two machines, and belong to the same user.
 */
#ifndef GIZA_SCREEN_PROTOCOL_PRIVATE_H
#define GIZA_SCREEN_PROTOCOL_PRIVATE_H

#include "giza-band-private.h"
#include "giza-drawing-file-private.h"
#include <stddef.h>
#include <stdint.h>

/* Changes with any change of a message, and with the format of the list of what is drawn, which
 * STEPS has.
 *
 * From the first release of giza with giza-window on, a giza-window with a new number still works
 * with the programs of older releases: it answers a HELLO that has the number of a released
 * version with that number, and serves the program as that version does. */
#define GIZA_SCREEN_PROTOCOL 4

/* What a program gets from the library or the window program if the other one has another
 * protocol. The window program goes on when its windows are closed. */
#define GIZA_OTHER_VERSION                                              \
  "The window program that is running is from another version of giza. " \
  "This ends it and closes all windows with their plots: giza-window stop"

/* A message is its type, the number of bytes of its contents, both 32 bits with the lowest
 * byte first, and its contents. A program sends HELLO first and waits for an answer to each
 * message but STEPS and CANCEL. One connection is one open device.
 *
 * HELLO, WELCOME, STOP, DONE and FAILED are the same in every version, so that a program of
 * another version can be stopped. */
typedef enum {
  GIZA_MESSAGE_HELLO = 1,    /* version */
  GIZA_MESSAGE_OPEN,         /* giza_screen_request_t: opens or finds a window */
  GIZA_MESSAGE_STEPS,        /* a list of one page, which is added */
  GIZA_MESSAGE_PAGE,         /* width, height: clears the window, and gives it that page */
  GIZA_MESSAGE_CURSOR,       /* giza_cursor_request_t: KEY comes when the user has done something */
  GIZA_MESSAGE_CLOSE,        /* answered when all steps are painted */
  GIZA_MESSAGE_MAKE,         /* giza_screen_make_t: an error if there is such a window */
  GIZA_MESSAGE_DESTROY,      /* name */
  GIZA_MESSAGE_LIST,
  GIZA_MESSAGE_STOP,         /* answered when another window program can start */
  GIZA_MESSAGE_PICTURE,      /* for tests: name, or "" for that of the connection */
  GIZA_MESSAGE_EVENT,        /* for tests: giza_screen_event_t */
  GIZA_MESSAGE_CANCEL,       /* KEY comes at once, if it has not come yet */
  GIZA_MESSAGE_MEASURE,      /* width, height of a page: how large it is on the screen */
  GIZA_MESSAGE_WELCOME = 101,   /* version */
  GIZA_MESSAGE_OPENED,       /* giza_screen_page_t */
  GIZA_MESSAGE_DONE,
  GIZA_MESSAGE_KEY,          /* giza_screen_key_t */
  GIZA_MESSAGE_NAMES,        /* giza_screen_name_t for each window */
  GIZA_MESSAGE_PNG,          /* the painted picture as a file */
  GIZA_MESSAGE_FAILED,       /* a sentence for the user, and a byte that is 1 if the connection
                              * ends after this */
  GIZA_MESSAGE_MEASURED,     /* giza_screen_size_t; FAILED if the user has closed the window */
  GIZA_MESSAGE_MADE          /* lines for the user about defaults that cannot be used, or "" */
} giza_message_type_t;

/* The bytes before the contents */
#define GIZA_MESSAGE_HEADER 8

/* The most pixels along a side of a page, and in all of it. The picture of a window can have
 * twice as many along a side, which is about what cairo can have, and 4 bytes for each. */
#define GIZA_MAX_SCREEN_SIDE 16000
#define GIZA_MAX_SCREEN_PIXELS 67108864

/* What of a new window the user or the program has chosen. The rest of a request is what the window
 * has if the user has no default for it in a file. A title is chosen if it is not "". */
#define GIZA_CHOSEN_WIDTH 1
#define GIZA_CHOSEN_HEIGHT 2
#define GIZA_CHOSEN_BACKGROUND 4
#define GIZA_CHOSEN_FOREGROUND 8
#define GIZA_CHOSEN_ALL 15

typedef struct {
  char name[GIZA_MAX_DEVSTRING];      /* "" with is_private */
  int is_private;                     /* the window goes when the connection ends */
  int append;                         /* what is there stays */
  int width, height;                  /* of a new window's page, in pixels */
  double units_per_inch;
  double background[3], foreground[3]; /* of a new window */
  char title[GIZA_MAX_DEVSTRING];     /* "" for the name */
  unsigned int chosen;                /* a sum of those above */
} giza_screen_request_t;

typedef struct {                      /* what OPENED says */
  int width, height;
  double units_per_inch;
  double background[3], foreground[3];
  int has_plot;                       /* there is something on the page */
} giza_screen_page_t;

typedef struct {                      /* what MEASURED says */
  int width, height;                  /* of the page without margins, in pixels of the screen */
  int window_width, window_height;    /* in units of the page, of which one can be more pixels */
} giza_screen_size_t;

typedef struct {
  giza_screen_request_t window;
  int has_position, x, y;             /* of its upper left corner on the screen */
  int is_iconic;
} giza_screen_make_t;

typedef struct {
  char name[GIZA_MAX_DEVSTRING];
  int is_private;
  int is_closed;                      /* by the user, and it has its drawing */
  int nwaiting;                       /* the programs that wait for its cursor */
} giza_screen_name_t;

/* What a program waits for. All places are in units of the page. */
typedef struct {
  giza_band_shape_t shape;            /* without its size, which is that of the page */
  int has_position;                   /* the cursor starts at (x, y), and not where it is */
  double x, y;
  int only_clicks;                    /* there is no band, and a key is not an answer */
} giza_cursor_request_t;

typedef struct {
  double x, y;                        /* where the cursor is */
  int key;                            /* a character, or 0 if there is no cursor any more */
} giza_screen_key_t;

typedef enum {
  GIZA_EVENT_KEY = 1,
  GIZA_EVENT_BUTTON,
  GIZA_EVENT_MOVE,
  GIZA_EVENT_RESIZE,
  GIZA_EVENT_CLOSE,
  GIZA_EVENT_DRAG,                    /* of the edge of the window, which has the user's turn for
                                         some milliseconds, and ends with the same size */
  GIZA_EVENT_HIDE,                    /* of all windows at once, as macOS hides a program */
  GIZA_EVENT_FULL_SCREEN,             /* the window takes the whole screen */
  GIZA_EVENT_REFUSE                   /* the screen refuses the next pictures of all windows, a
                                         number of them */
} giza_screen_event_kind_t;

typedef struct {
  char name[GIZA_MAX_DEVSTRING];      /* of the window, or "" for that of the connection */
  giza_screen_event_kind_t kind;
  int code;                           /* SDL's of the key, the number of the button, the
                                         milliseconds, or the number of pictures */
  int modifiers;                      /* SDL's of the keys that are held */
  char text[8];                       /* what the key writes, or "" */
  double x, y;                        /* where the pointer is in the window */
  int width, height;                  /* the new size of the window */
  int is_queued;                      /* it waits for the user's turn, and is answered before */
} giza_screen_event_t;

/* The contents of messages, as they are put into bytes and read again. What cannot be read
 * leaves an error in the reader. */
void _giza_put_text (giza_bytes_t *bytes, const char *text);
void _giza_read_text (giza_reader_t *reader, char *text, size_t size);
void _giza_put_screen_request (giza_bytes_t *bytes, const giza_screen_request_t *request);
void _giza_read_screen_request (giza_reader_t *reader, giza_screen_request_t *request);
void _giza_put_screen_page (giza_bytes_t *bytes, const giza_screen_page_t *page);
void _giza_read_screen_page (giza_reader_t *reader, giza_screen_page_t *page);
void _giza_put_screen_size (giza_bytes_t *bytes, const giza_screen_size_t *size);
void _giza_read_screen_size (giza_reader_t *reader, giza_screen_size_t *size);
void _giza_put_screen_make (giza_bytes_t *bytes, const giza_screen_make_t *make);
void _giza_read_screen_make (giza_reader_t *reader, giza_screen_make_t *make);
void _giza_put_screen_name (giza_bytes_t *bytes, const giza_screen_name_t *name);
void _giza_read_screen_name (giza_reader_t *reader, giza_screen_name_t *name);
void _giza_put_cursor_request (giza_bytes_t *bytes, const giza_cursor_request_t *request);
void _giza_read_cursor_request (giza_reader_t *reader, giza_cursor_request_t *request);
void _giza_free_cursor_request (giza_cursor_request_t *request);    /* after it was read */
void _giza_put_screen_key (giza_bytes_t *bytes, const giza_screen_key_t *key);
void _giza_read_screen_key (giza_reader_t *reader, giza_screen_key_t *key);
void _giza_put_screen_event (giza_bytes_t *bytes, const giza_screen_event_t *event);
void _giza_read_screen_event (giza_reader_t *reader, giza_screen_event_t *event);

/* What the functions about sockets return. They do not wait for longer than they say, go on
 * after a signal, and never cause SIGPIPE. */
typedef enum {
  GIZA_SOCKET_FINE = 0,
  GIZA_SOCKET_WAIT,          /* there is nothing to read, or no room to write, at present */
  GIZA_SOCKET_ENDED,         /* the program at the other end has ended or closed it */
  GIZA_SOCKET_SLOW,          /* nothing came in the time that there was */
  GIZA_SOCKET_BAD,           /* what came is not a message, or a longer one than there can be */
  GIZA_SOCKET_NO_MEMORY
} giza_socket_status_t;

/* A message, or what has been read of it so far. It is empty if all of it is 0. */
typedef struct {
  unsigned char header[GIZA_MESSAGE_HEADER];
  size_t nheader;            /* the bytes of the header that have been read */
  uint32_t type;             /* the type and the length are known with the whole header */
  size_t length;
  giza_bytes_t contents;     /* memory for them is only asked for as they come */
} giza_message_t;

double _giza_seconds (void);           /* of a clock that nobody sets */
int  _giza_prepare_socket (int fd);    /* every socket, before it is used; nonzero if it fails */
int  _giza_is_same_user (int fd);      /* at the other end; -1 if it has none any more */
int  _giza_is_sound_message (uint32_t type, size_t length);
int  _giza_is_screen_size (int width, int height);

/* These do not wait. The first reads no more than one message, and some of a long one. */
giza_socket_status_t _giza_message_read (int fd, giza_message_t *message);
giza_socket_status_t _giza_write_bytes (int fd, const unsigned char *data, size_t length,
                                        size_t *written);   /* counts what it writes */

/* These wait until the message is complete, but give up at a time of _giza_seconds, or never if
 * that is 0. The second frees what the message has before. */
giza_socket_status_t _giza_message_send (int fd, giza_message_type_t type,
                                         const giza_bytes_t *contents,   /* can be NULL */
                                         double until);
giza_socket_status_t _giza_message_receive (int fd, giza_message_t *message, double until);
giza_socket_status_t _giza_wait_for_socket (int fd, short events, double until);

void _giza_start_message (giza_bytes_t *bytes, giza_message_type_t type, size_t length);
void _giza_message_free (giza_message_t *message);   /* leaves it empty */
giza_reader_t _giza_message_contents (const giza_message_t *message);

#endif
