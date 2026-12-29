/* giza - a scientific plotting library built on cairo
 *
 * The window program: that programs find it or start it, that their windows stay, and that
 * none of them waits for one that is stuck, or for a program that has ended.
 *
 * No window is shown, as SDL has its dummy driver. Some of the programs are this one again,
 * with arguments. The window program is started through a script that writes down its process
 * id, so that this test knows how many there were, and stops those that are left.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-screen-connect-private.h"

#include <errno.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>

#define WIDTH 780
#define HEIGHT 512
#define UNITS_PER_INCH 85.

/* Lines go across the page, on every third row of pixels */
#define FIRST_ROW 2
#define ROWS_PER_LINE 3
#define PROCESSES 8
#define LINES 20

/* Seconds after which the test gives up, and the most that a program has to wait for another
 * one that has ended */
#define MAX_SECONDS 100
#define SOON 2.

#define MAX_STARTS 200

static const double black[3] = { 0., 0., 0. }, white[3] = { 1., 1., 1. };

static char *self;                   /* this program */
static char directory[64];           /* that of the sockets */
static char starts_file[80];
static pid_t started[MAX_STARTS];    /* the window programs so far, or 0 for one that ended */
static volatile sig_atomic_t nstarted;
static pid_t others[20];             /* this program with arguments, until it is waited for */
static double start_time;

/*************************************************************
 *
 *  Programs
 *
 *************************************************************/

static void
pause_for (double seconds)
{
  struct timespec time;

  time.tv_sec = (time_t) seconds;
  time.tv_nsec = (long) (1.e9 * (seconds - (double) time.tv_sec));
  while (nanosleep (&time, &time) != 0 && errno == EINTR)
    ;
}

/* The number of window programs that have been started. This can be called for a signal. */
static int
count_starts (void)
{
  const int fd = open (starts_file, O_RDONLY);
  pid_t process = 0;
  int n = 0;
  char c;

  while (fd >= 0 && n < MAX_STARTS && read (fd, &c, 1) == 1)
    if (c != '\n')
      process = 10 * process + (c - '0');
    else
      {
        if (n == nstarted)
          {
            started[n] = process;
            nstarted = n + 1;
          }
        process = 0;
        n++;
      }
  if (fd >= 0)
    close (fd);
  return nstarted;
}

/* The last window program, or 0 if it has ended */
static pid_t
last_started (void)
{
  return count_starts () > 0 ? started[nstarted - 1] : 0;
}

/* Sends a signal to a process, or 0 to know whether it is there. Numbers that are not those of
 * a process have a meaning for the system: all processes of the test, or of the user. */
static int
send_signal (pid_t process, int signal_number)
{
  return process > 0 && kill (process, signal_number) == 0;
}

/* Whether a window program ends in some seconds. Its number can be that of another process
 * later. */
static int
ends_within (pid_t process, double seconds)
{
  const double until = _giza_seconds () + seconds;
  int i;

  if (process == 0)
    return 1;
  while (send_signal (process, 0))
    {
      if (_giza_seconds () > until)
        return 0;
      pause_for (0.01);
    }
  for (i = 0; i < nstarted; i++)
    if (started[i] == process)
      started[i] = 0;
  return errno == ESRCH;
}

static int
ends_soon (pid_t process)
{
  return ends_within (process, SOON);
}

/* Stops what has not ended, also for a signal */
static void
stop_all (void)
{
  const int n = count_starts ();
  size_t i;

  for (i = 0; i < (size_t) n; i++)
    send_signal (started[i], SIGKILL);
  for (i = 0; i < sizeof (others) / sizeof (others[0]); i++)
    send_signal (others[i], SIGKILL);
}

/* Called now and then. In some of the checks it also interrupts what the library waits for. */
static void
watch (int signal_number)
{
  static const char late[] = "test-window-server: too much time\n";
  static const char killed[] = "test-window-server: ended by a signal\n";
  const char *message = signal_number == SIGALRM ? late : killed;

  if (signal_number == SIGALRM && _giza_seconds () < start_time + MAX_SECONDS)
    return;
  stop_all ();
  if (write (STDERR_FILENO, message, strlen (message)) < 0)
    _exit (2);
  _exit (1);
}

static void
set_interruptions (int often)
{
  const struct itimerval times = {
    { often ? 0 : 1, often ? 2000 : 0 }, { often ? 0 : 1, often ? 2000 : 0 }
  };
  struct sigaction action;

  memset (&action, 0, sizeof (action));
  action.sa_handler = watch;
  action.sa_flags = often ? 0 : SA_RESTART;
  CHECK (sigaction (SIGALRM, &action, NULL) == 0);
  CHECK (setitimer (ITIMER_REAL, &times, NULL) == 0);
}

/* Starts a program, with its output in a file if there is a name for that */
static pid_t
start (const char *program, const char *const *arguments, const char *output)
{
  const char *all[20] = { program };
  const pid_t process = (fflush (NULL), fork ());
  int i;

  if (process < 0)
    {
      perror ("fork");
      stop_all ();
      exit (1);
    }
  if (process != 0)
    {
      for (i = 0; others[i] > 0; i++)
        ;
      others[i] = process;
      return process;
    }
  for (i = 0; i < 18 && arguments[i]; i++)
    all[i + 1] = arguments[i];
  if (output)
    {
      const int fd = open (output, O_WRONLY | O_CREAT | O_TRUNC, 0600);

      dup2 (fd, STDOUT_FILENO);
      dup2 (fd, STDERR_FILENO);
      close (fd);
    }
  execv (program, (char *const *) all);
  _exit (127);
}

/* The status that a process ends with */
static int
wait_for (pid_t process)
{
  int status = 0;
  size_t i;

  while (waitpid (process, &status, 0) < 0)
    if (errno != EINTR)
      return -1;
  for (i = 0; i < sizeof (others) / sizeof (others[0]); i++)
    if (others[i] == process)
      others[i] = 0;
  return WIFEXITED (status) ? WEXITSTATUS (status) : -WTERMSIG (status);
}

/* A command of the window program: its status, and what it writes, which the caller frees */
static int
command (char **output, const char *const *arguments)
{
  char name[100];
  int status;

  snprintf (name, sizeof (name), "%s/output", directory);
  status = wait_for (start (WINDOW_PROGRAM, arguments, name));
  *output = slurp (name);
  return status;
}

#define COMMAND(output, ...) \
  command (&output, (const char *const[]) { __VA_ARGS__, NULL })

/* The same if only the status matters, and a text that has to be in what it writes */
static int
command_says (int status, const char *text, const char *const *arguments)
{
  char *output;
  int good = command (&output, arguments) == status && output && strstr (output, text);

  if (!good)
    fprintf (stderr, "giza-window %s says: %s\n", arguments[0], output ? output : "nothing");
  free (output);
  return good;
}

#define SAYS(status, text, ...) \
  command_says (status, text, (const char *const[]) { __VA_ARGS__, NULL })

static void
stop_program (void)
{
  CHECK (SAYS (0, "", "stop"));
  CHECK (ends_soon (last_started ()));
}

/*************************************************************
 *
 *  Drawing
 *
 *************************************************************/

static giza_screen_request_t
request_for (const char *name, int append)
{
  giza_screen_request_t request;

  memset (&request, 0, sizeof (request));
  snprintf (request.name, sizeof (request.name), "%s", name);
  request.is_private = !name[0];
  request.append = append;
  request.width = WIDTH;
  request.height = HEIGHT;
  request.units_per_inch = UNITS_PER_INCH;
  memcpy (request.background, black, sizeof (black));
  memcpy (request.foreground, white, sizeof (white));
  return request;
}

