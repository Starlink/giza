/* giza - a scientific plotting library built on cairo
 *
 * Test the cursor of windows: programs that wait for the user, what they get for the keys and
 * buttons that are pressed in a window that is not shown, and the band that is drawn.
 *
 * With arguments this is one of those programs, which does one thing for each argument.
 */

#include <cpgplot.h>
#include <giza.h>

#define TEST_NAME "test-window-cursor"
#include "window-programs.h"

#include <setjmp.h>

/* What SDL calls the keys and the modifiers of this test */
#define KEY_RETURN '\r'
#define KEY_ESCAPE 27
#define KEY_BACKSPACE 8
#define KEY_RIGHT 0x4000004f
#define KEY_LEFT 0x40000050
#define KEY_DOWN 0x40000051
#define KEY_UP 0x40000052
#define KEYPAD_ENTER 0x40000058
#define KEYPAD_2 0x4000005a
#define KEYPAD_4 0x4000005c
#define KEYPAD_6 0x4000005e
#define KEYPAD_8 0x40000060
#define KEY_SHIFT 0x400000e1
#define SHIFT 1
#define CONTROL 0x40
#define COMMAND_KEY 0x400

/* The most points that a program marks */
#define MAX_POINTS 20

/* More points than a program sends with a band */
#define MANY_POINTS 9000

/* After so many bytes a program that passes them on is in the first long message */
#define LONG_MESSAGE 4096

/* The most of a second that waiting programs may work in a second. One that looks for something to
 * do all the time takes all of it. The dummy driver of SDL looks about a thousand times a second,
 * which takes up to 0.05 of it. */
#define MOST_WORK 0.2

/*************************************************************
 *
 *  This program with arguments
 *
 *************************************************************/

/* The Fortran module has it, but giza.h does not */
void giza_mark_line_char_float (int maxpts, int *npts, float *xpts, float *ypts, char *ch);

static int alarm_pipe[2];            /* it can be read after SIGUSR1 */
static int nanswers;
static int nmore = MAX_POINTS;       /* points that can be marked after those that are there */
static sigjmp_buf way_out;           /* of an action, for SIGALRM */

/* The coordinates of the world are the pixels of the page, with y downwards */
static void
use_pixels (void)
{
  float x1, x2, y1, y2;

  cpgsvp (0.f, 1.f, 0.f, 1.f);
  cpgqvsz (3, &x1, &x2, &y1, &y2);
  cpgswin (0.f, x2, y2, 0.f);
}

static void
ring_alarm (int signal_number)
{
  (void) signal_number;
  if (write (alarm_pipe[1], "", 1) < 0)
    _exit (2);
}

static void
say_answer (int status, int key, float x, float y)
{
  printf ("%d: %d %d %.3f %.3f\n", ++nanswers, status, key, x, y);
  fflush (stdout);
}

static void
say_movement (double *x, double *y, int *mode)
{
  printf ("moved to %g %g, mode %d\n", *x, *y, *mode);
  fflush (stdout);
}

/* A line with a routine of Giza that returns at each key that it does not know. This asks again
 * with the points that there are, until the line is complete. As in Fortran the key is a single
 * character, and what follows it in memory is something else. */
static void
mark_until_done (int most, int *npoints, float *x, float *y)
{
  char key[2] = { '\0', '#' };

  do
    {
      key[0] = 'x';
      giza_mark_line_char_float (most, npoints, x, y, key);
      if (key[0] == '?')
        printf ("unknown\n");
      if (key[1] != '#')
        printf ("more than a key\n");
    }
  while (key[0] == '?');
}

/* PGCURS with a place to start at, or PGBAND with all that it has */
static void
ask_for_key (const char *arguments)
{
  float x = -1.f, y = -1.f, xref = 0.f, yref = 0.f;
  char key = '?';
  int mode, is_placed, status;

  if (sscanf (arguments, "%d,%d,%f,%f,%f,%f", &mode, &is_placed, &xref, &yref, &x, &y) == 6)
    status = cpgband (mode, is_placed, xref, yref, &x, &y, &key);
  else
    {
      if (sscanf (arguments, "%f,%f", &x, &y) != 2)
        exit (2);
      status = cpgcurs (&x, &y, &key);
    }
  say_answer (status, (unsigned char) key, x, y);
}

/* Marks points after some that are there, on a line from (300, 300) to the right */
static void
mark (const char *how, int npoints)
{
  static float x[MANY_POINTS + MAX_POINTS], y[MANY_POINTS + MAX_POINTS];
  const int npoints_before = npoints;
  int most, i;

  for (i = 0; i < npoints; i++)
    {
      x[i] = 300.5f + 50.f * (float) (i % (2 * MAX_POINTS));
      y[i] = 300.5f;
    }
  most = npoints + nmore;
  if (strcmp (how, "line") == 0)
    cpglcur (most, &npoints, x, y);
  else if (strcmp (how, "char") == 0)
    mark_until_done (most, &npoints, x, y);
  else if (strcmp (how, "sorted") == 0)
    giza_mark_line_ordered_float (most, &npoints, x, y);
  else if (strcmp (how, "ordered") == 0)
    cpgncur (most, &npoints, x, y, 2);
  else
    cpgolin (most, &npoints, x, y, 2);
  printf ("points:");
  for (i = npoints_before > MAX_POINTS ? npoints_before - 1 : 0; i < npoints; i++)
    printf (" %.1f,%.1f", x[i], y[i]);
  printf ("\n");
  fflush (stdout);
}

static void
jump_out (int signal_number)
{
  (void) signal_number;
  siglongjmp (way_out, 1);
}

/* The next socket of this program after some file that leads to a window program, or -1 */
static int
next_socket (int fd)
{
  while (++fd < 100)
    {
      struct sockaddr_un address;
      socklen_t length = sizeof (address);

      if (getpeername (fd, (struct sockaddr *) &address, &length) == 0
          && address.sun_family == AF_UNIX)
        return fd;
    }
  return -1;
}

/* Sets how many bytes these sockets take before somebody reads them. Without that it depends on
 * the system: about 200000 on Linux, and 8000 on macOS. Linux doubles the number. */
static void
limit_sockets (int size)
{
  int fd, n = 0;

  for (fd = next_socket (STDERR_FILENO); fd >= 0; fd = next_socket (fd))
    n += setsockopt (fd, SOL_SOCKET, SO_SNDBUF, &size, sizeof (size)) == 0;
  printf ("limited %d\n", n);
  fflush (stdout);
}

/* Fills these sockets, while the window program does not read them */
static void
fill_sockets (void)
{
  static const unsigned char bytes[4096];
  const giza_socket_status_t wait = GIZA_SOCKET_WAIT;
  int fd, n = 0;

  for (fd = next_socket (STDERR_FILENO); fd >= 0; fd = next_socket (fd))
    {
      size_t size, written;

      for (size = sizeof (bytes); size > 0; size /= 2)
        do
          written = 0;
        while (_giza_write_bytes (fd, bytes, size, &written) != wait);
      n++;
    }
  printf ("filled %d\n", n);
  fflush (stdout);
}

static int do_action (const char *argument);

/* Does something that never ends by itself, until SIGALRM comes. Then this program goes on after
 * a jump, as those do that let the user stop a command with control-C. */
static int
do_until_alarm (const char *argument)
{
  static int njumps;

  if (sigsetjmp (way_out, 1) == 0)
    {
      signal (SIGALRM, jump_out);
      printf ("until alarm\n");
      fflush (stdout);
      do_action (argument);
      return 3;
    }
  signal (SIGALRM, SIG_IGN);
  printf ("jump %d\n", ++njumps);
  fflush (stdout);
  return 0;
}

/* Does what an argument says: a name, and = and a value */
static int
do_action (const char *argument)
{
  const char *value = strchr (argument, '=') ? strchr (argument, '=') + 1 : "";
  const size_t length = strcspn (argument, "=");
  int i;

#define IS(name) (strlen (name) == length && strncmp (argument, name, length) == 0)
  if (IS ("open"))
    return cpgopen (value) <= 0;
  if (IS ("begin"))
    cpgbbuf ();
  else if (IS ("ask"))
    ask_for_key (value);
  else if (IS ("click"))
    say_answer (giza_wait_fd_or_click (alarm_pipe[0]), 0, 0.f, 0.f);
  else if (IS ("close"))
    cpgclos ();
  else if (IS ("color"))
    cpgsci (atoi (value));
  else if (IS ("erase"))
    cpgeras ();
  else if (IS ("fill"))
    fill_sockets ();
  else if (IS ("limit"))
    limit_sockets (atoi (value));
  else if (IS ("char") || IS ("line") || IS ("ordered") || IS ("sorted")
           || IS ("unordered"))
    {
      char how[20];

      snprintf (how, sizeof (how), "%.*s", (int) length, argument);
      mark (how, atoi (value));
    }
  else if (IS ("lines"))
    for (i = 0; i < atoi (value); i++)
      {
        const float y = (float) (FIRST_ROW + ROWS_PER_LINE * i) + 0.5f;

        cpgmove (0.f, y);
        cpgdraw (20000.f, y);
      }
  else if (IS ("more"))
    nmore = atoi (value);
  else if (IS ("motion"))
    giza_set_motion_callback (say_movement);
  else if (IS ("page"))
    cpgpage ();
  else if (IS ("paper"))
    cpgpap (4.f, 0.5f);
  else if (IS ("pixels"))
    use_pixels ();
  else if (IS ("wide"))
    {
      cpgsvp (0.f, 1.f, 0.f, 1.f);
      cpgswin (0.f, 10.f * WIDTH, HEIGHT, 0.f);
    }
  else if (IS ("plot"))
    {
      cpgsfs (1);
      cpgrect (100.f, 500.f, 100.f, 400.f);
      cpgsch (4.f);
      cpgtext (50.f, 480.f, "Some text");
    }
  else if (IS ("point"))
    {
      float x, y;

      if (sscanf (value, "%f,%f", &x, &y) != 2)
        return 2;
      cpgpt1 (x, y, 2);
    }
  else if (IS ("dashes"))
    cpgsls (2);
  else if (IS ("query"))
    {
      char answer[80];
      int size = sizeof (answer);

      cpgqinf (value, answer, &size);
      printf ("%s [%s]\n", value, answer);
      fflush (stdout);
    }
  else if (IS ("say"))
    {
      printf ("%s\n", value);
      fflush (stdout);
    }
  else if (IS ("select"))
    cpgslct (atoi (value));
  else if (IS ("until-alarm"))
    return do_until_alarm (value);
  else if (IS ("update"))
    cpgupdt ();
  else if (IS ("wait"))
    wait_for_file (value);
  else
    return 2;
#undef IS
  return 0;
}

