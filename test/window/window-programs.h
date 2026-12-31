/* giza - a scientific plotting library built on cairo
 *
 * Helpers for the tests of windows, which start window programs and themselves, look at the
 * pictures of windows, and stop what is left.
 *
 * No window is shown, as SDL has its dummy driver. The window program is started through a
 * script that writes down its process id, so that a test knows how many there were, and stops
 * those that are left. A test that includes this has TEST_NAME and WINDOW_PROGRAM.
 */
#ifndef GIZA_TEST_WINDOW_PROGRAMS_H
#define GIZA_TEST_WINDOW_PROGRAMS_H

#include "check.h"
#include "giza-private.h"
#include "giza-screen-connect-private.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach_time.h>
#endif

/* Seconds after which the test gives up, and the most that a program has to wait for another
 * one that has ended */
#define MAX_SECONDS 100
#define SOON 2.

#define WIDTH 780
#define HEIGHT 512
#define UNITS_PER_INCH 85.

/* Lines go across the page, on every third row of pixels */
#define FIRST_ROW 2
#define ROWS_PER_LINE 3

#define MAX_STARTS 200

/* The most arguments that a program is started with */
#define MAX_ARGUMENTS 40

/* The most memory in megabytes that a window program may have. GIZA_TEST_MEGABYTES can be set
 * to another number, as a compiler can add checks that take more. */
#define MAX_MEGABYTES 900.

static char *self;                   /* this program */
static char directory[64];           /* that of the sockets */
static char starts_file[80];
static pid_t started[MAX_STARTS];    /* the window programs so far, or 0 for one that ended */
static volatile sig_atomic_t nstarted;
static pid_t others[20];             /* this program with arguments, until it is waited for */
static double start_time;
static char *said;                   /* what the last program has written */
static double most_megabytes = MAX_MEGABYTES;

/*************************************************************
 *
 *  Programs
 *
 *************************************************************/

static inline void
pause_for (double seconds)
{
  struct timespec time;

  time.tv_sec = (time_t) seconds;
  time.tv_nsec = (long) (1.e9 * (seconds - (double) time.tv_sec));
  while (nanosleep (&time, &time) != 0 && errno == EINTR)
    ;
}

/* The number of window programs that have been started. This can be called for a signal. */
static inline int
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
static inline pid_t
last_started (void)
{
  return count_starts () > 0 ? started[nstarted - 1] : 0;
}

/* Sends a signal to a process, or 0 to know whether it is there. Numbers that are not those of
 * a process have a meaning for the system: all processes of the test, or of the user. */
static inline int
send_signal (pid_t process, int signal_number)
{
  return process > 0 && kill (process, signal_number) == 0;
}

/* Whether a window program ends in some seconds. Its number can be that of another process
 * later. */
static inline int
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

static inline int
ends_soon (pid_t process)
{
  return ends_within (process, SOON);
}

/* Stops what has not ended, also for a signal */
static inline void
stop_all (void)
{
  const int n = count_starts ();
  size_t i;

  for (i = 0; i < (size_t) n; i++)
    send_signal (started[i], SIGKILL);
  for (i = 0; i < sizeof (others) / sizeof (others[0]); i++)
    send_signal (others[i], SIGKILL);
}

#ifndef __APPLE__
/* Reads what /proc has in a file about a process, which is nothing if that has ended. The system
 * says that these files are empty. This can be called for a signal. */
static inline void
read_about (pid_t process, const char *what, char *text, size_t size)
{
  char name[60];
  ssize_t n;
  int fd;

  snprintf (name, sizeof (name), "/proc/%d/%s", (int) process, what);
  fd = open (name, O_RDONLY);
  n = fd >= 0 ? read (fd, text, size - 1) : 0;
  if (fd >= 0)
    close (fd);
  text[n > 0 ? n : 0] = '\0';
}
#endif

/* The memory of a process in megabytes, or 0 if it is not known. This can be called for a
 * signal. */
static inline double
footprint (pid_t process)
{
#ifdef __APPLE__
  struct rusage_info_v2 info;

  if (process > 0 && proc_pid_rusage (process, RUSAGE_INFO_V2, (rusage_info_t *) &info) == 0)
    return (double) info.ri_phys_footprint / 1048576.;
  return 0.;
#else
  char text[200];
  int fields = 0, i;
  long pages = 0;

  read_about (process, "statm", text, sizeof (text));
  /* the second number is that of its pages in memory */
  for (i = 0; text[i] && fields < 2; i++)
    if (text[i] == ' ')
      fields++;
    else if (fields == 1)
      pages = 10 * pages + (text[i] - '0');
  return (double) pages * (double) sysconf (_SC_PAGESIZE) / 1048576.;
#endif
}