static giza_screen_t *
open_window (const char *name, int append)
{
  const giza_screen_request_t request = request_for (name, append);
  giza_screen_page_t page;
  giza_screen_t *screen = _giza_screen_open (&request, &page);

  if (!screen)
    fprintf (stderr, "%s cannot be opened: %s\n", name, _giza_screen_error ());
  return screen;
}

/* A white line across the page */
static giza_drawing_t *
make_line (int number)
{
  giza_drawing_t *drawing = _giza_drawing_create (0);
  giza_step_t step;
  cairo_path_data_t *data = calloc (4, sizeof (*data));
  const double y = FIRST_ROW + ROWS_PER_LINE * number + 0.5;

  memset (&step, 0, sizeof (step));
  step.kind = GIZA_STEP_LINE;
  step.pen = calloc (1, sizeof (*step.pen));
  step.pen->references = 1;
  step.pen->colour_index = 1;
  step.pen->colour[0] = step.pen->colour[1] = step.pen->colour[2] = step.pen->colour[3] = 1.;
  step.pen->op = CAIRO_OPERATOR_OVER;
  step.pen->clip.x2 = WIDTH;
  step.pen->clip.y2 = HEIGHT;
  cairo_matrix_init_identity (&step.pen->matrix);
  step.pen->line_width = 1.;
  step.pen->cap = CAIRO_LINE_CAP_ROUND;
  step.pen->join = CAIRO_LINE_JOIN_ROUND;
  step.pen->miter_limit = 10.;
  data[0].header.type = CAIRO_PATH_MOVE_TO;
  data[2].header.type = CAIRO_PATH_LINE_TO;
  data[0].header.length = data[2].header.length = 2;
  data[1].point.y = data[3].point.y = y;
  data[3].point.x = WIDTH;
  step.path = calloc (1, sizeof (*step.path));
  step.path->references = 1;
  step.path->cairo.data = data;
  step.path->cairo.num_data = step.path->size = 4;
  step.path->last = 2;
  CHECK (_giza_drawing_add (drawing, step));
  return drawing;
}

/* Lines that have a place on the page */
#define NLINES 20

/* Sends lines one by one, and returns whether all of them were sent */
static int
send_lines (giza_screen_t *screen, int first, int n)
{
  int i, sent = 0;

  for (i = 0; i < n; i++)
    {
      giza_drawing_t *line = make_line (first + i);

      sent += _giza_screen_send (screen, line, WIDTH / UNITS_PER_INCH,
                                 HEIGHT / UNITS_PER_INCH) == 0;
      _giza_drawing_destroy (line);
    }
  return sent == n;
}

/* Draws lines in a window as a program does. Returns 0 if everything went well. */
static int
draw (const char *name, int append, int first, int n)
{
  giza_screen_t *screen = open_window (name, append);

  if (!screen || !send_lines (screen, first, n))
    return 1;
  if (_giza_screen_close (screen) == 0)
    return 0;
  fprintf (stderr, "%s cannot be closed: %s\n", name, _giza_screen_error ());
  return 1;
}

/* What a message about a window has */
static giza_bytes_t
name_contents (const char *name)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };

  _giza_put_text (&contents, name);
  return contents;
}

static cairo_status_t
read_picture (void *closure, unsigned char *data, unsigned int length)
{
  giza_reader_t *reader = closure;
  const unsigned char *part = _giza_take (reader, length);

  if (!part)
    return CAIRO_STATUS_READ_ERROR;
  memcpy (data, part, length);
  return CAIRO_STATUS_SUCCESS;
}

/* The picture of a window, which the caller destroys, or NULL */
static cairo_surface_t *
get_picture (const char *name)
{
  giza_bytes_t contents = name_contents (name);
  cairo_surface_t *picture = NULL;
  giza_message_t answer;
  giza_reader_t reader;
  const int fd = _giza_screen_connect (NULL, 0);

  if (fd >= 0 && _giza_screen_ask (fd, GIZA_MESSAGE_PICTURE, &contents, GIZA_MESSAGE_PNG,
                                   &answer) == 0)
    {
      reader = _giza_message_contents (&answer);
      picture = cairo_image_surface_create_from_png_stream (read_picture, &reader);
      CHECK (cairo_surface_status (picture) == CAIRO_STATUS_SUCCESS);
      _giza_message_free (&answer);
    }
  else
    fprintf (stderr, "There is no picture of %s: %s\n", name, _giza_screen_error ());
  if (fd >= 0)
    close (fd);
  free (contents.data);
  return picture;
}

static uint32_t
pixel (cairo_surface_t *picture, int x, int y)
{
  uint32_t value;

  memcpy (&value, cairo_image_surface_get_data (picture)
          + y * cairo_image_surface_get_stride (picture) + 4 * x, 4);
  return value & 0xffffff;
}

/* The number of lines in a window, or -1 if there is no such window or anything else in it */
static int
count_lines (const char *name)
{
  cairo_surface_t *picture = get_picture (name);
  int y, n = 0;

  if (!picture)
    return -1;
  for (y = 0; y < cairo_image_surface_get_height (picture) && n >= 0; y++)
    {
      const uint32_t value = pixel (picture, cairo_image_surface_get_width (picture) / 2, y);
      const int is_place = y >= FIRST_ROW && (y - FIRST_ROW) % ROWS_PER_LINE == 0;

      if (value == 0xffffff && is_place)
        n++;
      else if (value != 0)
        n = -1;
    }
  cairo_surface_destroy (picture);
  return n;
}

/* The number of windows that are private or not, and of those that the user has closed */
static void
count_windows (int *private_ones, int *named, int *hidden)
{
  const int fd = _giza_screen_connect (NULL, 0);
  giza_message_t answer;
  giza_reader_t reader;
  giza_screen_name_t name;

  *private_ones = *named = *hidden = 0;
  CHECK (fd >= 0);
  if (fd < 0)
    return;
  if (_giza_screen_ask (fd, GIZA_MESSAGE_LIST, NULL, GIZA_MESSAGE_NAMES, &answer) == 0)
    {
      for (reader = _giza_message_contents (&answer); reader.left > 0 && !reader.error;)
        {
          _giza_read_screen_name (&reader, &name);
          *(name.is_private ? private_ones : named) += 1;
          *hidden += name.is_hidden;
        }
      CHECK (!reader.error);
      _giza_message_free (&answer);
    }
  close (fd);
}

/* Whether there are soon no private windows any more */
static int
private_window_goes (void)
{
  const double until = _giza_seconds () + SOON;
  int private_ones, named, hidden;

  do
    {
      count_windows (&private_ones, &named, &hidden);
      if (private_ones == 0)
        return 1;
      pause_for (0.01);
    }
  while (_giza_seconds () < until);
  return 0;
}

/* Does something in a window as if the user had */
static int
act (giza_screen_event_t event)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  const int fd = _giza_screen_connect (NULL, 0);
  int failed = 1;

  _giza_put_screen_event (&contents, &event);
  if (fd >= 0)
    {
      failed = _giza_screen_ask (fd, GIZA_MESSAGE_EVENT, &contents, GIZA_MESSAGE_DONE, NULL);
      close (fd);
    }
  free (contents.data);
  return failed;
}

/*************************************************************
 *
 *  The other programs
 *
 *************************************************************/