/* Passes on what a program says to the window program, and the answers, as ssh does it between two
 * machines. Ends with the first of the two connections. If it stops once, that is in the middle of
 * the first long message of the program, until SIGUSR1 comes. The short ones before it have much
 * less than LONG_MESSAGE bytes together, and it has much more. */
static int
relay (const char *path, int stops)
{
  struct sockaddr_un here, there;
  struct pollfd ends[2];
  const int listener = socket (AF_UNIX, SOCK_STREAM, 0);
  char part[4096];
  size_t nread = 0;
  int i;

  memset (&here, 0, sizeof (here));
  here.sun_family = AF_UNIX;
  there = here;
  snprintf (here.sun_path, sizeof (here.sun_path), "%s", path);
  if (_giza_screen_socket (NULL, there.sun_path, sizeof (there.sun_path)) != 0
      || bind (listener, (const struct sockaddr *) &here, sizeof (here)) != 0
      || listen (listener, 1) != 0)
    return 1;
  printf ("ready\n");
  fflush (stdout);

  ends[0].fd = accept (listener, NULL, NULL);
  ends[1].fd = socket (AF_UNIX, SOCK_STREAM, 0);
  ends[0].events = ends[1].events = POLLIN;
  if (connect (ends[1].fd, (const struct sockaddr *) &there, sizeof (there)) != 0)
    return 1;
  while (poll (ends, 2, -1) > 0)
    for (i = 0; i < 2; i++)
      if (ends[i].revents)
        {
          const ssize_t n = read (ends[i].fd, part, sizeof (part));

          if (n <= 0 || write (ends[1 - i].fd, part, (size_t) n) != n)
            return 0;
          if (i == 0)
            nread += (size_t) n;
          if (stops && nread >= LONG_MESSAGE)
            {
              stops = 0;
              printf ("stopped\n");
              fflush (stdout);
              while (read (alarm_pipe[0], part, 1) < 0 && errno == EINTR)
                ;
            }
        }
  return 1;
}

static int
be_program (char **arguments, int n)
{
  int i, status = 0;

  if (pipe (alarm_pipe) != 0)
    return 1;
  signal (SIGUSR1, ring_alarm);
  if (n == 2 && strncmp (arguments[0], "relay", 5) == 0)
    return relay (arguments[1], strcmp (arguments[0], "relay-stops") == 0);
  for (i = 0; i < n && status == 0; i++)
    status = do_action (arguments[i]);
  if (status == 0)
    cpgend ();
  return status;
}

/*************************************************************
 *
 *  Programs that wait
 *
 *************************************************************/

/* A program, and the file with what it writes */
typedef struct
{
  pid_t process;
  char output[100];
} program_t;

static program_t
start_program (const char *const *arguments)
{
  static int number;
  program_t program;

  snprintf (program.output, sizeof (program.output), "%s/output-%d", directory, ++number);
  program.process = start (self, arguments, program.output);
  return program;
}

#define PROGRAM(...) start_program ((const char *const[]) { __VA_ARGS__, NULL })

/* Whether a program soon has an answer: its number, what the call returns, the key, and the
 * place, which has to be right to some part of a pixel */
static int
gets_near (const program_t *program, int number, int status, int key, double x, double y,
           double error)
{
  const double until = _giza_seconds () + SOON;
  char start_of_line[20];
  int found[2] = { -1, -1 };
  float place[2] = { -1.f, -1.f };
  const char *line = NULL;

  snprintf (start_of_line, sizeof (start_of_line), "%d: ", number);
  do
    {
      pause_for (0.002);
      free (said);
      said = slurp (program->output);
      line = said ? strstr (said, start_of_line) : NULL;
    }
  while (!(line && strchr (line, '\n')) && _giza_seconds () < until);
  if (line && sscanf (line, "%*d: %d %d %f %f", &found[0], &found[1], &place[0], &place[1]) == 4
      && found[0] == status && found[1] == key && fabs (place[0] - x) <= error
      && fabs (place[1] - y) <= error)
    return 1;
  fprintf (stderr, "answer %d is not %d %d %g %g in: %.1000s\n", number, status, key, x, y,
           said ? said : "nothing");
  return 0;
}

#define GETS(program, number, key, x, y) gets_near (&program, number, 1, key, x, y, 0.5)

/* After the end of the cursor the place is that which the program had */
#define GETS_NOTHING(program, number, x, y) gets_near (&program, number, 0, 0, x, y, 0.001)

/* Whether a program soon ends with a status */
static int
ends_with (const program_t *program, int status)
{
  const double start_of_wait = _giza_seconds ();
  const int found = wait_for (program->process);

  free (said);
  said = slurp (program->output);
  if (found == status && _giza_seconds () < start_of_wait + SOON)
    return 1;
  fprintf (stderr, "after %.2f s the status is %d and not %d of a program that says: %.1000s\n",
           _giza_seconds () - start_of_wait, found, status, said ? said : "nothing");
  return 0;
}

/*************************************************************
 *
 *  What the user does
 *
 *************************************************************/

static void
move_to (const char *window, double x, double y)
{
  giza_screen_event_t event = event_in (window, GIZA_EVENT_MOVE);

  event.x = x;
  event.y = y;
  CHECK (act (event) == 0);
}

static void
press_button (const char *window, int button, double x, double y)
{
  giza_screen_event_t event = event_in (window, GIZA_EVENT_BUTTON);

  event.code = button;
  event.x = x;
  event.y = y;
  CHECK (act (event) == 0);
}

/* Presses a key that SDL has a number for, and that writes some text or none */
static void
press_key (const char *window, int code, int modifiers, const char *text)
{
  giza_screen_event_t event = event_in (window, GIZA_EVENT_KEY);

  event.code = code;
  event.modifiers = modifiers;
  snprintf (event.text, sizeof (event.text), "%s", text);
  CHECK (act (event) == 0);
}

static void
type (const char *window, char key)
{
  const char text[2] = { key, '\0' };

  press_key (window, key, 0, text);
}

static int
is_closed (void)
{
  int private_ones, named, closed;

  count_windows (&private_ones, &named, &closed);
  return closed == 1;
}

/*************************************************************
 *
 *  The checks
 *
 *************************************************************/

/* What the buttons and the keys give, at the size of the page */
static void
check_keys (void)
{
  const program_t program = PROGRAM ("open=keys/GWM", "page", "pixels", "ask=300,200",
                                     "ask=300,200", "ask=300,200", "ask=300,200", "ask=300,200",
                                     "ask=300,200", "ask=300,200", "ask=300,200", "ask=300,200",
                                     "ask=300,200", "ask=300,200");
  int i;

  for (i = 1; i <= 3; i++)
    {
      CHECK (is_waited_for ("keys", 1));
      press_button ("keys", i, 100.5 + i, 50.25);
      CHECK (GETS (program, i, "ADX"[i - 1], 100.5 + i, 50.25));
    }

  /* other buttons, a modifier, and what is not one byte are ignored */
  CHECK (is_waited_for ("keys", 1));
  move_to ("keys", 640., 480.);
  press_button ("keys", 4, 1., 1.);
  press_button ("keys", 5, 1., 1.);
  press_key ("keys", KEY_SHIFT, SHIFT, "");
  press_key ("keys", 0xe9, 0, "\303\251");
  press_key ("keys", 'e', 0, "");
  move_to ("keys", 700., 30.);
  type ("keys", 'b');
  CHECK (GETS (program, 4, 'b', 700., 30.));

  CHECK (is_waited_for ("keys", 1));
  press_key ("keys", 'b', SHIFT, "B");
  CHECK (GETS (program, 5, 'B', 300., 200.));
  CHECK (is_waited_for ("keys", 1));
  type ("keys", ' ');
  CHECK (GETS (program, 6, ' ', 300., 200.));

  /* those that write nothing */
  CHECK (is_waited_for ("keys", 1));
  press_key ("keys", KEY_RETURN, 0, "");
  CHECK (GETS (program, 7, '\r', 300., 200.));
  CHECK (is_waited_for ("keys", 1));
  press_key ("keys", KEYPAD_ENTER, 0, "");
  CHECK (GETS (program, 8, '\r', 300., 200.));
  CHECK (is_waited_for ("keys", 1));
  press_key ("keys", KEY_ESCAPE, 0, "");
  CHECK (GETS (program, 9, 27, 300., 200.));
  CHECK (is_waited_for ("keys", 1));
  press_key ("keys", KEY_BACKSPACE, 0, "");
  CHECK (GETS (program, 10, 8, 300., 200.));
  CHECK (is_waited_for ("keys", 1));
  press_key ("keys", 'd', CONTROL, "");
  CHECK (GETS (program, 11, 4, 300., 200.));
  CHECK (ends_with (&program, 0));
}

#ifdef __APPLE__
/* The keys with Command are for the window, and not for the program that waits */
static void
check_command_keys (void)
{
  const program_t program = PROGRAM ("open=command/GWM", "page", "pixels", "ask=300,200",
                                     "ask=300,200", "ask=300,200");
  giza_screen_event_t quit;

  CHECK (is_waited_for ("command", 1));
  press_key ("command", 'm', COMMAND_KEY, "m");
  press_key ("command", 'c', COMMAND_KEY, "");
  press_key ("command", 'w', COMMAND_KEY | SHIFT, "W");
  press_key ("command", KEY_LEFT, COMMAND_KEY, "");
  CHECK (!is_closed ());
  type ("command", 'a');
  CHECK (GETS (program, 1, 'a', 300., 200.));

  CHECK (is_waited_for ("command", 1));
  press_key ("command", 'w', COMMAND_KEY, "w");
  CHECK (GETS_NOTHING (program, 2, 300., 200.));
  CHECK (is_waited_for ("command", 1));
  CHECK (!is_closed ());

  /* all windows go, and the program is told so once. The event may have no answer any more. */
  quit = event_in ("command", GIZA_EVENT_KEY);
  quit.code = 'q';
  quit.modifiers = COMMAND_KEY;
  act (quit);
  CHECK (GETS_NOTHING (program, 3, 300., 200.));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "%giza") == 1);
  CHECK (ends_soon (last_started ()));
}
#endif