/* The seconds that a processor has worked for a process, or 0 if that is not known */
static inline double
work_seconds (pid_t process)
{
#ifdef __APPLE__
  struct rusage_info_v2 info;
  mach_timebase_info_data_t unit;

  if (process <= 0 || mach_timebase_info (&unit) != 0
      || proc_pid_rusage (process, RUSAGE_INFO_V2, (rusage_info_t *) &info) != 0)
    return 0.;
  return 1.e-9 * (double) (info.ri_user_time + info.ri_system_time) * unit.numer / unit.denom;
#else
  unsigned long in_program = 0, in_system = 0;
  char text[1000], *end;

  read_about (process, "stat", text, sizeof (text));
  /* they are 12 fields after the name of the program, which is in parentheses */
  end = strrchr (text, ')');
  if (end)
    sscanf (end + 1, " %*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &in_program,
            &in_system);
  return (double) (in_program + in_system) / (double) sysconf (_SC_CLK_TCK);
#endif
}

/* Called now and then. In some of the checks it also interrupts what the library waits for. */
static inline void
watch (int signal_number)
{
  static const char late[] = TEST_NAME ": too much time\n";
  static const char large[] = TEST_NAME ": too much memory\n";
  static const char killed[] = TEST_NAME ": ended by a signal\n";
  const int error = errno;
  const int is_large = signal_number == SIGALRM && footprint (last_started ()) > most_megabytes;
  const char *message = signal_number != SIGALRM ? killed : is_large ? large : late;

  if (signal_number == SIGALRM && !is_large && _giza_seconds () < start_time + MAX_SECONDS)
    {
      errno = error;
      return;
    }
  stop_all ();
  if (write (STDERR_FILENO, message, strlen (message)) < 0)
    _exit (2);
  _exit (1);
}

static inline void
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

/* Starts a program, with its output in a file if there is a name for that. Its input is some
 * empty lines. */
static inline pid_t
start (const char *program, const char *const *arguments, const char *output)
{
  const char *all[MAX_ARGUMENTS + 2] = { program };
  const pid_t process = (fflush (NULL), fork ());
  char name[100];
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
  for (i = 0; i < MAX_ARGUMENTS && arguments[i]; i++)
    all[i + 1] = arguments[i];
  snprintf (name, sizeof (name), "%s/input", directory);
  dup2 (open (name, O_RDONLY), STDIN_FILENO);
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
static inline int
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

static inline int
says (const char *text)
{
  if (said && strstr (said, text))
    return 1;
  fprintf (stderr, "\"%s\" is not in: %.1000s\n", text, said ? said : "");
  return 0;
}

/* Waits until a program that is running has written a line, which can only be there once */
static inline void
wait_until_said (const char *output, const char *line)
{
  const double until = _giza_seconds () + 20.;

  do
    {
      pause_for (0.005);
      free (said);
      said = slurp (output);
    }
  while (count (said, line) == 0 && _giza_seconds () < until);
  CHECK (count (said, line) == 1);
}

/* Starts a program that says when it is ready, and waits for that */
static inline pid_t
start_and_wait (const char *const *arguments, char *output, size_t size)
{
  pid_t process;

  snprintf (output, size, "%s/program-output", directory);
  unlink (output);
  process = start (self, arguments, output);
  wait_until_said (output, "ready\n");
  return process;
}

/* Lets a program go on that waits for a file */
static inline void
let_go (const char *name)
{
  close (open (name, O_WRONLY | O_CREAT, 0600));
}

/* Waits for the check that has started this program. It gives up after some time. */
static inline void
wait_for_file (const char *name)
{
  const double until = _giza_seconds () + 20.;

  while (access (name, F_OK) != 0 && _giza_seconds () < until)
    pause_for (0.005);
}

/* A command of the window program: its status, and what it writes, which the caller frees */
static inline int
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
static inline int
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

static inline void
stop_program (void)
{
  CHECK (SAYS (0, "", "stop"));
  CHECK (ends_soon (last_started ()));
}

/*************************************************************
 *
 *  Windows
 *
 *************************************************************/

/* What a message about a window has */
static inline giza_bytes_t
name_contents (const char *name)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };

  _giza_put_text (&contents, name);
  return contents;
}