/* Listens where the window program would, or the program that has one window */
static int
listen_for (const char *window)
{
  struct sockaddr_un address;
  const int fd = socket (AF_UNIX, SOCK_STREAM, 0);

  memset (&address, 0, sizeof (address));
  address.sun_family = AF_UNIX;
  if (fd < 0 || _giza_screen_socket (window, address.sun_path, sizeof (address.sun_path)) != 0)
    return -1;
  unlink (address.sun_path);
  if (bind (fd, (struct sockaddr *) &address, sizeof (address)) != 0 || listen (fd, 5) != 0)
    return -1;
  return fd;
}

/* Is the program that has a window, or a window program of some version, until a connection
 * has had a message to close the window or to stop. Writes the types of the messages. */
static int
own (const char *window, int version)
{
  const int listener = listen_for (window);
  int fd, type = 0;

  if (listener < 0)
    return 1;
  printf ("listening\n");
  fflush (stdout);
  while (type != GIZA_MESSAGE_CLOSE && type != GIZA_MESSAGE_STOP
         && (fd = accept (listener, NULL, NULL)) >= 0)
    {
      giza_message_t message;
      giza_bytes_t contents = { NULL, 0, 0, 0 };
      const giza_screen_page_t page = {
        300, 200, UNITS_PER_INCH, { 0., 0., 0. }, { 1., 0., 0. }
      };

      memset (&message, 0, sizeof (message));
      if (_giza_prepare_socket (fd) != 0 || _giza_is_same_user (fd) != 1)
        return 1;
      while (_giza_message_receive (fd, &message, 0.) == GIZA_SOCKET_FINE)
        {
          type = (int) message.type;
          printf ("%d ", type);
          fflush (stdout);
          contents.length = 0;
          if (type == GIZA_MESSAGE_HELLO)
            {
              _giza_put_32 (&contents, (uint32_t) version);
              _giza_message_send (fd, GIZA_MESSAGE_WELCOME, &contents);
            }
          else if (type == GIZA_MESSAGE_OPEN)
            {
              _giza_put_screen_page (&contents, &page);
              _giza_message_send (fd, GIZA_MESSAGE_OPENED, &contents);
            }
          else if (type != GIZA_MESSAGE_STEPS)
            _giza_message_send (fd, GIZA_MESSAGE_DONE, NULL);
        }
      _giza_message_free (&message);
      free (contents.data);
      close (fd);
    }
  return 0;
}

/* Is about to end when a program connects to it */
static int
leave (const char *window)
{
  const int listener = listen_for (window);
  int fd;

  printf ("listening\n");
  fflush (stdout);
  fd = accept (listener, NULL, NULL);
  close (fd);
  return fd < 0;
}

/* Has a window until it is killed */
static int
hold (const char *name)
{
  giza_screen_t *screen = open_window (name, 0);

  if (!screen || !send_lines (screen, 0, 1))
    return 1;
  printf ("listening\n");
  fflush (stdout);
  for (;;)
    pause ();
}

/* Draws one line after the other until the window program ends, or for too long. Returns 0 if it
 * has ended. */
static int
draw_on (const char *name)
{
  const double until = _giza_seconds () + 2. * SOON;
  giza_screen_t *screen = open_window (name, 0);
  int i = 0;

  if (!screen || !send_lines (screen, 0, 1))
    return 2;
  printf ("listening\n");
  fflush (stdout);
  while (send_lines (screen, i++ % NLINES, 1))
    if (_giza_seconds () > until)
      return 1;
  return 0;
}

/* What this program does when a check has started it */
static int
be_another_program (char **arguments, int n)
{
  if (strcmp (arguments[0], "draw") == 0 && n == 5)
    {
      const int failed = draw (arguments[1], atoi (arguments[2]), atoi (arguments[3]),
                               atoi (arguments[4]));

      printf ("drawn\n");
      return failed;
    }
  if (strcmp (arguments[0], "own") == 0 && n == 2)
    return own (arguments[1], GIZA_SCREEN_PROTOCOL);
  if (strcmp (arguments[0], "pretend") == 0 && n == 2)
    return own (NULL, atoi (arguments[1]));
  if (strcmp (arguments[0], "leave") == 0 && n == 2)
    return leave (arguments[1]);
  if (strcmp (arguments[0], "draw on") == 0 && n == 2)
    return draw_on (arguments[1]);
  if (strcmp (arguments[0], "hold") == 0 && n == 2)
    return hold (arguments[1]);
  return 2;
}

/* Starts one of those, and waits until it says that it is there */
static pid_t
start_other (const char *what, const char *argument, char *output, size_t size)
{
  const char *const arguments[] = { what, argument, NULL };
  const double until = _giza_seconds () + 20.;
  pid_t process;
  char *text;
  int is_there = 0;

  snprintf (output, size, "%s/%s", directory, what);
  unlink (output);
  process = start (self, arguments, output);
  while (!is_there && _giza_seconds () < until)
    {
      pause_for (0.01);
      text = slurp (output);
      is_there = count (text, "listening\n") == 1;
      free (text);
    }
  CHECK (is_there);
  return process;
}

/*************************************************************
 *
 *  The checks
 *
 *************************************************************/

/* The first program starts the window program, and others find it */
static void
check_first (void)
{
  giza_screen_request_t request = request_for ("first", 1);
  const char *const arguments[] = { "draw", "first", "1", "5", "7", NULL };
  giza_screen_page_t page;
  giza_screen_t *screen;

  set_interruptions (1);
  request.width = 700;
  request.height = 500;
  request.foreground[2] = 0.65f;
  screen = _giza_screen_open (&request, &page);
  CHECK (screen != NULL);
  if (!screen)
    {
      fprintf (stderr, "%s\n", _giza_screen_error ());
      return;
    }
  CHECK (page.width == 700 && page.height == 500 && page.units_per_inch == UNITS_PER_INCH);
  CHECK (page.background[0] == 0. && page.foreground[2] == (double) 0.65f);
  CHECK (count_starts () == 1);
  CHECK (send_lines (screen, 0, 5));

  /* while the window is open */
  CHECK (wait_for (start (self, arguments, NULL)) == 0);
  CHECK (_giza_screen_close (screen) == 0);
  CHECK (count_lines ("first") == 12);

  /* a window that is there keeps its page */
  request.width = 200;
  request.foreground[2] = 1.;
  screen = _giza_screen_open (&request, &page);
  CHECK (screen && page.width == 700 && page.foreground[2] == (double) 0.65f);
  CHECK (_giza_screen_close (screen) == 0);
  CHECK (count_lines ("first") == 12);
  CHECK (count_starts () == 1);
  set_interruptions (0);
}

/* Something that is no error, although nothing is sent */
static void
check_nothing (void)
{
  giza_drawing_t *nothing = _giza_drawing_create (0);
  giza_screen_t *screen = open_window ("nothing", 1);

  CHECK (screen && _giza_screen_send (screen, nothing, 9., 6.) == 0);
  CHECK (_giza_screen_close (screen) == 0);
  CHECK (_giza_screen_close (NULL) == 0);
  CHECK (count_lines ("nothing") == 0);
  _giza_drawing_destroy (nothing);
}

/* Without append the window is cleared, and a page of another size clears it too */
static void
check_clear (void)
{
  giza_screen_t *screen;
  cairo_surface_t *picture;

  CHECK (draw ("clear", 1, 0, 4) == 0);
  CHECK (draw ("clear", 1, 4, 4) == 0);
  CHECK (count_lines ("clear") == 8);
  CHECK (draw ("clear", 0, 20, 3) == 0);
  CHECK (count_lines ("clear") == 3);

  screen = open_window ("clear", 1);
  CHECK (screen && _giza_screen_change_page (screen, WIDTH, HEIGHT) == 0);
  CHECK (count_lines ("clear") == 0);
  CHECK (send_lines (screen, 0, 2));
  CHECK (_giza_screen_change_page (screen, 600, 450) == 0);
  CHECK (send_lines (screen, 0, 1));
  CHECK (_giza_screen_change_page (screen, 0, 450) != 0);
  CHECK (_giza_screen_close (screen) == 0);
  picture = get_picture ("clear");
  CHECK (picture && cairo_image_surface_get_width (picture) == 600
         && cairo_image_surface_get_height (picture) == 450);
  cairo_surface_destroy (picture);
  CHECK (count_lines ("clear") == 1);
}