/* The keys that move the cursor */
static void
check_arrows (void)
{
  const program_t program = PROGRAM ("open=arrows/GWM", "page", "pixels", "ask=300,200",
                                     "ask=300,200", "ask=300,200", "ask=5,506", "ask=300,200");

  CHECK (is_waited_for ("arrows", 1));
  press_key ("arrows", KEY_RIGHT, 0, "");
  press_key ("arrows", KEY_RIGHT, 0, "");
  press_key ("arrows", KEY_RIGHT, 0, "");
  press_key ("arrows", KEY_UP, 0, "");
  type ("arrows", 'a');
  CHECK (GETS (program, 1, 'a', 303., 199.));

  CHECK (is_waited_for ("arrows", 1));
  press_key ("arrows", KEY_LEFT, SHIFT, "");
  press_key ("arrows", KEY_LEFT, SHIFT, "");
  press_key ("arrows", KEY_DOWN, SHIFT, "");
  press_key ("arrows", KEY_DOWN, 0, "");
  type ("arrows", 'b');
  CHECK (GETS (program, 2, 'b', 280., 211.));

  /* on the keypad they do so unless they write a digit */
  CHECK (is_waited_for ("arrows", 1));
  press_key ("arrows", KEYPAD_4, 0, "");
  press_key ("arrows", KEYPAD_8, 0, "");
  press_key ("arrows", KEYPAD_8, SHIFT, "");
  press_key ("arrows", KEYPAD_2, 0, "");
  press_key ("arrows", KEYPAD_6, SHIFT, "");
  press_key ("arrows", KEYPAD_4, 0, "4");
  CHECK (GETS (program, 3, '4', 309., 190.));

  /* a step that would leave the page is not taken */
  CHECK (is_waited_for ("arrows", 1));
  press_key ("arrows", KEY_LEFT, SHIFT, "");
  press_key ("arrows", KEY_DOWN, SHIFT, "");
  press_key ("arrows", KEY_LEFT, 0, "");
  type ("arrows", 'c');
  CHECK (GETS (program, 4, 'c', 4., 506.));

  /* they go on from where the pointer is, and the pointer from there */
  CHECK (is_waited_for ("arrows", 1));
  move_to ("arrows", 400., 100.);
  press_key ("arrows", KEY_RIGHT, SHIFT, "");
  move_to ("arrows", 401., 102.);
  press_key ("arrows", KEY_UP, 0, "");
  type ("arrows", 'd');
  CHECK (GETS (program, 5, 'd', 401., 101.));
  CHECK (ends_with (&program, 0));
}

/* Places in windows that do not have the size of the page */
static void
check_sizes (void)
{
  static const struct { int width, height; } sizes[] = {
    { 2 * WIDTH, 2 * HEIGHT }, { 1000, 400 }, { 300, 600 }
  };
  const program_t program = PROGRAM ("open=sizes/GWM", "page", "pixels", "ask=0,0", "ask=0,0",
                                     "ask=700,500", "ask=0,0", "ask=0,0", "ask=700,500",
                                     "ask=0,0", "ask=0,0", "ask=700,500");
  int i, number = 0;

  CHECK (is_waited_for ("sizes", 1));
  for (i = 0; i < (int) (sizeof (sizes) / sizeof (sizes[0])); i++)
    {
      const int width = sizes[i].width, height = sizes[i].height;
      const double scale = fmin ((double) width / WIDTH, (double) height / HEIGHT);
      const double left = floor ((width - scale * WIDTH) / 2. + 1.e-6);
      const double top = floor ((height - scale * HEIGHT) / 2. + 1.e-6);

      resize ("sizes", width, height);
      CHECK (has_size_soon ("sizes", width, height));
      press_button ("sizes", 1, left + scale * 600., top + scale * 70.);
      CHECK (GETS (program, ++number, 'A', 600., 70.));

      /* the corners of the window, which are outside of the page in two of them */
      CHECK (is_waited_for ("sizes", 1));
      press_button ("sizes", 3, width - 1., 0.);
      CHECK (GETS (program, ++number, 'X', fmin ((width - 1. - left) / scale, WIDTH - 1), 0.));

      /* a step is a pixel of the page */
      CHECK (is_waited_for ("sizes", 1));
      press_key ("sizes", KEY_RIGHT, SHIFT, "");
      press_key ("sizes", KEY_RIGHT, 0, "");
      press_key ("sizes", KEY_UP, 0, "");
      type ("sizes", 'k');
      CHECK (gets_near (&program, ++number, 1, 'k', 711., 499., 0.001));
      if (number < 9)
        CHECK (is_waited_for ("sizes", 1));
    }
  CHECK (ends_with (&program, 0));
}

/* The pointer is put where the cursor is to be, also if the window has just got another size. A
 * pointer that is less than a pixel beside it has not moved. */
static void
check_pointer (void)
{
  static const char *const names[] = { "paper-1", "paper-2", "paper-3" };
  const double scale = 400. / HEIGHT, left = floor ((1000. - scale * WIDTH) / 2.);
  int i;

  for (i = 0; i < (int) (sizeof (names) / sizeof (names[0])); i++)
    {
      char device[40];
      program_t program;

      snprintf (device, sizeof (device), "open=%s/GWM", names[i]);
      program = PROGRAM (device, "paper", "page", "pixels", "lines=3", "ask=10,10");
      CHECK (is_waited_for (names[i], 1));
      move_to (names[i], 10.5, 9.5);
      type (names[i], 'a');
      CHECK (gets_near (&program, 1, 1, 'a', 10., 10., 0.001));
      CHECK (ends_with (&program, 0));
    }

  {
    const program_t program = PROGRAM ("open=resized/GWM", "page", "pixels", "say=drawn",
                                       "wait=resized-1", "ask=300,200");

    wait_until_said (program.output, "drawn\n");
    resize ("resized", 1000, 400);
    let_go ("resized-1");
    CHECK (is_waited_for ("resized", 1));
    CHECK (has_size_soon ("resized", 1000, 400));
    move_to ("resized", left + scale * 300. + 0.5, scale * 200. - 0.5);
    type ("resized", 'b');
    CHECK (gets_near (&program, 1, 1, 'b', 300., 200., 0.001));
    CHECK (ends_with (&program, 0));
    unlink ("resized-1");
  }
}

/* The arrow keys at the edges of the page, whose last pixels are at WIDTH - 1 and HEIGHT - 1 */
static void
check_edges (void)
{
  const program_t program = PROGRAM ("open=edges/GWM", "page", "pixels", "ask=300,512",
                                     "ask=780,200", "ask=780,512", "ask=300,200");

  CHECK (is_waited_for ("edges", 1));
  press_key ("edges", KEY_LEFT, 0, "");
  press_key ("edges", KEY_DOWN, 0, "");
  press_key ("edges", KEY_LEFT, SHIFT, "");
  type ("edges", 'a');
  CHECK (gets_near (&program, 1, 1, 'a', 289., HEIGHT - 1, 0.001));
  CHECK (is_waited_for ("edges", 1));
  press_key ("edges", KEY_UP, 0, "");
  press_key ("edges", KEY_RIGHT, 0, "");
  press_key ("edges", KEY_DOWN, SHIFT, "");
  type ("edges", 'b');
  CHECK (gets_near (&program, 2, 1, 'b', WIDTH - 1, 209., 0.001));
  CHECK (is_waited_for ("edges", 1));
  press_key ("edges", KEY_RIGHT, 0, "");
  press_key ("edges", KEY_DOWN, 0, "");
  press_key ("edges", KEY_LEFT, 0, "");
  press_key ("edges", KEY_UP, 0, "");
  type ("edges", 'c');
  CHECK (gets_near (&program, 3, 1, 'c', WIDTH - 2, HEIGHT - 2, 0.001));

  /* the pointer is to the right of the page */
  CHECK (is_waited_for ("edges", 1));
  resize ("edges", 1000, 400);
  CHECK (has_size_soon ("edges", 1000, 400));
  move_to ("edges", 990., 200.);
  press_key ("edges", KEY_UP, SHIFT, "");
  press_key ("edges", KEY_LEFT, 0, "");
  type ("edges", 'd');
  CHECK (gets_near (&program, 4, 1, 'd', WIDTH - 2, HEIGHT / 2. - 10., 0.001));
  CHECK (ends_with (&program, 0));
}

/* Whether a picture differs from another one only near a place, by less than some pixels in x
 * or in y */
static int
differs_near (cairo_surface_t *a, cairo_surface_t *b, int column, int row, int distance)
{
  int x, y, n = 0, nfar = 0;

  for (y = 0; y < cairo_image_surface_get_height (a); y++)
    for (x = 0; x < cairo_image_surface_get_width (a); x++)
      if (pixel (a, x, y) != pixel (b, x, y))
        {
          n++;
          nfar += abs (x - column) > distance && abs (y - row) > distance;
        }
  return n > 0 && nfar == 0;
}

/* The bands of all modes, which are there while a program waits, and follow the pointer */
static void
check_bands (void)
{
  program_t program = PROGRAM ("open=bands/GWM", "page", "pixels", "plot", "say=ready");
  cairo_surface_t *before, *after, *band, *moved;
  char ask[60];
  int mode;

  CHECK (ends_with (&program, 0));
  before = get_picture ("bands");
  for (mode = 0; mode <= 8; mode++)
    {
      snprintf (ask, sizeof (ask), "ask=%d,1,50,50,400,250", mode);
      program = PROGRAM ("open=bands/GWM/APPEND", "pixels", ask);
      CHECK (is_waited_for ("bands", 1));
      band = get_picture ("bands");
      CHECK ((count_different (before, band) > 0) == (mode > 0));
      if (mode == GIZA_BAND_CROSSHAIR)
        CHECK (differs_near (before, band, 400, 250, 2));
      move_to ("bands", 450., 350.);
      moved = get_picture ("bands");
      CHECK ((count_different (band, moved) > 0) == (mode > 0));
      if (mode == GIZA_BAND_CROSSHAIR)
        CHECK (differs_near (before, moved, 450, 350, 2));
      move_to ("bands", 400., 250.);
      cairo_surface_destroy (moved);
      moved = get_picture ("bands");
      CHECK (count_different (band, moved) == 0);
      type ("bands", 'a');
      CHECK (GETS (program, 1, 'a', 400., 250.));
      CHECK (ends_with (&program, 0));
      after = get_picture ("bands");
      CHECK (count_different (before, after) == 0);
      cairo_surface_destroy (after);
      cairo_surface_destroy (band);
      cairo_surface_destroy (moved);
    }
  cairo_surface_destroy (before);
}