static inline cairo_status_t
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
static inline cairo_surface_t *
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

static inline uint32_t
pixel (cairo_surface_t *picture, int x, int y)
{
  uint32_t value;

  memcpy (&value, cairo_image_surface_get_data (picture)
          + y * cairo_image_surface_get_stride (picture) + 4 * x, 4);
  return value & 0xffffff;
}

/* The number of pixels that are not equal in two pictures, or all if they have two sizes */
static inline int
count_different (cairo_surface_t *a, cairo_surface_t *b)
{
  const int width = a ? cairo_image_surface_get_width (a) : 0;
  const int height = a ? cairo_image_surface_get_height (a) : 0;
  int x, y, n = 0;

  if (!a || !b || width != cairo_image_surface_get_width (b)
      || height != cairo_image_surface_get_height (b))
    return INT_MAX;
  for (y = 0; y < height; y++)
    for (x = 0; x < width; x++)
      n += pixel (a, x, y) != pixel (b, x, y);
  return n;
}

/* The number of lines in a window, or -1 if there is no such window or anything else in it */
static inline int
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

/* The number of programs that wait for the cursor of a window, or -1 if there is no window */
static inline int
count_waiting (const char *window)
{
  const int fd = _giza_screen_connect (NULL, 0);
  giza_message_t answer;
  giza_reader_t reader;
  giza_screen_name_t name;
  int n = -1;

  if (fd < 0)
    return -1;
  if (_giza_screen_ask (fd, GIZA_MESSAGE_LIST, NULL, GIZA_MESSAGE_NAMES, &answer) == 0)
    {
      for (reader = _giza_message_contents (&answer); reader.left > 0 && !reader.error;)
        {
          _giza_read_screen_name (&reader, &name);
          if (strcmp (name.name, window) == 0)
            n = name.nwaiting;
        }
      _giza_message_free (&answer);
    }
  close (fd);
  return n;
}

/* Whether so many programs soon wait for the cursor of a window */
static inline int
is_waited_for (const char *window, int n)
{
  const double until = _giza_seconds () + 2. * SOON;

  while (count_waiting (window) != n)
    {
      if (_giza_seconds () > until)
        {
          fprintf (stderr, "%d programs wait for the cursor of %s, and not %d\n",
                   count_waiting (window), window, n);
          return 0;
        }
      pause_for (0.005);
    }
  return 1;
}

/* Does something in a window as if the user had */
static inline int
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

static inline giza_screen_event_t
event_in (const char *window, giza_screen_event_kind_t kind)
{
  giza_screen_event_t event;

  memset (&event, 0, sizeof (event));
  snprintf (event.name, sizeof (event.name), "%s", window);
  event.kind = kind;
  return event;
}

static inline void
resize (const char *window, int width, int height)
{
  giza_screen_event_t event = event_in (window, GIZA_EVENT_RESIZE);

  event.width = width;
  event.height = height;
  CHECK (act (event) == 0);
}

static inline void
close_window (const char *window)
{
  CHECK (act (event_in (window, GIZA_EVENT_CLOSE)) == 0);
}

static inline int
has_size (cairo_surface_t *picture, int width, int height)
{
  return picture && cairo_image_surface_get_width (picture) == width
    && cairo_image_surface_get_height (picture) == height;
}

/* Whether the picture of a window soon has a size. It gets that of the window some time after the
 * user has stopped to change it. */
static inline int
has_size_soon (const char *window, int width, int height)
{
  const double until = _giza_seconds () + SOON;
  int is_good;

  do
    {
      cairo_surface_t *picture = get_picture (window);

      is_good = has_size (picture, width, height);
      if (picture)
        cairo_surface_destroy (picture);
    }
  while (!is_good && _giza_seconds () < until && (pause_for (0.01), 1));
  return is_good;
}

/* The number of windows that are private or not, and of those that the user has closed */
static inline void
count_windows (int *private_ones, int *named, int *closed)
{
  const int fd = _giza_screen_connect (NULL, 0);
  giza_message_t answer;
  giza_reader_t reader;
  giza_screen_name_t name;

  *private_ones = *named = *closed = 0;
  CHECK (fd >= 0);
  if (fd < 0)
    return;
  if (_giza_screen_ask (fd, GIZA_MESSAGE_LIST, NULL, GIZA_MESSAGE_NAMES, &answer) == 0)
    {
      for (reader = _giza_message_contents (&answer); reader.left > 0 && !reader.error;)
        {
          _giza_read_screen_name (&reader, &name);
          *(name.is_private ? private_ones : named) += 1;
          *closed += name.is_closed;
        }
      CHECK (!reader.error);
      _giza_message_free (&answer);
    }
  close (fd);
}