/* A private window goes with its connection */
static void
check_private (void)
{
  giza_screen_t *first = open_window ("", 0), *second = open_window ("", 1);
  char output[100];
  int private_ones, named, hidden;
  pid_t process;

  CHECK (first && send_lines (first, 0, 2));
  CHECK (second && send_lines (second, 0, 3));
  count_windows (&private_ones, &named, &hidden);
  CHECK (private_ones == 2 && named > 0);
  CHECK (_giza_screen_close (first) == 0);
  CHECK (_giza_screen_close (second) == 0);
  CHECK (private_window_goes ());

  process = start_other ("hold", "", output, sizeof (output));
  count_windows (&private_ones, &named, &hidden);
  CHECK (private_ones == 1);
  CHECK (send_signal (process, SIGKILL));
  CHECK (wait_for (process) == -SIGKILL);
  CHECK (private_window_goes ());
}

/* What a user does with a window */
static void
check_events (void)
{
  giza_screen_event_t event;
  giza_screen_t *screen;
  cairo_surface_t *picture;
  int private_ones, named, hidden;

  memset (&event, 0, sizeof (event));
  CHECK (draw ("events", 1, 0, 9) == 0);
  strcpy (event.name, "events");
  event.kind = GIZA_EVENT_RESIZE;
  event.width = 1000;
  event.height = 600;
  CHECK (act (event) == 0);
  picture = get_picture ("events");
  CHECK (picture && cairo_image_surface_get_width (picture) == 1000
         && cairo_image_surface_get_height (picture) == 600);
  cairo_surface_destroy (picture);
  event.width = WIDTH;
  event.height = HEIGHT;
  CHECK (act (event) == 0);
  CHECK (count_lines ("events") == 9);

  event.kind = GIZA_EVENT_KEY;
  event.code = 'a';
  CHECK (act (event) == 0);
  event.kind = GIZA_EVENT_CLOSE;
  CHECK (act (event) == 0);
  count_windows (&private_ones, &named, &hidden);
  CHECK (hidden == 1);
  CHECK (count_lines ("events") == 9);
  CHECK (SAYS (1, "There is already a window events", "make", "events"));
  CHECK (draw ("events", 1, 9, 2) == 0);
  count_windows (&private_ones, &named, &hidden);
  CHECK (hidden == 0);
  CHECK (count_lines ("events") == 11);

  /* a private one that is closed is there until its program ends */
  screen = open_window ("", 0);
  event.name[0] = '\0';
  CHECK (act (event) != 0);
  CHECK (send_lines (screen, 0, 1));
  CHECK (_giza_screen_close (screen) == 0);

  strcpy (event.name, "no such");
  CHECK (act (event) != 0 && strcmp (_giza_screen_error (), "There is no window no such") == 0);
}

/* A window has no cursor, and a program that asks for one goes on */
static void
check_cursor (void)
{
  const int fd = _giza_screen_connect (NULL, 0);

  CHECK (_giza_screen_ask (fd, GIZA_MESSAGE_CURSOR, NULL, GIZA_MESSAGE_KEY, NULL) != 0);
  CHECK (strstr (_giza_screen_error (), "cursor") != NULL);
  CHECK (_giza_screen_ask (fd, GIZA_MESSAGE_LIST, NULL, GIZA_MESSAGE_NAMES, NULL) == 0);
  close (fd);
}

/* Several programs at once start one window program, and no line is lost */
static void
check_many (void)
{
  const int before = count_starts ();
  pid_t processes[PROCESSES];
  char first[20], number[20];
  int i;

  stop_program ();
  snprintf (number, sizeof (number), "%d", LINES);
  for (i = 0; i < PROCESSES; i++)
    {
      const char *const arguments[] = { "draw", "many", "1", first, number, NULL };

      snprintf (first, sizeof (first), "%d", i * LINES);
      processes[i] = start (self, arguments, NULL);
    }
  for (i = 0; i < PROCESSES; i++)
    CHECK (wait_for (processes[i]) == 0);
  CHECK (count_starts () == before + 1);
  CHECK (count_lines ("many") == PROCESSES * LINES);
}

/* A script that reads all output of the program that starts the window program sees its end */
static void
check_output (void)
{
  const int before = count_starts ();
  /* macOS takes this away from what its shell starts */
  const char *libraries = getenv ("DYLD_LIBRARY_PATH");
  static const char format[] = "DYLD_LIBRARY_PATH='%s' exec '%s' draw output 1 0 3 2>&1 9>&1";
  char *line, text[200];
  size_t size;
  FILE *output;
  double end;
  int private_ones, named, hidden;

  stop_program ();
  /* also on a descriptor that is not one of the standard ones */
  libraries = libraries ? libraries : "";
  size = sizeof (format) + strlen (libraries) + strlen (self);
  line = malloc (size);
  snprintf (line, size, format, libraries, self);
  output = popen (line, "r");
  free (line);
  CHECK (output && fgets (text, sizeof (text), output) && strcmp (text, "drawn\n") == 0);
  end = _giza_seconds ();
  CHECK (fgets (text, sizeof (text), output) == NULL && feof (output));
  CHECK (_giza_seconds () - end < SOON);
  CHECK (pclose (output) == 0);
  CHECK (count_starts () == before + 1);
  count_windows (&private_ones, &named, &hidden);
  CHECK (named == 1);
  CHECK (count_lines ("output") == 3);
}

/* Whether a directory is refused, with a reason that has its name and a text */
static int
is_refused (const char *path, const char *why)
{
  giza_screen_t *screen;
  const giza_screen_request_t request = request_for ("refused", 1);
  giza_screen_page_t page;
  const int before = count_starts ();
  int refused;

  setenv ("GIZA_WINDOW_DIR", path, 1);
  screen = _giza_screen_open (&request, &page);
  refused = !screen && strstr (_giza_screen_error (), path)
    && strstr (_giza_screen_error (), why) && count_starts () == before;
  if (!refused)
    fprintf (stderr, "%s: %s\n", path, screen ? "opened" : _giza_screen_error ());
  _giza_screen_close (screen);
  setenv ("GIZA_WINDOW_DIR", directory, 1);
  return refused;
}