/* A band has the color of lines, and its anchor can be far outside of the page */
static void
check_band_colour (void)
{
  const program_t program = PROGRAM ("open=color/GWM", "page", "pixels", "color=2",
                                     "ask=5,1,0,0,400,250", "ask=1,1,1e30,-1e30,400,250");
  cairo_surface_t *picture;
  uint32_t colour;

  CHECK (is_waited_for ("color", 1));
  picture = get_picture ("color");
  colour = pixel (picture, 700, 250) > pixel (picture, 700, 249) ? pixel (picture, 700, 250)
    : pixel (picture, 700, 249);
  CHECK (colour >> 16 > 0x40 && (colour & 0xffff) == 0);
  cairo_surface_destroy (picture);
  type ("color", 'a');
  CHECK (GETS (program, 1, 'a', 400., 250.));
  CHECK (is_waited_for ("color", 1));
  type ("color", 'b');
  CHECK (GETS (program, 2, 'b', 400., 250.));
  CHECK (ends_with (&program, 0));
}

/* Where the cursor starts */
static void
check_place (void)
{
  const program_t program = PROGRAM ("open=place/GWM", "page", "pixels",
                                     "ask=1,1,10,10,123.25,45.75", "ask=1,0,10,10,1,1",
                                     "ask=1,1,10,10,-50,9000", "ask=1,1,10,10,200,100",
                                     "ask=1,0,10,10,1,1", "ask=0,0");

  CHECK (is_waited_for ("place", 1));
  type ("place", 'a');
  CHECK (gets_near (&program, 1, 1, 'a', 123.25, 45.75, 0.001));

  /* without a place it is where it was */
  CHECK (is_waited_for ("place", 1));
  type ("place", 'b');
  CHECK (gets_near (&program, 2, 1, 'b', 123.25, 45.75, 0.001));

  /* one outside of the page is moved to its edge */
  CHECK (is_waited_for ("place", 1));
  type ("place", 'c');
  CHECK (gets_near (&program, 3, 1, 'c', 0., HEIGHT - 1, 0.001));

  /* the pointer moves, but not away */
  CHECK (is_waited_for ("place", 1));
  move_to ("place", 200.4, 99.7);
  type ("place", 'd');
  CHECK (gets_near (&program, 4, 1, 'd', 200., 100., 0.001));

  CHECK (is_waited_for ("place", 1));
  move_to ("place", 210., 100.);
  move_to ("place", 200.4, 99.7);
  type ("place", 'e');
  CHECK (gets_near (&program, 5, 1, 'e', 200.4, 99.7, 0.001));

  /* a click is where the pointer is, also if that has not said that it has moved */
  CHECK (is_waited_for ("place", 1));
  press_button ("place", 1, 350., 60.);
  CHECK (GETS (program, 6, 'A', 350., 60.));
  CHECK (ends_with (&program, 0));
}

/* The user closes a window while programs wait for its cursor */
static void
check_closed (void)
{
  const program_t program = PROGRAM ("open=closed/GWM", "page", "pixels", "plot",
                                     "ask=7,1,0,0,30,40", "wait=closed-1", "ask=7,1,0,0,30,40");
  program_t other;
  cairo_surface_t *picture;
  double start_of_wait;

  CHECK (is_waited_for ("closed", 1));
  other = PROGRAM ("open=closed/GWM/APPEND", "pixels", "ask=50,60");
  CHECK (is_waited_for ("closed", 2));
  start_of_wait = _giza_seconds ();
  close_window ("closed");
  CHECK (GETS_NOTHING (program, 1, 30., 40.));
  CHECK (GETS_NOTHING (other, 1, 50., 60.));
  CHECK (_giza_seconds () < start_of_wait + 1.);
  CHECK (is_closed ());
  CHECK (ends_with (&other, 0));
  CHECK (count (said, "giza") == 0);

  /* the next call opens it again, with what is in it */
  let_go ("closed-1");
  CHECK (is_waited_for ("closed", 1));
  CHECK (!is_closed ());
  picture = get_picture ("closed");
  CHECK (picture && pixel (picture, 300, 300) == 0xffffff);
  cairo_surface_destroy (picture);
  type ("closed", 'z');
  CHECK (GETS (program, 2, 'z', 30., 40.));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "giza") == 0);
  unlink ("closed-1");
}

/* There is no window any more, or no window program */
static void
check_gone (void)
{
  program_t program = PROGRAM ("open=gone/GWM", "page", "pixels", "ask=30,40", "ask=30,40",
                               "line=2");

  CHECK (is_waited_for ("gone", 1));
  CHECK (SAYS (0, "", "destroy", "gone"));
  CHECK (GETS_NOTHING (program, 1, 30., 40.));
  CHECK (GETS_NOTHING (program, 2, 30., 40.));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "The window gone was destroyed") == 1);
  CHECK (says ("points: 300.5,300.5 350.5,300.5\n"));

  program = PROGRAM ("open=gone/GWM", "page", "pixels", "ask=30,40", "ask=30,40");
  CHECK (is_waited_for ("gone", 1));
  stop_program ();
  CHECK (GETS_NOTHING (program, 1, 30., 40.));
  CHECK (GETS_NOTHING (program, 2, 30., 40.));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "The window program has stopped") == 1);

  program = PROGRAM ("open=gone/GWM", "page", "pixels", "ask=30,40");
  CHECK (is_waited_for ("gone", 1));
  CHECK (send_signal (last_started (), SIGKILL));
  CHECK (GETS_NOTHING (program, 1, 30., 40.));
  CHECK (ends_with (&program, 0));
  CHECK (ends_soon (last_started ()));
}

/* A program that waits is ended, and the next one gets the cursor */
static void
check_killed (void)
{
  static const int signals[] = { SIGKILL, SIGINT };
  program_t first = PROGRAM ("open=killed/GWM", "page", "pixels", "plot"), second;
  cairo_surface_t *before, *band, *after;
  size_t i;

  CHECK (ends_with (&first, 0));
  before = get_picture ("killed");
  for (i = 0; i < sizeof (signals) / sizeof (signals[0]); i++)
    {
      first = PROGRAM ("open=killed/GWM/APPEND", "pixels", "ask=2,1,50,50,400,300");
      CHECK (is_waited_for ("killed", 1));
      band = get_picture ("killed");
      CHECK (count_different (before, band) > 0);
      cairo_surface_destroy (band);
      second = PROGRAM ("open=killed/GWM/APPEND", "pixels", "ask=60,70");
      CHECK (is_waited_for ("killed", 2));
      CHECK (send_signal (first.process, signals[i]));
      CHECK (ends_with (&first, -signals[i]));
      CHECK (is_waited_for ("killed", 1));
      after = get_picture ("killed");
      CHECK (count_different (before, after) == 0);
      cairo_surface_destroy (after);
      type ("killed", 'n');
      CHECK (GETS (second, 1, 'n', 60., 70.));
      CHECK (ends_with (&second, 0));
    }

  /* one that does not have its turn yet */
  first = PROGRAM ("open=killed/GWM/APPEND", "pixels", "ask=30,40");
  CHECK (is_waited_for ("killed", 1));
  second = PROGRAM ("open=killed/GWM/APPEND", "pixels", "ask=60,70");
  CHECK (is_waited_for ("killed", 2));
  CHECK (send_signal (second.process, SIGKILL));
  CHECK (ends_with (&second, -SIGKILL));
  CHECK (is_waited_for ("killed", 1));
  type ("killed", 'o');
  CHECK (GETS (first, 1, 'o', 30., 40.));
  CHECK (ends_with (&first, 0));
  cairo_surface_destroy (before);
}

/* The connection to a program on another machine is lost while it waits for the cursor. It goes on
 * after an error, and the next program gets the cursor of the same window. */
static void
test_lost_connection (void)
{
  program_t program = PROGRAM ("open=lost/GWM", "page", "pixels", "plot"), connection, next;
  cairo_surface_t *before, *after;
  char path[100];

  CHECK (ends_with (&program, 0));
  before = get_picture ("lost");
  snprintf (path, sizeof (path), "%s/relay", directory);
  connection = PROGRAM ("relay", path);
  wait_until_said (connection.output, "ready\n");
  setenv ("GIZA_WINDOW_SOCKET", path, 1);
  program = PROGRAM ("open=lost/GWM/APPEND", "pixels", "ask=2,1,50,50,400,300", "ask=30,40");
  unsetenv ("GIZA_WINDOW_SOCKET");
  CHECK (is_waited_for ("lost", 1));
  next = PROGRAM ("open=lost/GWM/APPEND", "pixels", "ask=60,70");
  CHECK (is_waited_for ("lost", 2));

  CHECK (send_signal (connection.process, SIGKILL));
  CHECK (ends_with (&connection, -SIGKILL));
  CHECK (GETS_NOTHING (program, 1, 400., 300.));
  CHECK (GETS_NOTHING (program, 2, 30., 40.));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "The window program has stopped") == 1);

  CHECK (is_waited_for ("lost", 1));
  after = get_picture ("lost");
  CHECK (count_different (before, after) == 0);
  cairo_surface_destroy (after);
  cairo_surface_destroy (before);
  type ("lost", 'n');
  CHECK (GETS (next, 1, 'n', 60., 70.));
  CHECK (ends_with (&next, 0));
}

/* Whether a window soon has the cross hair of a program that waits with the cursor at some x. While
 * another wait has not ended yet, this tells that the new one has begun. */
static int
has_cross_soon (const char *window, int x)
{
  const double until = _giza_seconds () + 2. * SOON;
  int is_there;

  do
    {
      cairo_surface_t *picture = get_picture (window);

      is_there = pixel (picture, x, 20) + pixel (picture, x - 1, 20) > 0;
      cairo_surface_destroy (picture);
    }
  while (!is_there && _giza_seconds () < until && (pause_for (0.005), 1));
  return is_there;
}

/* A program jumps out of a wait for the cursor, or for a click, and goes on. The next thing that it
 * does in the window ends that wait, and what the user has done for it does not count, also if that
 * was to close the window. */