/* Listens where the window program would, or the program that has one window */
static inline int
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
static inline int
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
        300, 200, UNITS_PER_INCH, { 0., 0., 0. }, { 1., 0., 0. }, 0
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
              _giza_message_send (fd, GIZA_MESSAGE_WELCOME, &contents, 0.);
            }
          else if (type == GIZA_MESSAGE_OPEN)
            {
              _giza_put_screen_page (&contents, &page);
              _giza_message_send (fd, GIZA_MESSAGE_OPENED, &contents, 0.);
            }
          else if (type == GIZA_MESSAGE_MAKE)
            /* without the text that this answer has */
            _giza_message_send (fd, GIZA_MESSAGE_MADE, NULL, 0.);
          else if (type != GIZA_MESSAGE_STEPS)
            _giza_message_send (fd, GIZA_MESSAGE_DONE, NULL, 0.);
        }
      _giza_message_free (&message);
      free (contents.data);
      close (fd);
    }
  return 0;
}

/*************************************************************
 *
 *  A test
 *
 *************************************************************/

/* Writes a file in the directory that can be run, if it is a script */
static inline void
write_file (const char *name, const char *text)
{
  char path[100];
  FILE *file;

  snprintf (path, sizeof (path), "%s/%s", directory, name);
  file = fopen (path, "w");
  CHECK (file && fputs (text, file) >= 0 && fclose (file) == 0 && chmod (path, 0700) == 0);
}

/* Gives the programs that this test starts a place and a home directory of their own, and stops
 * them if it gets stuck or ends. GIZA_TEST_RUNNER can be a command that runs the window program,
 * such as one that limits its memory. */
static inline void
set_up (void)
{
  static const int deadly[] = {
    SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL, SIGTRAP, SIGPIPE, SIGINT, SIGQUIT, SIGTERM, SIGHUP
  };
  const char *megabytes = getenv ("GIZA_TEST_MEGABYTES");
  char program[100];
  size_t i;

  strcpy (directory, "/tmp/giza-window-XXXXXX");
  if (!mkdtemp (directory))
    {
      perror (directory);
      exit (1);
    }
  if (megabytes)
    most_megabytes = atof (megabytes);
  snprintf (starts_file, sizeof (starts_file), "%s/starts", directory);
  snprintf (program, sizeof (program), "%s/program", directory);
  write_file ("program", "#!/bin/sh\nexec $GIZA_TEST_RUNNER \"$0-itself\" \"$@\"\n");
  write_file ("program-itself", "#!/bin/sh\necho $$ >>\"$GIZA_TEST_STARTS\"\n"
                "exec \"$GIZA_TEST_PROGRAM\" \"$@\"\n");
  write_file ("input", "\n\n\n\n\n\n\n\n\n\n\n\n");
  setenv ("GIZA_TEST_STARTS", starts_file, 1);
  setenv ("GIZA_TEST_PROGRAM", WINDOW_PROGRAM, 1);
  setenv ("GIZA_WINDOW_PROGRAM", program, 1);
  setenv ("GIZA_WINDOW_DIR", directory, 1);
  setenv ("HOME", directory, 1);
  setenv ("GIZA_WINDOW_TEST", "1", 1);
  setenv ("SDL_VIDEO_DRIVER", "dummy", 1);
  unsetenv ("GIZA_WINDOW_IDLE");
  unsetenv ("GIZA_WINDOW_SOCKET");
  unsetenv ("SSH_CONNECTION");
  setenv ("DISPLAY", ":91", 1);
  unsetenv ("WAYLAND_DISPLAY");
  unsetenv ("XDG_RUNTIME_DIR");
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");

  set_interruptions (0);
  for (i = 0; i < sizeof (deadly) / sizeof (deadly[0]); i++)
    signal (deadly[i], watch);
}

/* Stops what is left, which is nothing if all went well */
static inline void
clean_up (void)
{
  const char *const arguments[] = { "-rf", directory, NULL };

  CHECK (ends_soon (last_started ()));
  stop_all ();
  CHECK (wait_for (start ("/bin/rm", arguments, NULL)) == 0);
}

#endif