static void
check_directories (void)
{
  char path[200], link_path[100];
  struct stat info;

  snprintf (path, sizeof (path), "%s/open", directory);
  CHECK (mkdir (path, 0755) == 0 && chmod (path, 0755) == 0);
  CHECK (is_refused (path, "open to others"));
  CHECK (chmod (path, 0710) == 0);
  CHECK (is_refused (path, "open to others"));
  CHECK (chmod (path, 0700) == 0);
  snprintf (link_path, sizeof (link_path), "%s/link", directory);
  CHECK (symlink (path, link_path) == 0);
  CHECK (is_refused (link_path, "is a link"));
  strcat (link_path, "/");
  setenv ("GIZA_WINDOW_DIR", link_path, 1);
  CHECK (_giza_screen_directory (path, sizeof (path)) != 0);
  setenv ("GIZA_WINDOW_DIR", directory, 1);

  /* somebody else's, one that cannot be there, a file, and one that is too long */
  CHECK (geteuid () == 0 || is_refused ("/", "somebody else"));
  CHECK (is_refused ("/no such/directory", "cannot be created"));
  CHECK (is_refused (starts_file, "is not a directory"));
  snprintf (path, sizeof (path), "%s/%090d", directory, 0);
  CHECK (is_refused (path, "too long"));
  setenv ("GIZA_WINDOW_DIR", "relative", 1);
  CHECK (_giza_screen_directory (path, sizeof (path)) != 0);

  /* one that is not there is created, for its user only */
  snprintf (path, sizeof (path), "%s/new/", directory);
  setenv ("GIZA_WINDOW_DIR", path, 1);
  CHECK (_giza_screen_directory (path, sizeof (path)) == 0);
  CHECK (path[strlen (path) - 1] == 'w' && stat (path, &info) == 0
         && (info.st_mode & 0777) == 0700);

  /* below that of the system for such files */
  unsetenv ("GIZA_WINDOW_DIR");
  setenv ("XDG_RUNTIME_DIR", directory, 1);
  CHECK (_giza_screen_directory (path, sizeof (path)) == 0);
  CHECK (strncmp (path, directory, strlen (directory)) == 0
         && strcmp (path + strlen (directory), "/giza") == 0);
  unsetenv ("XDG_RUNTIME_DIR");
  setenv ("GIZA_WINDOW_DIR", directory, 1);
}

/* Two displays have a window program each, but on macOS, where all windows are on the one
 * screen whatever these variables say */
static void
check_displays (void)
{
#ifdef __APPLE__
  const int is_one = 1;
#else
  const int is_one = 0;
#endif
  char paths[3][2][GIZA_MAX_SOCKET_PATH];
  const int before = (stop_program (), count_starts ());
  pid_t first;
  int i;

  for (i = 0; i < 3; i++)
    {
      setenv ("DISPLAY", i == 0 ? ":91" : ":92", 1);
      if (i == 2)
        setenv ("WAYLAND_DISPLAY", "wayland-91", 1);
      CHECK (_giza_screen_socket (NULL, paths[i][0], GIZA_MAX_SOCKET_PATH) == 0);
      CHECK (_giza_screen_socket ("mine", paths[i][1], GIZA_MAX_SOCKET_PATH) == 0);
      CHECK (strcmp (paths[i][0], paths[i][1]) != 0);
      CHECK (i == 0 || (strcmp (paths[i][0], paths[i - 1][0]) == 0) == is_one);
      CHECK (i == 0 || (strcmp (paths[i][1], paths[i - 1][1]) == 0) == is_one);
    }
  unsetenv ("WAYLAND_DISPLAY");

  setenv ("DISPLAY", ":91", 1);
  CHECK (draw ("display", 1, 0, 2) == 0);
  first = last_started ();
  setenv ("DISPLAY", ":92", 1);
  CHECK (draw ("display", 1, 2, 3) == 0);
  CHECK (count_starts () == before + (is_one ? 1 : 2));
  CHECK (count_lines ("display") == (is_one ? 5 : 3));
  stop_program ();
  setenv ("DISPLAY", ":91", 1);
  CHECK (is_one || count_lines ("display") == 2);
  CHECK (SAYS (0, "", "stop"));
  CHECK (ends_soon (first));
}

/* The directory is removed while the window program runs, and another one starts. The end of the
 * first one leaves the socket of the other alone. */
static void
check_successor (void)
{
  char path[100];
  const char *const arguments[] = { "-rf", path, NULL };
  const int before = (stop_program (), count_starts ());
  pid_t first;
  int fd;

  snprintf (path, sizeof (path), "%s/again", directory);
  setenv ("GIZA_WINDOW_DIR", path, 1);
  CHECK (draw ("again", 1, 0, 1) == 0);
  first = last_started ();
  fd = _giza_screen_connect (NULL, 0);
  CHECK (fd >= 0);
  CHECK (wait_for (start ("/bin/rm", arguments, NULL)) == 0);
  CHECK (draw ("again", 1, 0, 2) == 0);
  CHECK (count_starts () == before + 2);

  /* that connection is still one to the first program, which can be asked to end */
  CHECK (_giza_screen_ask (fd, GIZA_MESSAGE_STOP, NULL, GIZA_MESSAGE_DONE, NULL) == 0);
  close (fd);
  CHECK (ends_soon (first));
  CHECK (draw ("again", 1, 2, 3) == 0);
  CHECK (count_starts () == before + 2);
  CHECK (count_lines ("again") == 5);
  stop_program ();
  setenv ("GIZA_WINDOW_DIR", directory, 1);
}

/* Every call for a window that is gone has the reason, also after the first one, and a request
 * that is only refused is not the reason for what fails later */
static void
check_reasons (void)
{
  static const char gone[] = "The window gone was destroyed";
  static const char stopped[] = "The window program has stopped";
  giza_screen_t *screens[2];
  int i, n = 0;

  for (i = 0; i < 2; i++)
    screens[i] = open_window ("gone", 1);
  CHECK (screens[0] && screens[1]);
  CHECK (SAYS (0, "", "destroy", "gone"));

  /* an answer says so to the first one, and to the other one only the end of its connection */
  for (i = 0; i < 3; i++)
    {
      CHECK (_giza_screen_change_page (screens[0], WIDTH, HEIGHT) != 0);
      CHECK (strcmp (_giza_screen_error (), gone) == 0);
    }
  while (send_lines (screens[1], 0, 1) && n++ < 200)
    pause_for (0.01);
  CHECK (strcmp (_giza_screen_error (), gone) == 0);
  for (i = 0; i < 2; i++)
    {
      CHECK (draw ("other", 1, i, 1) == 0);
      CHECK (!send_lines (screens[i], 0, 1));
      CHECK (strcmp (_giza_screen_error (), gone) == 0);
      CHECK (_giza_screen_close (screens[i]) != 0);
      CHECK (strcmp (_giza_screen_error (), gone) == 0);
    }

  screens[0] = open_window ("other", 1);
  CHECK (_giza_screen_change_page (screens[0], 0, HEIGHT) != 0);
  CHECK (strstr (_giza_screen_error (), "0 by 512 pixels") != NULL);
  CHECK (_giza_screen_change_page (screens[0], WIDTH, HEIGHT) == 0);
  CHECK (_giza_screen_change_page (screens[0], 0, HEIGHT) != 0);
  CHECK (send_signal (last_started (), SIGKILL));
  CHECK (ends_soon (last_started ()));
  CHECK (_giza_screen_close (screens[0]) != 0);
  CHECK (strcmp (_giza_screen_error (), stopped) == 0);
}

/* The window program is killed at some time. The connection fails, and the next one starts
 * another program. */
static void
check_killed (void)
{
  int before, i;
  giza_screen_t *screen;
  double time;

  CHECK (draw ("killed", 1, 0, 2) == 0);
  before = count_starts ();
  CHECK (send_signal (last_started (), SIGKILL));
  CHECK (ends_soon (last_started ()));
  CHECK (draw ("killed", 1, 0, 1) == 0);
  CHECK (count_starts () == before + 1);
  CHECK (count_lines ("killed") == 1);

  for (i = 0; i < 2; i++)
    {
      set_interruptions (1);
      screen = open_window ("killed", 1);
      CHECK (screen && send_lines (screen, 0, 1));
      CHECK (send_signal (last_started (), SIGKILL));
      CHECK (ends_soon (last_started ()));
      time = _giza_seconds ();
      if (i == 0)
        {
          CHECK (!send_lines (screen, 0, 1));
          CHECK (strcmp (_giza_screen_error (), "The window program has stopped") == 0);
        }
      CHECK (_giza_screen_close (screen) != 0);
      CHECK (strcmp (_giza_screen_error (), "The window program has stopped") == 0);
      CHECK (_giza_seconds () - time < SOON);
      set_interruptions (0);
    }
  CHECK (draw ("killed", 1, 0, 1) == 0);
}