static void
check_jumps (void)
{
  const program_t program =
    PROGRAM ("open=jumps/GWM", "page", "pixels",
             "until-alarm=ask=30,40", "wait=jumps-1", "plot", "update", "wait=jumps-2", "ask=50,60",
             "until-alarm=ask=30,40", "until-alarm=ask=7,1,0,0,200,200", "ask=7,1,0,0,50,60",
             "until-alarm=ask=30,40", "wait=jumps-3", "ask=50,60",
             "until-alarm=click", "ask=7,1,0,0,50,60",
             "until-alarm=ask=30,40", "wait=jumps-4", "click", "ask=50,60",
             "until-alarm=ask=30,40");
  cairo_surface_t *picture;

  CHECK (is_waited_for ("jumps", 1));
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 1\n");
  CHECK (count_waiting ("jumps") == 1);
  let_go ("jumps-1");
  CHECK (is_waited_for ("jumps", 0));
  picture = get_picture ("jumps");
  CHECK (pixel (picture, 300, 200) == 0xffffff);
  cairo_surface_destroy (picture);
  let_go ("jumps-2");
  CHECK (is_waited_for ("jumps", 1));
  type ("jumps", 'a');
  CHECK (GETS (program, 1, 'a', 50., 60.));

  /* out of two waits, one after the other */
  CHECK (is_waited_for ("jumps", 1));
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 2\n");
  CHECK (has_cross_soon ("jumps", 200));
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 3\n");
  CHECK (has_cross_soon ("jumps", 50));
  type ("jumps", 'b');
  CHECK (GETS (program, 2, 'b', 50., 60.));

  /* the key comes when nobody waits for it any more */
  CHECK (is_waited_for ("jumps", 1));
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 4\n");
  type ("jumps", 'c');
  CHECK (count_waiting ("jumps") == 0);
  let_go ("jumps-3");
  CHECK (is_waited_for ("jumps", 1));
  type ("jumps", 'd');
  CHECK (GETS (program, 3, 'd', 50., 60.));

  CHECK (is_waited_for ("jumps", 1));
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 5\n");
  CHECK (has_cross_soon ("jumps", 50));
  type ("jumps", 'e');
  CHECK (GETS (program, 4, 'e', 50., 60.));

  /* the window is closed, and then nobody can click in it, but the cursor shows it again */
  CHECK (is_waited_for ("jumps", 1));
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 6\n");
  close_window ("jumps");
  let_go ("jumps-4");
  CHECK (gets_near (&program, 5, -1, 0, 0., 0., 0.));
  CHECK (is_waited_for ("jumps", 1));
  type ("jumps", 'f');
  CHECK (GETS (program, 6, 'f', 50., 60.));

  /* and the end of the program after a jump */
  CHECK (is_waited_for ("jumps", 1));
  CHECK (send_signal (program.process, SIGALRM));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "jump 7\n") == 1);
  CHECK (count (said, "giza") == 0);
  CHECK (count_waiting ("jumps") == 0);
}

/* A program jumps out of the question how large its page is on the screen, which the window program
 * has not answered yet, and goes on. That answer is not taken for the next one. */
static void
check_jump_out_of_measure (void)
{
  const program_t program =
    PROGRAM ("open=measured/GWM", "page", "pixels", "update", "say=drawn", "wait=measured-1",
             "until-alarm=query=PAGE PIXELS", "wait=measured-2", "query=WINDOW SIZE", "plot",
             "ask=50,60");
  cairo_surface_t *picture;

  wait_until_said (program.output, "drawn\n");
  CHECK (send_signal (last_started (), SIGSTOP));
  let_go ("measured-1");
  wait_until_said (program.output, "until alarm\n");
  pause_for (0.1);
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 1\n");
  CHECK (send_signal (last_started (), SIGCONT));
  let_go ("measured-2");
  CHECK (is_waited_for ("measured", 1));
  type ("measured", 'g');
  CHECK (GETS (program, 1, 'g', 50., 60.));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "PAGE PIXELS") == 0);
  CHECK (count (said, "WINDOW SIZE [9.17647059 6.02352941]\n") == 1);
  CHECK (count (said, "giza") == 0);
  picture = get_picture ("measured");
  CHECK (pixel (picture, 300, 200) == 0xffffff);
  cairo_surface_destroy (picture);
  unlink ("measured-1");
  unlink ("measured-2");
}

/* A program that has drawn in a window jumps out of PGCLOS, which waits until all is painted, while
 * the window program does not go on. Returns after the jump. */
static program_t
leave_close (const char *open, const char *then_1, const char *then_2, const char *then_3)
{
  const program_t program = PROGRAM (open, "page", "pixels", "plot", "update", "say=drawn",
                                     "wait=closing-1", "until-alarm=close", "wait=closing-2",
                                     then_1, then_2, then_3, "say=closed");

  wait_until_said (program.output, "drawn\n");
  CHECK (send_signal (last_started (), SIGSTOP));
  let_go ("closing-1");
  wait_until_said (program.output, "until alarm\n");
  pause_for (0.1);
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 1\n");
  unlink ("closing-1");
  return program;
}

/* After a jump out of PGCLOS the device is as it was before, and can be closed again. If the window
 * program still does not go on, that does not wait for it without end. */
static void
check_jump_out_of_close (void)
{
  program_t program = leave_close ("open=closing/GWM", "select=1", "close", "select=1");
  cairo_surface_t *picture;

  let_go ("closing-2");
  wait_until_said (program.output, "closed\n");
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "The window program does not answer") == 1);
  unlink ("closing-2");
  CHECK (send_signal (last_started (), SIGCONT));

  /* what was sent before the jump is in the window */
  picture = get_picture ("closing");
  CHECK (pixel (picture, 300, 200) == 0xffffff);
  cairo_surface_destroy (picture);

  /* the same with PGEND, after the window program has gone on, and with something drawn before it */
  program = leave_close ("open=closing/GWM", "point=600.5,200.5", "color=2", "point=700.5,200.5");
  CHECK (send_signal (last_started (), SIGCONT));
  let_go ("closing-2");
  wait_until_said (program.output, "closed\n");
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "giza") == 0);
  unlink ("closing-2");
  picture = get_picture ("closing");
  CHECK (pixel (picture, 300, 200) == 0xffffff && pixel (picture, 600, 200) == 0xffffff
         && pixel (picture, 700, 200) == 0xff0000);
  cairo_surface_destroy (picture);
}

/* A program that has left a wait for the cursor by a jump is closed while the window program does not
 * go on and has not read what was sent before. Then there is no room for the message that ends the
 * wait, for which the program does not wait without end either. */
static void
check_jump_without_room (void)
{
  program_t program = PROGRAM ("open=full/GWM", "page", "pixels", "until-alarm=ask=30,40",
                               "wait=full-1", "fill", "close", "say=closed");

  CHECK (is_waited_for ("full", 1));
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 1\n");
  CHECK (send_signal (last_started (), SIGSTOP));
  let_go ("full-1");
  wait_until_said (program.output, "closed\n");
  CHECK (send_signal (last_started (), SIGCONT));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "filled 1\n") == 1);
  CHECK (count (said, "The window program does not answer") == 1);
  unlink ("full-1");

  /* others go on, and get the cursor */
  program = PROGRAM ("open=full/GWM/APPEND", "pixels", "ask=60,70");
  CHECK (is_waited_for ("full", 1));
  type ("full", 'n');
  CHECK (GETS (program, 1, 'n', 60., 70.));
  CHECK (ends_with (&program, 0));
}

/* The user presses a key after a jump out of the wait for it, and then the window program ends */
static void
check_jump_and_end (void)
{
  const program_t program = PROGRAM ("open=ended/GWM", "page", "pixels", "until-alarm=ask=30,40",
                                     "wait=ended-1", "ask=50,60");

  CHECK (is_waited_for ("ended", 1));
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 1\n");
  type ("ended", 'a');
  stop_program ();
  let_go ("ended-1");
  CHECK (GETS_NOTHING (program, 1, 50., 60.));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "The window program has stopped") == 1);
}

/* A program jumps out of a message that is only half sent. Nothing that comes after it could be
 * understood, so the window is lost for this program, which does not wait for it any more. The
 * lines are one message of about 40000 bytes. The socket has no room for it while the other end
 * does not read, so the program is still in it when the signal comes. */
static void
check_jump_in_message (void)
{
  program_t program = PROGRAM ("open=half/GWM", "page"), connection;
  char path[100];

  CHECK (ends_with (&program, 0));
  snprintf (path, sizeof (path), "%s/relay", directory);
  unlink (path);
  connection = PROGRAM ("relay-stops", path);
  wait_until_said (connection.output, "ready\n");
  setenv ("GIZA_WINDOW_SOCKET", path, 1);
  program = PROGRAM ("open=half/GWM", "limit=4096", "begin", "page", "pixels", "lines=1000",
                     "until-alarm=update", "ask=30,40", "plot", "ask=50,60");
  unsetenv ("GIZA_WINDOW_SOCKET");
  wait_until_said (connection.output, "stopped\n");
  CHECK (send_signal (program.process, SIGALRM));
  wait_until_said (program.output, "jump 1\n");
  CHECK (send_signal (connection.process, SIGUSR1));
  CHECK (GETS_NOTHING (program, 1, 30., 40.));
  CHECK (GETS_NOTHING (program, 2, 50., 60.));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "limited 1\n") == 1);
  CHECK (count (said, "Error drawing in window") == 1);
  CHECK (says ("in the middle of a message"));
  CHECK (ends_with (&connection, 0));
}

/* Two programs get the cursor in the order in which they ask, and each has its band */
static void
check_two (void)
{
  const program_t first = PROGRAM ("open=two/GWM", "page", "pixels", "ask=7,1,0,0,100,100",
                                   "wait=two-1", "ask=7,1,0,0,300,300");
  program_t second;
  cairo_surface_t *picture;

  CHECK (is_waited_for ("two", 1));
  second = PROGRAM ("open=two/GWM/APPEND", "pixels", "ask=7,1,0,0,200,200");
  CHECK (is_waited_for ("two", 2));
  picture = get_picture ("two");
  CHECK (pixel (picture, 200, 50) == 0 && pixel (picture, 100, 50) + pixel (picture, 99, 50) > 0);
  cairo_surface_destroy (picture);

  press_button ("two", 1, 110., 120.);
  CHECK (GETS (first, 1, 'A', 110., 120.));
  let_go ("two-1");
  CHECK (is_waited_for ("two", 2));
  picture = get_picture ("two");
  CHECK (pixel (picture, 100, 50) == 0 && pixel (picture, 300, 50) == 0
         && pixel (picture, 200, 50) + pixel (picture, 199, 50) > 0);
  cairo_surface_destroy (picture);
  press_button ("two", 2, 210., 220.);
  CHECK (GETS (second, 1, 'D', 210., 220.));
  CHECK (ends_with (&second, 0));
  press_button ("two", 3, 310., 320.);
  CHECK (GETS (first, 2, 'X', 310., 320.));
  CHECK (ends_with (&first, 0));
  unlink ("two-1");
}

/* Programs draw in a window, erase it, and give it another page, while another one waits for its
 * cursor */