/* A window program of another version is not used, but can be stopped */
static void
check_version (void)
{
  char version[20], name[100], *output;
  pid_t process;
  int before;

  stop_program ();
  before = count_starts ();
  snprintf (version, sizeof (version), "%d", GIZA_SCREEN_PROTOCOL + 1);
  process = start_other ("pretend", version, name, sizeof (name));
  {
    const giza_screen_request_t request = request_for ("version", 1);
    giza_screen_page_t page;

    CHECK (_giza_screen_open (&request, &page) == NULL);
  }
  CHECK (strcmp (_giza_screen_error (), "The window program that is running is from another "
                 "version of giza. Close its windows or run: giza-window stop") == 0);
  CHECK (SAYS (1, "another version", "list"));
  CHECK (count_starts () == before);
  stop_program ();
  CHECK (wait_for (process) == 0);
  output = slurp (name);
  CHECK (output && strstr (output, "listening\n1 1 1 10 "));
  free (output);
}

/* Where there is no display, the reason is that of SDL, and nothing is left */
static void
check_no_display (void)
{
  const giza_screen_request_t request = request_for ("no display", 1);
  giza_screen_page_t page;
  const int before = (stop_program (), count_starts ());

  setenv ("SDL_VIDEO_DRIVER", "none-such", 1);
  CHECK (_giza_screen_open (&request, &page) == NULL);
  CHECK (strstr (_giza_screen_error (), "none-such not available") != NULL);
  setenv ("SDL_VIDEO_DRIVER", "dummy", 1);
  CHECK (count_starts () == before + 1);
  CHECK (ends_soon (last_started ()));
  CHECK (_giza_screen_connect (NULL, 0) == GIZA_SCREEN_NOBODY);
}

/* A program that cannot be run, and one that ends at once */
static void
check_no_program (void)
{
  char *program = strdup (getenv ("GIZA_WINDOW_PROGRAM"));
  const giza_screen_request_t request = request_for ("no program", 1);
  giza_screen_page_t page;

  stop_program ();
  setenv ("GIZA_WINDOW_PROGRAM", "/no/such/program", 1);
  CHECK (_giza_screen_open (&request, &page) == NULL);
  CHECK (strstr (_giza_screen_error (), "/no/such/program") != NULL);
  /* it can be run, but is not a program */
  setenv ("GIZA_WINDOW_PROGRAM", starts_file, 1);
  CHECK (chmod (starts_file, 0700) == 0);
  CHECK (_giza_screen_open (&request, &page) == NULL);
  CHECK (strstr (_giza_screen_error (), "cannot be run") != NULL);
  setenv ("GIZA_WINDOW_PROGRAM", "/usr/bin/true", 1);
  CHECK (_giza_screen_open (&request, &page) == NULL);
  CHECK (strstr (_giza_screen_error (), "/usr/bin/true ended before it was ready") != NULL);
  setenv ("GIZA_WINDOW_PROGRAM", program, 1);
  free (program);
}

/* The seconds from the opening of a window until all of many lines are painted in it */
static double
draw_many (const char *name, int size, int n)
{
  const double start = _giza_seconds ();
  giza_screen_request_t request = request_for (name, 1);
  giza_screen_page_t page;
  giza_screen_t *screen;
  int i, sent = 0;

  request.width = request.height = size;
  screen = _giza_screen_open (&request, &page);
  for (i = 0; screen && i < n; i++)
    sent += send_lines (screen, i % NLINES, 1);
  CHECK (sent == n);
  CHECK (_giza_screen_close (screen) == 0);
  return _giza_seconds () - start;
}

/* Lines that come one by one are drawn before their window is painted, which takes much longer
 * than such a line if the window is large. It also does not matter how much is there already. */
static void
check_many_messages (void)
{
  const double small = draw_many ("small", 300, 10000), large = draw_many ("large", 3000, 10000);
  const double before = draw_many ("more", 300, 40000), after = draw_many ("more", 300, 40000);

  fprintf (stderr, "10000 messages: %.2f s, and %.2f s in a large window; 40000: %.2f s, and as "
           "many again: %.2f s\n", small, large, before, after);
  CHECK (large < 4. * small + 0.5);
  CHECK (after < 1.7 * before);
  stop_program ();
}

/* The user has a turn while a program draws without a pause */
static void
check_busy (void)
{
  char name[100];
  pid_t process = start_other ("draw on", "busy", name, sizeof (name));

  CHECK (send_signal (last_started (), SIGTERM));
  CHECK (ends_soon (last_started ()));
  CHECK (wait_for (process) == 0);
}

/* A window can belong to another program, as long as that runs */
static void
check_owner (void)
{
  const giza_screen_request_t request = request_for ("mine", 1);
  giza_screen_page_t page;
  giza_screen_t *screen;
  char name[100], expected[100], *output;
  pid_t process = start_other ("own", "mine", name, sizeof (name));

  screen = _giza_screen_open (&request, &page);
  CHECK (screen && page.width == 300 && page.height == 200 && page.foreground[1] == 0.);
  CHECK (draw ("yours", 1, 0, 2) == 0);
  CHECK (count_lines ("yours") == 2);
  CHECK (screen && send_lines (screen, 0, 2));
  CHECK (_giza_screen_close (screen) == 0);
  CHECK (wait_for (process) == 0);
  output = slurp (name);
  snprintf (expected, sizeof (expected), "listening\n%d %d %d %d %d ", GIZA_MESSAGE_HELLO,
            GIZA_MESSAGE_OPEN, GIZA_MESSAGE_STEPS, GIZA_MESSAGE_STEPS, GIZA_MESSAGE_CLOSE);
  CHECK (output && strcmp (output, expected) == 0);
  free (output);

  /* from now on it is one like the others */
  CHECK (draw ("mine", 1, 0, 4) == 0);
  CHECK (count_lines ("mine") == 4);

  /* also if its program ends just when another one connects to it */
  process = start_other ("leave", "mine", name, sizeof (name));
  CHECK (draw ("mine", 1, 4, 3) == 0);
  CHECK (wait_for (process) == 0);
  CHECK (count_lines ("mine") == 7);
}

/* A connection of its own for messages that the library does not send, with a window */
static int
connect_with_window (const char *name)
{
  const giza_screen_request_t request = request_for (name, 1);
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  const int fd = _giza_screen_connect (NULL, GIZA_SCREEN_MAY_START);

  _giza_put_screen_request (&contents, &request);
  CHECK (_giza_screen_ask (fd, GIZA_MESSAGE_OPEN, &contents, GIZA_MESSAGE_OPENED, NULL) == 0);
  free (contents.data);
  return fd;
}

/* Whether a connection gets a reason, which has some text, and is closed */
static int
is_ended (int fd, const char *why)
{
  giza_message_t message;
  giza_reader_t reader;
  char reason[500] = "";
  int ended = 0;

  memset (&message, 0, sizeof (message));
  if (_giza_message_receive (fd, &message, _giza_seconds () + SOON) == GIZA_SOCKET_FINE
      && message.type == GIZA_MESSAGE_FAILED)
    {
      reader = _giza_message_contents (&message);
      _giza_read_text (&reader, reason, sizeof (reason));
      ended = strstr (reason, why)
        && _giza_message_receive (fd, &message, _giza_seconds () + SOON) == GIZA_SOCKET_ENDED;
    }
  if (!ended)
    fprintf (stderr, "The connection got: %s\n", reason);
  _giza_message_free (&message);
  close (fd);
  return ended;
}

/* A line as the bytes of a STEPS message */
static giza_bytes_t
encode_line (int number)
{
  giza_drawing_t *line = make_line (number);
  giza_saved_page_t page = { WIDTH / UNITS_PER_INCH, HEIGHT / UNITS_PER_INCH, line };
  const giza_saved_file_t file = { 1, &page };
  giza_bytes_t contents = { NULL, 0, 0, 0 };

  CHECK (_giza_saved_encode (&file, &contents.data, &contents.length) == 0);
  _giza_drawing_destroy (line);
  return contents;
}

/* Messages that are wrong end their connection, and no other */
static void
check_wrong_messages (void)
{
  giza_screen_t *screen = open_window ("wrong", 1);
  giza_bytes_t contents = encode_line (0), header = { NULL, 0, 0, 0 };
  int fd = connect_with_window ("wrong");

  CHECK (send_lines (screen, 0, 1));
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_STEPS, &contents) == GIZA_SOCKET_FINE);
  contents.data[contents.length - 1] ^= 1;
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_STEPS, &contents) == GIZA_SOCKET_FINE);
  CHECK (is_ended (fd, "cannot read what is to be drawn"));
  free (contents.data);

  fd = connect_with_window ("wrong");
  _giza_start_message (&header, GIZA_MESSAGE_STEPS, UINT32_C (0x7fffffff));
  CHECK (send (fd, header.data, header.length, 0) == (ssize_t) header.length);
  CHECK (is_ended (fd, "is longer than one can be"));

  /* a program that says something else before its version */
  {
    struct sockaddr_un address;

    memset (&address, 0, sizeof (address));
    address.sun_family = AF_UNIX;
    CHECK (_giza_screen_socket (NULL, address.sun_path, sizeof (address.sun_path)) == 0);
    fd = socket (AF_UNIX, SOCK_STREAM, 0);
    CHECK (connect (fd, (struct sockaddr *) &address, sizeof (address)) == 0);
    CHECK (_giza_prepare_socket (fd) == 0);
    CHECK (_giza_message_send (fd, GIZA_MESSAGE_LIST, NULL) == GIZA_SOCKET_FINE);
    CHECK (is_ended (fd, "has to say its version"));
  }
  free (header.data);

  CHECK (send_lines (screen, 1, 1));
  CHECK (_giza_screen_close (screen) == 0);
  CHECK (count_lines ("wrong") == 2);
}

/* Programs that stop in the middle of a message, say nothing, or do not read what they asked
 * for. Others do not wait for them. */
static void
check_stuck (void)
{
  giza_bytes_t contents = encode_line (0), name = name_contents ("large"), message;
  const int half = connect_with_window ("stuck"), silent = connect_with_window ("stuck");
  const int deaf = connect_with_window ("large");
  double time;
  size_t written = 0;

  /* a picture of this page has more bytes than a socket takes at once */
  memset (&message, 0, sizeof (message));
  _giza_put_32 (&message, 2400);
  _giza_put_32 (&message, 1600);
  CHECK (_giza_screen_ask (deaf, GIZA_MESSAGE_PAGE, &message, GIZA_MESSAGE_DONE, NULL) == 0);

  message.length = 0;
  _giza_start_message (&message, GIZA_MESSAGE_STEPS, contents.length);
  _giza_put_bytes (&message, contents.data, contents.length / 2);
  CHECK (_giza_write_bytes (half, message.data, message.length, &written) == GIZA_SOCKET_FINE);

  /* requests for pictures, as long as there is room for them */
  message.length = 0;
  _giza_start_message (&message, GIZA_MESSAGE_PICTURE, name.length);
  _giza_put_bytes (&message, name.data, name.length);
  time = _giza_seconds ();
  while (_giza_seconds () < time + 0.3)
    {
      written = 0;
      while (written < message.length
             && _giza_write_bytes (deaf, message.data, message.length, &written)
             == GIZA_SOCKET_WAIT && _giza_seconds () < time + 0.3)
        pause_for (0.01);
    }

  time = _giza_seconds ();
  CHECK (draw ("stuck", 1, 0, 6) == 0);
  CHECK (count_lines ("stuck") == 6);
  CHECK (_giza_seconds () - time < SOON);
  close (half);
  close (silent);
  close (deaf);
  CHECK (count_lines ("stuck") == 6);
  free (contents.data);
  free (name.data);
  free (message.data);
}

/* Without permission nobody can look at a window or act for its user */
static void
check_no_tests (void)
{
  giza_bytes_t contents = name_contents ("no test");
  giza_screen_event_t event;
  int fd;

  stop_program ();
  unsetenv ("GIZA_WINDOW_TEST");
  CHECK (draw ("no test", 1, 0, 1) == 0);
  fd = _giza_screen_connect (NULL, 0);
  CHECK (_giza_screen_ask (fd, GIZA_MESSAGE_PICTURE, &contents, GIZA_MESSAGE_PNG, NULL) != 0);
  CHECK (strstr (_giza_screen_error (), "GIZA_WINDOW_TEST") != NULL);
  close (fd);
  memset (&event, 0, sizeof (event));
  strcpy (event.name, "no test");
  event.kind = GIZA_EVENT_CLOSE;
  CHECK (act (event) != 0);
  CHECK (strstr (_giza_screen_error (), "GIZA_WINDOW_TEST") != NULL);
  free (contents.data);
  stop_program ();
  setenv ("GIZA_WINDOW_TEST", "1", 1);
}

static int
is_near (double a, double b)
{
  return fabs (a - b) < 1.e-6;
}