static void
check_changes (void)
{
  const program_t waiting = PROGRAM ("open=changes/GWM", "page", "pixels",
                                     "ask=7,1,0,0,300,40");
  const program_t drawing = PROGRAM ("open=changes/GWM/APPEND", "pixels", "wait=changes-1",
                                     "plot", "update", "say=plotted", "wait=changes-2", "erase",
                                     "update", "say=erased", "wait=changes-3");
  cairo_surface_t *plot, *blank, *picture;
  program_t other;

  CHECK (wait_for (PROGRAM ("open=changes-1/GWM", "page", "pixels", "plot").process) == 0);
  CHECK (wait_for (PROGRAM ("open=changes-2/GWM", "page", "pixels").process) == 0);
  plot = get_picture ("changes-1");
  blank = get_picture ("changes-2");

  CHECK (is_waited_for ("changes", 1));
  let_go ("changes-1");
  wait_until_said (drawing.output, "plotted\n");
  picture = get_picture ("changes");
  CHECK (differs_near (plot, picture, 300, 40, 2));
  cairo_surface_destroy (picture);
  let_go ("changes-2");
  wait_until_said (drawing.output, "erased\n");
  picture = get_picture ("changes");
  CHECK (differs_near (blank, picture, 300, 40, 2));
  cairo_surface_destroy (picture);
  let_go ("changes-3");
  CHECK (ends_with (&drawing, 0));

  /* a page of half the width, whose edge the band reaches */
  other = PROGRAM ("open=changes/GWM", "paper", "page");
  CHECK (ends_with (&other, 0));
  picture = get_picture ("changes");
  CHECK (cairo_image_surface_get_width (picture) == 340
         && cairo_image_surface_get_height (picture) == 170);
  CHECK (pixel (picture, 339, 40) + pixel (picture, 339, 39) > 0);
  CHECK (pixel (picture, 300, 169) + pixel (picture, 299, 169) > 0);
  CHECK (pixel (picture, 20, 20) == 0);
  cairo_surface_destroy (picture);
  type ("changes", 'a');
  CHECK (GETS (waiting, 1, 'a', 300., 40.));
  CHECK (ends_with (&waiting, 0));
  picture = get_picture ("changes");
  CHECK (pixel (picture, 339, 40) + pixel (picture, 339, 39) == 0);
  cairo_surface_destroy (picture);
  cairo_surface_destroy (plot);
  cairo_surface_destroy (blank);
  unlink ("changes-1");
  unlink ("changes-2");
  unlink ("changes-3");
}

/* What a program has drawn is seen while it waits, also between PGBBUF and PGEBUF */
static void
check_buffered (void)
{
  const program_t program = PROGRAM ("open=buffered/GWM", "page", "pixels", "begin", "lines=6",
                                     "ask=0,1,0,0,30,40");

  CHECK (is_waited_for ("buffered", 1));
  CHECK (count_lines ("buffered") == 6);
  type ("buffered", 'a');
  CHECK (GETS (program, 1, 'a', 30., 40.));
  CHECK (ends_with (&program, 0));
}

/* A cursor on a page on which nothing is drawn, which has its size */
static void
check_blank (void)
{
  const program_t program = PROGRAM ("open=blank/GWM", "paper", "ask=0,1,0,0,0.5,0.5", "page",
                                     "pixels", "plot", "update", "page", "ask=30,40");
  cairo_surface_t *picture;
  int x, y, n = 0;

  CHECK (is_waited_for ("blank", 1));
  picture = get_picture ("blank");
  CHECK (cairo_image_surface_get_width (picture) == 340);
  cairo_surface_destroy (picture);
  type ("blank", 'a');
  CHECK (gets_near (&program, 1, 1, 'a', 0.5, 0.5, 0.001));
  CHECK (is_waited_for ("blank", 1));
  picture = get_picture ("blank");
  for (y = 0; y < 170; y++)
    for (x = 0; x < 340; x++)
      n += pixel (picture, x, y) != 0;
  CHECK (n == 0);
  cairo_surface_destroy (picture);
  type ("blank", 'b');
  CHECK (GETS (program, 2, 'b', 30., 40.));
  CHECK (ends_with (&program, 0));
}

/* The cursor begins a page if nothing is drawn, as GRCURS does it, and a wait for a click does not */
static void
check_first_cursor (void)
{
  program_t program;
  cairo_surface_t *before, *after;

  CHECK (wait_for (PROGRAM ("open=again/GWM", "page", "pixels", "plot").process) == 0);
  before = get_picture ("again");
  program = PROGRAM ("open=again/GWM", "pixels", "click", "ask=30,40");
  CHECK (is_waited_for ("again", 1));
  after = get_picture ("again");
  CHECK (count_different (before, after) == 0);
  cairo_surface_destroy (after);
  press_button ("again", 1, 10., 10.);
  CHECK (gets_near (&program, 1, 1, 0, 0., 0., 0.));
  CHECK (is_waited_for ("again", 1));
  CHECK (wait_for (PROGRAM ("open=clear/GWM", "page").process) == 0);
  after = get_picture ("again");
  cairo_surface_destroy (before);
  before = get_picture ("clear");
  CHECK (count_different (before, after) == 0);
  type ("again", 'a');
  CHECK (GETS (program, 2, 'a', 30., 40.));
  CHECK (ends_with (&program, 0));
  cairo_surface_destroy (before);
  cairo_surface_destroy (after);

  /* with /APPEND the plot stays */
  CHECK (wait_for (PROGRAM ("open=again/GWM", "page", "pixels", "plot").process) == 0);
  before = get_picture ("again");
  program = PROGRAM ("open=again/GWM/APPEND", "pixels", "ask=30,40");
  CHECK (is_waited_for ("again", 1));
  after = get_picture ("again");
  CHECK (count_different (before, after) == 0);
  type ("again", 'b');
  CHECK (GETS (program, 1, 'b', 30., 40.));
  CHECK (ends_with (&program, 0));
  cairo_surface_destroy (before);
  cairo_surface_destroy (after);
}

/* A program with two windows waits for the cursor of one of them, and what happens in the other
 * does not count */
static void
check_other_window (void)
{
  const program_t program = PROGRAM ("open=left/GWM", "page", "pixels", "open=right/GWM", "page",
                                     "pixels", "ask=30,40", "select=1", "ask=50,60");

  CHECK (is_waited_for ("right", 1));
  CHECK (count_waiting ("left") == 0);
  press_button ("left", 1, 10., 10.);
  type ("left", 'l');
  press_key ("left", KEY_RIGHT, 0, "");
  move_to ("left", 20., 20.);
  type ("right", 'r');
  CHECK (GETS (program, 1, 'r', 30., 40.));
  CHECK (is_waited_for ("left", 1));
  type ("right", 'r');
  type ("left", 'l');
  CHECK (GETS (program, 2, 'l', 50., 60.));
  CHECK (ends_with (&program, 0));
}

/* What the user has done just before a program asks. An event is sent with the request, so the
 * window program often has not come to it yet, and the result has to be the same if it has. */
static void
send_early (int fd, giza_screen_event_t event, int has_position, int only_clicks)
{
  const double x = 0., y = 0.;
  giza_bytes_t event_contents = { NULL, 0, 0, 0 }, contents = { NULL, 0, 0, 0 };
  giza_cursor_request_t request;
  giza_message_t message;

  event.is_queued = 1;
  _giza_put_screen_event (&event_contents, &event);
  memset (&request, 0, sizeof (request));
  request.shape.nanchors = 1;
  request.shape.x = &x;
  request.shape.y = &y;
  request.has_position = has_position;
  request.only_clicks = only_clicks;
  request.x = 30.;
  request.y = 40.;
  _giza_put_cursor_request (&contents, &request);

  memset (&message, 0, sizeof (message));
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_EVENT, &event_contents, 0.) == GIZA_SOCKET_FINE);
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_CURSOR, &contents, 0.) == GIZA_SOCKET_FINE);
  CHECK (_giza_message_receive (fd, &message, 0.) == GIZA_SOCKET_FINE
         && message.type == GIZA_MESSAGE_DONE);
  _giza_message_free (&message);
  free (event_contents.data);
  free (contents.data);
}

/* Whether the next answer on a connection is a key at a place */
static int
is_answer (int fd, int wanted, double x, double y)
{
  giza_message_t message;
  giza_screen_key_t key = { 0., 0., 0 };
  giza_reader_t reader;

  memset (&message, 0, sizeof (message));
  if (_giza_message_receive (fd, &message, 0.) == GIZA_SOCKET_FINE
      && message.type == GIZA_MESSAGE_KEY)
    {
      reader = _giza_message_contents (&message);
      _giza_read_screen_key (&reader, &key);
    }
  _giza_message_free (&message);
  if (key.key == wanted && key.x == x && key.y == y)
    return 1;
  fprintf (stderr, "the answer is %d %g %g, and not %d %g %g\n", key.key, key.x, key.y, wanted,
           x, y);
  return 0;
}

/* Keys and clicks from before a request are not for that program, but the pointer is where it
 * was moved to, and what happened in another window is for that one */
static void
check_early (void)
{
  const program_t other = PROGRAM ("open=later/GWM", "page", "pixels", "wait=early-1",
                                   "ask=50,60", "ask=50,60", "ask=50,60", "ask=50,60",
                                   "ask=50,60", "ask=50,60", "ask=50,60", "ask=50,60",
                                   "ask=50,60", "ask=50,60");
  giza_screen_event_t click = event_in ("early", GIZA_EVENT_BUTTON);
  giza_screen_event_t key = event_in ("early", GIZA_EVENT_KEY);
  giza_screen_event_t movement = event_in ("early", GIZA_EVENT_MOVE);
  giza_screen_event_t later = event_in ("later", GIZA_EVENT_BUTTON);
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_screen_request_t window;
  const int fd = _giza_screen_connect (NULL, GIZA_SCREEN_MAY_START);
  int i;

  memset (&window, 0, sizeof (window));
  strcpy (window.name, "early");
  window.width = WIDTH;
  window.height = HEIGHT;
  window.units_per_inch = UNITS_PER_INCH;
  _giza_put_screen_request (&contents, &window);
  CHECK (_giza_screen_ask (fd, GIZA_MESSAGE_OPEN, &contents, GIZA_MESSAGE_OPENED, NULL) == 0);
  free (contents.data);
  let_go ("early-1");

  click.code = later.code = 1;
  key.code = 'e';
  strcpy (key.text, "e");
  later.x = 70.;
  later.y = 80.;
  for (i = 0; i < 10; i++)
    {
      send_early (fd, click, 1, 0);
      CHECK (is_waited_for ("early", 1));
      type ("early", 'k');
      CHECK (is_answer (fd, 'k', 30., 40.));

      send_early (fd, key, 1, 0);
      CHECK (is_waited_for ("early", 1));
      type ("early", 'l');
      CHECK (is_answer (fd, 'l', 30., 40.));

      movement.x = 200. + i;
      movement.y = 100.;
      send_early (fd, movement, 0, 0);
      CHECK (is_waited_for ("early", 1));
      type ("early", 'm');
      CHECK (is_answer (fd, 'm', 200. + i, 100.));

      send_early (fd, movement, 1, 0);
      CHECK (is_waited_for ("early", 1));
      type ("early", 'n');
      CHECK (is_answer (fd, 'n', 30., 40.));

      send_early (fd, click, 0, 1);
      CHECK (is_waited_for ("early", 1));
      press_button ("early", 1, 120., 130.);
      CHECK (is_answer (fd, GIZA_LEFT_CLICK, 120., 130.));

      CHECK (is_waited_for ("later", 1));
      send_early (fd, later, 1, 0);
      CHECK (GETS (other, i + 1, 'A', 70., 80.));
      type ("early", 'o');
      CHECK (is_answer (fd, 'o', 30., 40.));
    }
  CHECK (ends_with (&other, 0));
  close (fd);
  unlink ("early-1");
}

/* The callback for movements has no effect, as another program follows the pointer */
static void
check_callback (void)
{
  const program_t program = PROGRAM ("open=callback/GWM", "page", "pixels", "motion",
                                     "ask=7,1,0,0,30,40");

  CHECK (is_waited_for ("callback", 1));
  move_to ("callback", 100., 200.);
  move_to ("callback", 110., 210.);
  type ("callback", 'a');
  CHECK (GETS (program, 1, 'a', 110., 210.));
  CHECK (ends_with (&program, 0));
  CHECK (count (said, "moved") == 0);
}

/* The seconds of work of the window program while the pointer moves over a large window */
static double
work_of_movements (void)
{
  double work;
  int i;

  CHECK (is_waited_for ("moves", 1));
  work = work_seconds (last_started ());
  for (i = 0; i < 60; i++)
    move_to ("moves", 100. + 10. * i, 100.);
  return work_seconds (last_started ()) - work;
}

/* A window is painted again for a movement only if it has a band */
static void
check_movements (void)
{
  const program_t program = PROGRAM ("open=moves/GWM", "page", "pixels", "ask=30,40",
                                     "ask=7,1,0,0,30,40");
  double without_band, with_band;

  CHECK (is_waited_for ("moves", 1));
  resize ("moves", 3000, 2000);
  CHECK (has_size_soon ("moves", 3000, 2000));
  without_band = work_of_movements ();
  type ("moves", 'a');
  with_band = work_of_movements ();
  type ("moves", 'b');
  CHECK (ends_with (&program, 0));
  if (without_band > with_band / 4.)
    fprintf (stderr, "%g s of work without a band, and %g s with one\n", without_band,
             with_band);
  CHECK (without_band <= with_band / 4.);
}

/* Programs that wait do not work, and neither does the window program */
static void
check_work (void)
{
  const program_t program = PROGRAM ("open=work/GWM", "page", "pixels", "ask=7,1,0,0,30,40");
  double work;

  CHECK (is_waited_for ("work", 1));
  pause_for (0.2);
  work = work_seconds (program.process) + work_seconds (last_started ());
  pause_for (1.);
  work = work_seconds (program.process) + work_seconds (last_started ()) - work;
  if (work > MOST_WORK)
    fprintf (stderr, "%g s of work in a second\n", work);
  CHECK (work <= MOST_WORK);
  type ("work", 'w');
  CHECK (GETS (program, 1, 'w', 30., 40.));
  CHECK (ends_with (&program, 0));
}

/* A band with more points than a message has room for */
static void
check_many_anchors (void)
{
  const program_t program = PROGRAM ("open=anchors/GWM", "page", "pixels", "char=9000");

  CHECK (is_waited_for ("anchors", 1));
  press_button ("anchors", 1, 100.5, 100.5);
  CHECK (is_waited_for ("anchors", 1));
  press_button ("anchors", 3, 200.5, 100.5);
  CHECK (ends_with (&program, 0));
  CHECK (strstr (said, " 100.5,100.5\n") != NULL && count (said, "giza") == 0);
}

/* Presses keys where the cursor is, one for each time that a program asks for it */
static void
type_all (const char *window, const char *keys)
{
  for (; *keys; keys++)
    {
      CHECK (is_waited_for (window, 1));
      type (window, *keys);
    }
}

/* Whether the plot of a window is that of another one */
static int
are_same (const char *a, const char *b)
{
  cairo_surface_t *first = get_picture (a), *second = get_picture (b);
  const int n = count_different (first, second);

  cairo_surface_destroy (first);
  cairo_surface_destroy (second);
  if (n > 0)
    fprintf (stderr, "%d pixels of %s and %s differ\n", n, a, b);
  return n == 0;
}

/* What follows D in the three routines, and the number of points that they take */
static void
check_deletions (void)
{
  program_t program = PROGRAM ("open=empty/GWM", "page");
  cairo_surface_t *first, *second;

  CHECK (ends_with (&program, 0));

  /* PGOLIN goes on at the point that it deletes, also if that was the only one */
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "unordered=3");
  type_all ("marks", "dax");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 300.5,300.5 350.5,300.5 400.5,300.5\n"));
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "unordered=1");
  type_all ("marks", "dax");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 300.5,300.5\n"));

  /* PGNCUR starts in the middle, and not at the last point */
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "ordered=1");
  type_all ("marks", "ax");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 300.5,300.5 390.0,256.0\n"));

  /* after D it stays where it is, and that deletes the nearest point */
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "ordered=3");
  CHECK (is_waited_for ("marks", 1));
  move_to ("marks", 305., 305.);
  type_all ("marks", "dax");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 305.0,305.0 350.5,300.5 400.5,300.5\n"));
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "ordered=3");
  CHECK (is_waited_for ("marks", 1));
  move_to ("marks", 360., 305.);
  type_all ("marks", "dx");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 300.5,300.5 400.5,300.5\n"));
  CHECK (wait_for (PROGRAM ("open=marks-1/GWM", "page", "pixels", "point=300.5,300.5",
                            "point=400.5,300.5").process) == 0);
  CHECK (are_same ("marks", "marks-1"));

  /* that is the nearest one on the page, and not in the world, which is ten times as wide */
  program = PROGRAM ("open=marks/GWM", "page", "wide", "ordered=0");
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 100., 100.);
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 110., 160.);
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 2, 108., 128.);
  type_all ("marks", "x");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 1100.0,160.0\n"));

  /* a point with the same x as another one comes after it */
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "ordered=0");
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 100., 100.);
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 100., 200.);
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 50., 300.);
  type_all ("marks", "x");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 50.0,300.0 100.0,100.0 100.0,200.0\n"));

  /* PGLCUR goes back to the point before, whose dot is there again if it is the first one */
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "line=1");
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 200.5, 100.5);
  type_all ("marks", "dax");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 300.5,300.5 300.5,300.5\n"));
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "line=0");
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 100.5, 100.5);
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 200.5, 160.5);
  type_all ("marks", "dx");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 100.5,100.5\n"));
  program = PROGRAM ("open=marks-1/GWM", "page", "pixels", "line=0");
  CHECK (is_waited_for ("marks-1", 1));
  press_button ("marks-1", 1, 100.5, 100.5);
  type_all ("marks-1", "x");
  CHECK (ends_with (&program, 0));
  first = get_picture ("marks-1");
  second = get_picture ("empty");
  CHECK (first && second && differs_near (first, second, 100, 100, 1));
  cairo_surface_destroy (first);
  cairo_surface_destroy (second);
  CHECK (are_same ("marks", "marks-1"));

  /* also if the line has dashes */
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "dashes", "line=0");
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 100.5, 100.5);
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 200.5, 160.5);
  type_all ("marks", "dx");
  CHECK (ends_with (&program, 0));
  CHECK (are_same ("marks", "marks-1"));

  /* without a point it starts again in the middle, on an empty page */
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "line=1");
  type_all ("marks", "dx");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points:\n"));
  CHECK (are_same ("marks", "empty"));
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "line=1");
  type_all ("marks", "dax");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 390.0,256.0\n"));
}

/* Whether a line goes through a pixel of a window or one beside it, on an empty page */
static int
has_line_at (const char *window, int column, int row)
{
  cairo_surface_t *picture = get_picture (window);
  int x, y, n = 0;

  for (y = row - 1; y <= row + 1; y++)
    for (x = column - 1; x <= column + 1; x++)
      n += (pixel (picture, x, y) & 0xff) > 0x40;
  cairo_surface_destroy (picture);
  return n > 0;
}

/* The band of PGLCUR starts where the cursor was at the last key, also if that added no point. Its
 * first request has none. */
static void
check_line_band (void)
{
  static const char *const more[] = { "more=5", "more=0" };
  static const char keys[] = { '?', 'a' };
  int i;

  for (i = 0; i < 2; i++)
    {
      const program_t program = PROGRAM ("open=marks/GWM", "page", "pixels", more[i], "line=1");

      CHECK (is_waited_for ("marks", 1));
      move_to ("marks", 300.5, 100.5);
      CHECK (!has_line_at ("marks", 300, 200));
      type ("marks", keys[i]);
      CHECK (is_waited_for ("marks", 1));
      move_to ("marks", 500.5, 100.5);
      CHECK (has_line_at ("marks", 400, 100));
      CHECK (!has_line_at ("marks", 400, 200));
      type_all ("marks", "x");
      CHECK (ends_with (&program, 0));
      CHECK (says ("points: 300.5,300.5\n"));
      CHECK (says (i == 0 ? "unknown" : "limits"));
    }
}

/* The two routines for lines that PGPLOT does not have. They have a band from the start, through
 * the points that there are, and draw only lines to new ones. */
static void
check_other_lines (void)
{
  static const char *const how[] = { "char=2", "sorted=2" };
  program_t program;
  int i, j;

  for (i = 0; i < 2; i++)
    {
      program = PROGRAM ("open=marks/GWM", "page", "pixels", how[i]);
      for (j = 0; j < 3; j++)
        {
          CHECK (is_waited_for ("marks", 1));
          move_to ("marks", 350.5, 100.5 + j);
          CHECK (has_line_at ("marks", 325, 300));
          CHECK (has_line_at ("marks", 350, 200));
          type ("marks", j < 2 ? '?' : 'x');
        }
      CHECK (ends_with (&program, 0));
      CHECK (count (said, "unknown") == 2);
      CHECK (says ("points: 300.5,300.5 350.5,300.5\n"));
      CHECK (are_same ("marks", "empty"));
    }

  for (i = 0; i < 2; i++)
    {
      const char *const window = i == 0 ? "marks" : "marks-1";

      program = i == 0 ? PROGRAM ("open=marks/GWM", "page", "pixels", "char=0")
        : PROGRAM ("open=marks-1/GWM", "page", "pixels", "line=0");
      CHECK (is_waited_for (window, 1));
      press_button (window, 1, 100.5, 100.5);
      CHECK (is_waited_for (window, 1));
      press_button (window, 1, 200.5, 160.5);
      type_all (window, i == 0 ? "???x" : "x");
      CHECK (ends_with (&program, 0));
      CHECK (says ("points: 100.5,100.5 200.5,160.5\n"));
    }
  CHECK (are_same ("marks", "marks-1"));

  /* q and Escape return no points */
  for (i = 0; i < 2; i++)
    {
      program = PROGRAM ("open=marks/GWM", "page", "pixels", "char=2");
      type_all ("marks", i == 0 ? "q" : "\033");
      CHECK (ends_with (&program, 0));
      CHECK (says ("points:\n"));
      CHECK (count (said, "more than a key") == 0);
    }
}