/* The commands that a user can give */
static void
check_commands (void)
{
  giza_screen_request_t request = request_for ("made", 1);
  giza_screen_page_t page;
  giza_screen_t *screen;
  char *output;
  int before;

  stop_program ();
  before = count_starts ();
  CHECK (COMMAND (output, "list") == 0 && output && output[0] == '\0');
  free (output);
  CHECK (SAYS (1, "There is no window made", "destroy", "made"));
  CHECK (SAYS (0, "", "stop"));
  CHECK (count_starts () == before);

  CHECK (SAYS (0, "", "make", "made", "--size", "600x450", "--position", "30,40", "--title",
               "A \xff title", "--background", "#336699", "--foreground", "Yellow"));
  CHECK (SAYS (0, "", "make", "icon", "--iconic"));
  CHECK (count_starts () == before + 1);
  CHECK (COMMAND (output, "list") == 0 && output && strcmp (output, "icon\nmade\n") == 0);
  free (output);
  CHECK (SAYS (1, "There is already a window made", "make", "made"));
  screen = _giza_screen_open (&request, &page);
  CHECK (screen && page.width == 600 && page.height == 450 && page.units_per_inch == 85.);
  CHECK (is_near (page.background[0], 0.2) && is_near (page.background[1], 0.4)
         && is_near (page.background[2], 0.6));
  CHECK (page.foreground[0] == 1. && page.foreground[1] == 1. && page.foreground[2] == 0.);

  /* a program whose window goes gets an error, and the others do not */
  CHECK (SAYS (0, "", "destroy", "made"));
  CHECK (send_lines (screen, 0, 1));
  CHECK (_giza_screen_close (screen) != 0);
  CHECK (strstr (_giza_screen_error (), "window made") != NULL);
  CHECK (COMMAND (output, "list") == 0 && output && strcmp (output, "icon\n") == 0);
  free (output);

  /* the defaults, and the colors of the environment */
  strcpy (request.name, "icon");
  screen = _giza_screen_open (&request, &page);
  CHECK (screen && page.width == 780 && page.height == 512);
  CHECK (page.background[1] == 0. && page.foreground[1] == 1.);
  CHECK (_giza_screen_close (screen) == 0);
  setenv ("PGPLOT_BACKGROUND", "white", 1);
  setenv ("PGPLOT_FOREGROUND", "blue", 1);
  CHECK (SAYS (0, "", "make", "paper", "--foreground", "red"));
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  strcpy (request.name, "paper");
  screen = _giza_screen_open (&request, &page);
  CHECK (screen && page.background[1] == 1. && page.foreground[0] == 1.
         && page.foreground[2] == 0.);
  CHECK (_giza_screen_close (screen) == 0);

  CHECK (SAYS (2, "Usage", "make"));
  CHECK (SAYS (2, "Usage", "make", "a", "b"));
  CHECK (SAYS (2, "Usage", "make", "a", "--size"));
  CHECK (SAYS (2, "Usage", "no-command"));
  CHECK (SAYS (2, "no option --help", "make", "--help"));
  CHECK (SAYS (2, "no option -x", "make", "-x", "--size", "300x200"));
  CHECK (SAYS (2, "-x is no option", "make", "a", "-x"));
  CHECK (SAYS (2, "Usage", "destroy"));
  CHECK (SAYS (2, "Usage", "list", "more"));
  CHECK (SAYS (2, "--size", "make", "a", "--size", "12"));
  CHECK (SAYS (2, "--size", "make", "a", "--size", "0x10"));
  CHECK (SAYS (2, "--size", "make", "a", "--size", "100000x10"));
  CHECK (SAYS (2, "--size", "make", "a", "--size", "16000x16000"));
  CHECK (SAYS (2, "--position", "make", "a", "--position", "3,b"));
  CHECK (SAYS (2, "no such color", "make", "a", "--background", "no such color"));
  CHECK (SAYS (2, "#12345g", "make", "a", "--foreground", "#12345g"));
  CHECK (COMMAND (output, "list") == 0 && output && strcmp (output, "icon\npaper\n") == 0);
  free (output);

  stop_program ();
}

/* The program ends some time after the last window was closed and the last connection ended,
 * and not before */
static void
check_idle (void)
{
  giza_screen_event_t event;
  giza_screen_t *screen;

  stop_program ();
  setenv ("GIZA_WINDOW_IDLE", "1", 1);
  CHECK (draw ("idle", 1, 0, 1) == 0);
  memset (&event, 0, sizeof (event));
  strcpy (event.name, "idle");
  event.kind = GIZA_EVENT_CLOSE;

  pause_for (1.5);
  CHECK (send_signal (last_started (), 0));

  /* it does not end as long as there is a connection */
  screen = open_window ("idle", 1);
  CHECK (act (event) == 0);
  pause_for (1.5);
  CHECK (send_lines (screen, 1, 1));
  CHECK (_giza_screen_close (screen) == 0);
  CHECK (ends_within (last_started (), 10.));
  CHECK (_giza_screen_connect (NULL, 0) == GIZA_SCREEN_NOBODY);
  unsetenv ("GIZA_WINDOW_IDLE");
}

/* Until the program ends a closed window has its drawing, and each use of it gives the program
 * the whole time again. Whoever comes back too late finds another program, which is right, so
 * a machine that is that slow shows nothing here. */
static void
check_closed (void)
{
  const double idle = 4., pause = 2.5;
  giza_screen_event_t event;
  int i, before, is_late = 0;

  memset (&event, 0, sizeof (event));
  strcpy (event.name, "closed");
  event.kind = GIZA_EVENT_CLOSE;
  setenv ("GIZA_WINDOW_IDLE", "4", 1);
  CHECK (draw ("closed", 1, 0, 1) == 0);
  before = count_starts ();
  for (i = 1; i < 3; i++)
    {
      const double since = _giza_seconds ();

      CHECK (act (event) == 0);
      pause_for (pause);
      CHECK (draw ("closed", 1, i, 1) == 0);
      is_late |= _giza_seconds () - since >= idle;
    }
  if (is_late)
    fprintf (stderr, "This machine is too slow to look at a window that was closed\n");
  else
    {
      CHECK (count_starts () == before);
      CHECK (count_lines ("closed") == 3);
    }
  stop_program ();
  unsetenv ("GIZA_WINDOW_IDLE");
}

/*************************************************************
 *
 *  The test
 *
 *************************************************************/

static void
set_up (void)
{
  static const char script[] = "#!/bin/sh\necho $$ >>\"$GIZA_TEST_STARTS\"\n"
    "exec \"$GIZA_TEST_PROGRAM\" \"$@\"\n";
  char program[80];
  FILE *file;

  strcpy (directory, "/tmp/giza-window-XXXXXX");
  if (!mkdtemp (directory))
    {
      perror (directory);
      exit (1);
    }
  snprintf (starts_file, sizeof (starts_file), "%s/starts", directory);
  snprintf (program, sizeof (program), "%s/program", directory);
  file = fopen (program, "w");
  CHECK (file && fputs (script, file) >= 0 && fclose (file) == 0 && chmod (program, 0700) == 0);
  setenv ("GIZA_TEST_STARTS", starts_file, 1);
  setenv ("GIZA_TEST_PROGRAM", WINDOW_PROGRAM, 1);
  setenv ("GIZA_WINDOW_PROGRAM", program, 1);
  setenv ("GIZA_WINDOW_DIR", directory, 1);
  setenv ("GIZA_WINDOW_TEST", "1", 1);
  setenv ("SDL_VIDEO_DRIVER", "dummy", 1);
  unsetenv ("GIZA_WINDOW_IDLE");
  setenv ("DISPLAY", ":91", 1);
  unsetenv ("WAYLAND_DISPLAY");
  unsetenv ("XDG_RUNTIME_DIR");
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
}

/* Stops what is left, which is nothing if all went well */
static void
clean_up (void)
{
  const char *const arguments[] = { "-rf", directory, NULL };

  CHECK (ends_soon (last_started ()));
  stop_all ();
  CHECK (wait_for (start ("/bin/rm", arguments, NULL)) == 0);
}

int
main (int argc, char *argv[])
{
  static const int deadly[] = {
    SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL, SIGTRAP, SIGPIPE, SIGINT, SIGQUIT, SIGTERM, SIGHUP
  };
  size_t i;

  self = realpath (argv[0], NULL);
  if (!self)
    {
      perror (argv[0]);
      return 1;
    }
  start_time = _giza_seconds ();
  if (argc > 1)
    return be_another_program (argv + 1, argc - 1);

  set_up ();
  set_interruptions (0);
  for (i = 0; i < sizeof (deadly) / sizeof (deadly[0]); i++)
    signal (deadly[i], watch);
  check_first ();
  check_nothing ();
  check_clear ();
  check_private ();
  check_events ();
  check_cursor ();
  check_many ();
  check_output ();
  check_directories ();
  check_displays ();
  check_successor ();
  check_reasons ();
  check_killed ();
  check_wrong_messages ();
  check_stuck ();
  check_many_messages ();
  check_busy ();
  check_owner ();
  check_version ();
  check_no_display ();
  check_no_program ();
  check_no_tests ();
  check_commands ();
  check_idle ();
  check_closed ();
  clean_up ();
  return failures;
}