/* There can be more points than may be added. PGPLOT refuses others until enough are deleted. */
static void
check_too_many (void)
{
  static const char *const how[] = { "line=5", "ordered=5", "unordered=5", "char=5" };
  int i;

  for (i = 0; i < 4; i++)
    {
      program_t program = PROGRAM ("open=marks/GWM", "page", "pixels", "more=-4", how[i]);

      type_all ("marks", "ax");
      CHECK (ends_with (&program, 0));
      CHECK (says ("limits"));
      CHECK (says ("points: 300.5,300.5 350.5,300.5 400.5,300.5 450.5,300.5 500.5,300.5\n"));

      program = PROGRAM ("open=marks/GWM", "page", "pixels", "more=-4", how[i]);
      type_all ("marks", "ddddad");
      CHECK (is_waited_for ("marks", 1));
      press_button ("marks", 1, 100.5, 100.5);
      type_all ("marks", "x");
      CHECK (ends_with (&program, 0));
      CHECK (count (said, "limits") == 1);
      CHECK (says ("points: 100.5,100.5\n"));
    }
}

/* All three take as many points as they may */
static void
check_most (void)
{
  static const char *const how[] = { "line=1", "ordered=1", "unordered=1" };
  int i;

  for (i = 0; i < 3; i++)
    {
      const program_t program = PROGRAM ("open=marks/GWM", "page", "pixels", "more=2", how[i]);

      CHECK (is_waited_for ("marks", 1));
      press_button ("marks", 1, 400., 100.);
      CHECK (is_waited_for ("marks", 1));
      press_button ("marks", 1, 450., 200.);
      CHECK (is_waited_for ("marks", 1));
      press_button ("marks", 1, 500., 300.);
      type_all ("marks", "x");
      CHECK (ends_with (&program, 0));
      CHECK (says ("points: 300.5,300.5 400.0,100.0 450.0,200.0\n"));
      CHECK (says ("limits"));
    }
}

/* PGLCUR, PGNCUR and PGOLIN */
static void
check_marks (void)
{
  program_t program = PROGRAM ("open=marks/GWM", "page", "pixels", "line=0");
  cairo_surface_t *picture;

  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 100.5, 100.5);
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 200.5, 100.5);
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 2, 150.5, 150.5);
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 100.5, 200.5);
  CHECK (is_waited_for ("marks", 1));
  type ("marks", 'x');
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 100.5,100.5 100.5,200.5\n"));
  picture = get_picture ("marks");
  CHECK (pixel (picture, 100, 150) == 0xffffff);
  CHECK (pixel (picture, 180, 100) == 0);
  cairo_surface_destroy (picture);

  /* the points before are drawn too, and stay if the window is closed */
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "line=3");
  CHECK (is_waited_for ("marks", 1));
  close_window ("marks");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 300.5,300.5 350.5,300.5 400.5,300.5\n"));
  CHECK (count (said, "giza") == 0);
  picture = get_picture ("marks");
  CHECK (pixel (picture, 320, 300) == 0xffffff && pixel (picture, 380, 300) == 0xffffff);
  cairo_surface_destroy (picture);

  /* the cursor starts at the last point, or in the middle */
  program = PROGRAM ("open=marks/GWM", "page", "pixels", "unordered=2");
  CHECK (is_waited_for ("marks", 1));
  type ("marks", 'a');
  CHECK (is_waited_for ("marks", 1));
  move_to ("marks", 10., 20.);
  type ("marks", 'A');
  CHECK (is_waited_for ("marks", 1));
  close_window ("marks");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 300.5,300.5 350.5,300.5 350.5,300.5 10.0,20.0\n"));

  program = PROGRAM ("open=marks/GWM", "page", "pixels", "ordered=0");
  CHECK (is_waited_for ("marks", 1));
  type ("marks", 'a');
  CHECK (is_waited_for ("marks", 1));
  press_button ("marks", 1, 50., 60.);
  CHECK (is_waited_for ("marks", 1));
  close_window ("marks");
  CHECK (ends_with (&program, 0));
  CHECK (says ("points: 50.0,60.0 390.0,256.0\n"));
}

/* giza_wait_fd_or_click, which leaves the window as it is */
static void
check_click (void)
{
  const program_t program = PROGRAM ("open=click/GWM", "page", "pixels", "plot", "click", "click",
                                     "click", "ask=30,40", "click", "click", "ask=30,40");
  cairo_surface_t *before, *after;

  CHECK (is_waited_for ("click", 1));
  before = get_picture ("click");
  type ("click", 'a');
  press_key ("click", KEY_RIGHT, 0, "");
  press_button ("click", 4, 10., 10.);
  move_to ("click", 20., 20.);
  after = get_picture ("click");
  CHECK (count_different (before, after) == 0);
  cairo_surface_destroy (before);
  cairo_surface_destroy (after);
  CHECK (count_waiting ("click") == 1);
  press_button ("click", 1, 10., 10.);
  CHECK (gets_near (&program, 1, 1, 0, 0., 0., 0.));
  CHECK (is_waited_for ("click", 1));
  press_button ("click", 3, 10., 10.);
  CHECK (gets_near (&program, 2, 1, 0, 0., 0., 0.));

  /* the descriptor can be read, and then the window does not wait for a click any more */
  CHECK (is_waited_for ("click", 1));
  CHECK (send_signal (program.process, SIGUSR1));
  CHECK (gets_near (&program, 3, 0, 0, 0., 0., 0.));
  CHECK (is_waited_for ("click", 1));
  type ("click", 'k');
  CHECK (GETS (program, 4, 'k', 30., 40.));
  CHECK (gets_near (&program, 5, 0, 0, 0., 0., 0.));
  CHECK (gets_near (&program, 6, 0, 0, 0., 0., 0.));
  CHECK (is_waited_for ("click", 1));
  type ("click", 'l');
  CHECK (GETS (program, 7, 'l', 30., 40.));
  CHECK (ends_with (&program, 0));
}

/* A program that waits for a click keeps nobody from the cursor, and gets a click only if nobody
 * has asked for that */
static void
check_click_and_cursor (void)
{
  const program_t prompt = PROGRAM ("open=both/GWM", "page", "pixels", "click");
  program_t other;

  CHECK (is_waited_for ("both", 1));
  other = PROGRAM ("open=both/GWM/APPEND", "pixels", "ask=60,70", "ask=60,70");
  CHECK (is_waited_for ("both", 2));
  type ("both", 'k');
  CHECK (GETS (other, 1, 'k', 60., 70.));
  CHECK (is_waited_for ("both", 2));
  press_button ("both", 1, 100., 110.);
  CHECK (GETS (other, 2, 'A', 100., 110.));
  CHECK (ends_with (&other, 0));
  CHECK (count_waiting ("both") == 1);
  press_button ("both", 1, 120., 130.);
  CHECK (gets_near (&prompt, 1, 1, 0, 0., 0., 0.));
  CHECK (ends_with (&prompt, 0));
}

/* The same as in check_click if the window is closed */
static void
check_click_closed (void)
{
  const program_t program = PROGRAM ("open=click/GWM", "page", "pixels", "click", "click",
                                     "ask=30,40", "click");

  CHECK (is_waited_for ("click", 1));
  close_window ("click");
  CHECK (gets_near (&program, 1, -1, 0, 0., 0., 0.));
  CHECK (gets_near (&program, 2, -1, 0, 0., 0., 0.));
  CHECK (is_waited_for ("click", 1));
  CHECK (!is_closed ());
  type ("click", 'm');
  CHECK (GETS (program, 3, 'm', 30., 40.));
  CHECK (is_waited_for ("click", 1));
  CHECK (send_signal (last_started (), SIGKILL));
  CHECK (gets_near (&program, 4, 0, 0, 0., 0., 0.));
  CHECK (ends_with (&program, 0));
  CHECK (ends_soon (last_started ()));
}

/* A window that macOS has hidden with the program can come back, so that a click is waited for */
static void
check_click_hidden (void)
{
  const program_t program = PROGRAM ("open=hidden/GWM", "page", "pixels", "say=drawn",
                                     "wait=hidden-1", "click");

  wait_until_said (program.output, "drawn\n");
  CHECK (act (event_in ("hidden", GIZA_EVENT_HIDE)) == 0);
  let_go ("hidden-1");
  CHECK (is_waited_for ("hidden", 1));
  press_button ("hidden", 1, 10., 10.);
  CHECK (gets_near (&program, 1, 1, 0, 0., 0., 0.));
  CHECK (ends_with (&program, 0));
}

int
main (int argc, char *argv[])
{
  self = realpath (argv[0], NULL);
  if (!self)
    {
      perror (argv[0]);
      return 1;
    }
  start_time = _giza_seconds ();
  if (argc > 1)
    return be_program (argv + 1, argc - 1);

  set_up ();
  CHECK (chdir (directory) == 0);
  check_keys ();
#ifdef __APPLE__
  check_command_keys ();
#endif
  check_arrows ();
  check_sizes ();
  check_pointer ();
  check_edges ();
  check_bands ();
  check_band_colour ();
  check_place ();
  check_closed ();
  check_killed ();
  test_lost_connection ();
  check_jumps ();
  check_jump_out_of_measure ();
  check_jump_in_message ();
  check_jump_out_of_close ();
  check_jump_without_room ();
  check_jump_and_end ();
  check_two ();
  check_changes ();
  check_buffered ();
  check_blank ();
  check_first_cursor ();
  check_other_window ();
  check_early ();
  check_callback ();
  check_movements ();
  check_work ();
  check_many_anchors ();
  check_marks ();
  check_deletions ();
  check_line_band ();
  check_other_lines ();
  check_most ();
  check_too_many ();
  check_click ();
  check_click_and_cursor ();
  check_gone ();
  check_click_hidden ();
  check_click_closed ();
  clean_up ();
  free (said);
  return failures;
}
