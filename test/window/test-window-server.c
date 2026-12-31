/* giza - a scientific plotting library built on cairo
 *
 * The window program: that programs find it or start it, that their windows stay, and that
 * none of them waits for one that is stuck, or for a program that has ended.
 *
 * Some of the programs are this one again, with arguments.
 */
#define TEST_NAME "test-window-server"
#include "window-programs.h"

#include <dirent.h>

#define PROCESSES 8
#define LINES 20

static const double black[3] = { 0., 0., 0. }, white[3] = { 1., 1., 1. };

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
try_window (const char *name, int append)
{
  const giza_screen_request_t request = request_for (name, append);
  giza_screen_page_t page;

  return _giza_screen_open (&request, &page);
}

/* The same if there is no test without the window */
static giza_screen_t *
open_window (const char *name, int append)
{
  giza_screen_t *screen = try_window (name, append);

  if (screen)
    return screen;
  fprintf (stderr, "%s cannot be opened: %s\n", name, _giza_screen_error ());
  clean_up ();
  exit (1);
}

/* Waits until everything is painted, and ends the connection. Returns 0, or 1 after an error. */
static int
close_screen (giza_screen_t *screen)
{
  const int failed = screen && _giza_screen_finish (screen) != 0;

  _giza_screen_free (screen);
  return failed;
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

/* An image of random colors that fills the page, with the pen of a line. Its pixels cannot be
 * packed into less than about three bytes for each. */
static giza_drawing_t *
make_noise (void)
{
  giza_drawing_t *drawing = make_line (0);
  giza_step_t *step = &drawing->steps[0];
  cairo_surface_t *pixels = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, WIDTH, HEIGHT);
  const int stride = cairo_image_surface_get_stride (pixels);
  uint32_t noise = 1;
  int i, j;

  for (i = 0; i < HEIGHT; i++)
    {
      uint32_t *row = (uint32_t *) (void *) (cairo_image_surface_get_data (pixels) + i * stride);

      for (j = 0; j < WIDTH; j++)
        {
          noise ^= noise << 13;
          noise ^= noise >> 17;
          noise ^= noise << 5;
          row[j] = 0xff000000u | noise >> 8;
        }
    }
  cairo_surface_mark_dirty (pixels);

  free (step->path->cairo.data);
  free (step->path);
  step->path = NULL;
  step->kind = GIZA_STEP_IMAGE;
  step->image = calloc (1, sizeof (*step->image));
  step->image->references = 1;
  step->image->pixels = pixels;
  step->image->extend = CAIRO_EXTEND_NONE;
  step->image->filter = CAIRO_FILTER_NEAREST;
  return drawing;
}

/* Lines that have a place on the page */
#define NLINES 20

/* Programs that draw at the same time, so that there is always something to do */
#define BUSY_PROGRAMS 3
#define BUSY_TURNS 10

/* More than a window program can have */
#define MANY_CONNECTIONS 1000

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

/* What a message has to draw something, which is freed */
static giza_bytes_t
encode (giza_drawing_t *drawing)
{
  giza_saved_page_t page = { WIDTH / UNITS_PER_INCH, HEIGHT / UNITS_PER_INCH, drawing };
  const giza_saved_file_t file = { 1, &page };
  giza_bytes_t contents = { NULL, 0, 0, 0 };

  CHECK (_giza_saved_encode (&file, &contents.data, &contents.length) == 0);
  _giza_drawing_destroy (drawing);
  return contents;
}

/* A line as the bytes of a STEPS message */
static giza_bytes_t
encode_line (int number)
{
  return encode (make_line (number));
}

/* Draws lines in a window as a program does. Returns 0 if everything went well. */
static int
draw (const char *name, int append, int first, int n)
{
  giza_screen_t *screen = open_window (name, append);

  if (!screen || !send_lines (screen, first, n))
    return 1;
  if (close_screen (screen) == 0)
    return 0;
  fprintf (stderr, "%s cannot be closed: %s\n", name, _giza_screen_error ());
  return 1;
}

/* Whether there are soon no private windows any more */
static int
private_window_goes (void)
{
  const double until = _giza_seconds () + SOON;
  int private_ones, named, closed;

  do
    {
      count_windows (&private_ones, &named, &closed);
      if (private_ones == 0)
        return 1;
      pause_for (0.01);
    }
  while (_giza_seconds () < until);
  return 0;
}

/*************************************************************
 *
 *  The other programs
 *
 *************************************************************/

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

/* Draws without a pause until the window program ends, or for too long. All messages are one that
 * is ready, so that the window program always has some that wait. Returns 0 if it has ended. */
static int
draw_on (const char *name)
{
  const double until = _giza_seconds () + 5. * SOON;
  const int fd = connect_with_window (name);
  giza_bytes_t contents = encode_line (0);
  giza_socket_status_t status = GIZA_SOCKET_FINE;

  printf ("listening\n");
  fflush (stdout);
  while (status == GIZA_SOCKET_FINE && _giza_seconds () < until)
    status = _giza_message_send (fd, GIZA_MESSAGE_STEPS, &contents, 0.);
  close (fd);
  free (contents.data);
  return status != GIZA_SOCKET_ENDED;
}

/* The seconds until a slow window program begins: more than it usually has to get ready, and less
 * than in a session of ssh */
#define SLOW_SECONDS "11"

/* Starts a slow window program, as with a display on another machine, in a directory for it and with a
 * value of SSH_CONNECTION. Says how that goes. */
static int
start_slowly (const char *path, const char *connection)
{
  char program[200];
  FILE *file;
  int fd;

  snprintf (program, sizeof (program), "%s/slow-program", path);
  file = mkdir (path, 0700) == 0 ? fopen (program, "w") : NULL;
  if (!file)
    return 1;
  fprintf (file, "#!/bin/sh\nsleep " SLOW_SECONDS "\nexec '%s' \"$@\"\n", WINDOW_PROGRAM);
  fclose (file);
  chmod (program, 0700);
  setenv ("GIZA_WINDOW_DIR", path, 1);
  setenv ("GIZA_WINDOW_PROGRAM", program, 1);
  setenv ("SSH_CONNECTION", connection, 1);
  fd = _giza_screen_connect (NULL, GIZA_SCREEN_MAY_START);
  printf ("%s\n", fd < 0 ? _giza_screen_error () : "started");
  return fd >= 0 && _giza_screen_ask (fd, GIZA_MESSAGE_STOP, NULL, GIZA_MESSAGE_DONE, NULL) != 0;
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
  if (strcmp (arguments[0], "slow") == 0 && n == 3)
    return start_slowly (arguments[1], arguments[2]);
  return 2;
}

/* Starts one of those, and waits until it says that it is there */
static pid_t
start_other (const char *what, const char *argument, char *output, size_t size)
{
  static int number;
  const char *const arguments[] = { what, argument, NULL };
  const double until = _giza_seconds () + 20.;
  pid_t process;
  char *text;
  int is_there = 0;

  snprintf (output, size, "%s/%s %d", directory, what, ++number);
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
  CHECK (close_screen (screen) == 0);
  CHECK (count_lines ("first") == 12);

  /* a window that is there keeps its page */
  request.width = 200;
  request.foreground[2] = 1.;
  screen = _giza_screen_open (&request, &page);
  CHECK (screen && page.width == 700 && page.foreground[2] == (double) 0.65f);
  CHECK (close_screen (screen) == 0);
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
  CHECK (close_screen (screen) == 0);
  CHECK (close_screen (NULL) == 0);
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
  CHECK (close_screen (screen) == 0);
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
  int private_ones, named, closed;
  pid_t process;

  CHECK (first && send_lines (first, 0, 2));
  CHECK (second && send_lines (second, 0, 3));
  count_windows (&private_ones, &named, &closed);
  CHECK (private_ones == 2 && named > 0);
  CHECK (close_screen (first) == 0);
  CHECK (close_screen (second) == 0);
  CHECK (private_window_goes ());

  process = start_other ("hold", "", output, sizeof (output));
  count_windows (&private_ones, &named, &closed);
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
  int private_ones, named, closed;

  CHECK (draw ("events", 1, 0, 9) == 0);
  resize ("events", 1000, 600);
  CHECK (has_size_soon ("events", 1000, 600));
  resize ("events", WIDTH, HEIGHT);
  CHECK (has_size_soon ("events", WIDTH, HEIGHT));
  CHECK (count_lines ("events") == 9);

  event = event_in ("events", GIZA_EVENT_KEY);
  event.code = 'a';
  CHECK (act (event) == 0);
  event.kind = GIZA_EVENT_CLOSE;
  CHECK (act (event) == 0);
  count_windows (&private_ones, &named, &closed);
  CHECK (closed == 1);
  CHECK (count_lines ("events") == 9);
  CHECK (SAYS (1, "There is already a window events", "make", "events"));
  CHECK (draw ("events", 1, 9, 2) == 0);
  count_windows (&private_ones, &named, &closed);
  CHECK (closed == 0);
  CHECK (count_lines ("events") == 11);

  /* a private one that is closed is there until its program ends */
  screen = open_window ("", 0);
  event.name[0] = '\0';
  CHECK (act (event) != 0);
  CHECK (send_lines (screen, 0, 1));
  CHECK (close_screen (screen) == 0);

  strcpy (event.name, "no such");
  CHECK (act (event) != 0 && strcmp (_giza_screen_error (), "There is no window no such") == 0);
}

/* Whether a request for the cursor is refused. The connection is closed. */
static int
is_cursor_refused (int fd, const giza_bytes_t *contents, const char *reason)
{
  const int failed = _giza_screen_ask (fd, GIZA_MESSAGE_CURSOR, contents, GIZA_MESSAGE_KEY, NULL);
  const int is_refused = failed && strstr (_giza_screen_error (), reason) != NULL;

  if (!is_refused)
    fprintf (stderr, "%s\n", failed ? _giza_screen_error () : "It has a cursor");
  close (fd);
  return is_refused;
}

/* Requests for the cursor that are wrong, and one in a private window */
static void
check_cursor (void)
{
  giza_bytes_t cursor = { NULL, 0, 0, 0 }, window = { NULL, 0, 0, 0 };
  giza_bytes_t click = { NULL, 0, 0, 0 };
  giza_cursor_request_t request;
  giza_screen_request_t open;
  giza_screen_event_t event;
  giza_screen_key_t key;
  giza_message_t answer;
  giza_reader_t reader;
  int fds[3], i;

  memset (&request, 0, sizeof (request));
  _giza_put_cursor_request (&cursor, &request);
  memset (&open, 0, sizeof (open));
  open.is_private = 1;
  open.width = WIDTH;
  open.height = HEIGHT;
  open.units_per_inch = UNITS_PER_INCH;
  _giza_put_screen_request (&window, &open);

  CHECK (is_cursor_refused (_giza_screen_connect (NULL, 0), &cursor, "which window"));
  for (i = 0; i < 3; i++)
    {
      fds[i] = _giza_screen_connect (NULL, 0);
      CHECK (_giza_screen_ask (fds[i], GIZA_MESSAGE_OPEN, &window, GIZA_MESSAGE_OPENED, NULL)
             == 0);
    }
  CHECK (is_cursor_refused (fds[0], NULL, "cannot read what the cursor"));

  /* a program that waits asks again */
  CHECK (_giza_message_send (fds[1], GIZA_MESSAGE_CURSOR, &cursor, 0.) == GIZA_SOCKET_FINE);
  CHECK (is_cursor_refused (fds[1], &cursor, "waits for the cursor already"));

  /* nothing comes for the end of a wait that there is not */
  CHECK (_giza_message_send (fds[2], GIZA_MESSAGE_CANCEL, NULL, 0.) == GIZA_SOCKET_FINE);
  CHECK (_giza_screen_ask (fds[2], GIZA_MESSAGE_LIST, NULL, GIZA_MESSAGE_NAMES, NULL) == 0);

  /* a button in a private window */
  memset (&event, 0, sizeof (event));
  event.kind = GIZA_EVENT_BUTTON;
  event.code = 1;
  event.x = 10.;
  event.y = 20.;
  _giza_put_screen_event (&click, &event);
  CHECK (_giza_message_send (fds[2], GIZA_MESSAGE_CURSOR, &cursor, 0.) == GIZA_SOCKET_FINE);
  CHECK (_giza_screen_ask (fds[2], GIZA_MESSAGE_EVENT, &click, GIZA_MESSAGE_KEY, &answer) == 0);
  reader = _giza_message_contents (&answer);
  _giza_read_screen_key (&reader, &key);
  CHECK (reader.left == 0 && !reader.error && key.key == 'A' && key.x == 10. && key.y == 20.);
  _giza_message_free (&answer);
  close (fds[2]);
  free (click.data);
  free (cursor.data);
  free (window.data);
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
  int private_ones, named, closed;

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
  count_windows (&private_ones, &named, &closed);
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
  close_screen (screen);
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
  char paths[3][2][GIZA_MAX_SOCKET_PATH], path[GIZA_MAX_SOCKET_PATH];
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
  /* the first screen of an X server is that without a number, and a server can have others */
  setenv ("DISPLAY", ":91.0", 1);
  CHECK (_giza_screen_socket (NULL, path, sizeof (path)) == 0 && strcmp (path, paths[0][0]) == 0);
  setenv ("DISPLAY", ":91.1", 1);
  CHECK (_giza_screen_socket (NULL, path, sizeof (path)) == 0
         && (strcmp (path, paths[0][0]) == 0) == is_one);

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
      CHECK (close_screen (screens[i]) != 0);
      CHECK (strcmp (_giza_screen_error (), gone) == 0);
    }

  screens[0] = open_window ("other", 1);
  CHECK (_giza_screen_change_page (screens[0], 0, HEIGHT) != 0);
  CHECK (strstr (_giza_screen_error (), "0 by 512 pixels") != NULL);
  CHECK (_giza_screen_change_page (screens[0], WIDTH, HEIGHT) == 0);
  CHECK (_giza_screen_change_page (screens[0], 0, HEIGHT) != 0);
  CHECK (send_signal (last_started (), SIGKILL));
  CHECK (ends_soon (last_started ()));
  CHECK (close_screen (screens[0]) != 0);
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
      CHECK (close_screen (screen) != 0);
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
                 "version of giza. This ends it and closes all windows with their plots: "
                 "giza-window stop") == 0);
  CHECK (SAYS (1, "another version", "list"));
  CHECK (count_starts () == before);
  stop_program ();
  CHECK (wait_for (process) == 0);
  output = slurp (name);
  CHECK (output && strstr (output, "listening\n1 1 1 10 "));
  free (output);

  /* one of this version that does not say what became of a new window */
  snprintf (version, sizeof (version), "%d", GIZA_SCREEN_PROTOCOL);
  process = start_other ("pretend", version, name, sizeof (name));
  CHECK (SAYS (1, "giza-window: The window program sent something that cannot be read\n", "make",
               "version"));
  CHECK (SAYS (0, "", "stop"));
  CHECK (wait_for (process) == 0);
}

/* Whether no window can be opened, for some reason */
static int
is_refused_because (const char *reason)
{
  const giza_screen_request_t request = request_for ("far", 1);
  giza_screen_page_t page;

  if (!_giza_screen_open (&request, &page) && strcmp (_giza_screen_error (), reason) == 0)
    return 1;
  fprintf (stderr, "It is not refused, or because: %s\n", _giza_screen_error ());
  return 0;
}

/* GIZA_WINDOW_SOCKET names the only socket that is used, which is one on another machine. The
 * window program of this one is running, and so is a program with the window. */
static void
check_other_machine (void)
{
  static const char unreachable[]
    = "The windows of the machine that you logged in from cannot be reached: "
      "the session to which GIZA_WINDOW_SOCKET belongs may have ended";
  char path[GIZA_MAX_SOCKET_PATH + 20], name[100];
  const pid_t owner = start_other ("own", "far", name, sizeof (name));
  pid_t process;
  int before;

  CHECK (draw ("near", 1, 0, 1) == 0);
  before = count_starts ();
  snprintf (path, sizeof (path), "%s/none", directory);
  setenv ("GIZA_WINDOW_SOCKET", path, 1);
  CHECK (is_refused_because (unreachable));
  CHECK (SAYS (1, unreachable, "make", "far"));
  CHECK (SAYS (1, unreachable, "list"));
  CHECK (SAYS (1, unreachable, "destroy", "far"));
  CHECK (SAYS (1, unreachable, "stop"));

  setenv ("GIZA_WINDOW_SOCKET", "none", 1);
  CHECK (is_refused_because ("GIZA_WINDOW_SOCKET has to be a path that starts with /"));
  memset (path, 'x', sizeof (path) - 1);
  path[0] = '/';
  path[GIZA_MAX_SOCKET_PATH] = '\0';
  setenv ("GIZA_WINDOW_SOCKET", path, 1);
  CHECK (_giza_screen_connect (NULL, 0) == -1);
  CHECK (strstr (_giza_screen_error (), "is too long") != NULL);

  /* it counts more than the program that has the window */
  CHECK (_giza_screen_socket (NULL, path, sizeof (path)) == 0);
  setenv ("GIZA_WINDOW_SOCKET", path, 1);
  CHECK (draw ("far", 1, 0, 2) == 0);
  CHECK (count_lines ("far") == 2);
  CHECK (count_starts () == before);
  unsetenv ("GIZA_WINDOW_SOCKET");
  CHECK (draw ("far", 1, 0, 1) == 0);
  CHECK (wait_for (owner) == 0);

  /* which of the two has to be replaced */
  stop_program ();
  setenv ("GIZA_WINDOW_SOCKET", path, 1);
  snprintf (name, sizeof (name), "%d", GIZA_SCREEN_PROTOCOL - 1);
  process = start_other ("pretend", name, path, sizeof (path));
  CHECK (is_refused_because ("giza-window on the machine that you logged in from is older than "
                             "this giza: install the same release on both machines"));
  CHECK (SAYS (0, "", "stop"));
  CHECK (wait_for (process) == 0);
  snprintf (name, sizeof (name), "%d", GIZA_SCREEN_PROTOCOL + 1);
  process = start_other ("pretend", name, path, sizeof (path));
  CHECK (is_refused_because ("giza-window on the machine that you logged in from is newer than "
                             "this giza: install the same release on both machines"));
  CHECK (SAYS (0, "", "stop"));
  CHECK (wait_for (process) == 0);
  unsetenv ("GIZA_WINDOW_SOCKET");
  CHECK (count_starts () == before);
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

/* The seconds that the window program works from the opening of a window until all of many lines
 * are painted in it */
static double
draw_many (const char *name, int size, int n)
{
  const double start = work_seconds (last_started ());
  giza_screen_request_t request = request_for (name, 1);
  giza_screen_page_t page;
  giza_screen_t *screen;
  int i, sent = 0;

  request.width = request.height = size;
  screen = _giza_screen_open (&request, &page);
  for (i = 0; screen && i < n; i++)
    sent += send_lines (screen, i % NLINES, 1);
  CHECK (sent == n);
  CHECK (close_screen (screen) == 0);
  return work_seconds (last_started ()) - start;
}

/* Lines that come one by one are drawn before their window is painted, which takes much longer
 * than such a line if the window is large. It also does not matter how much is there already. */
static void
check_many_messages (void)
{
  double small, large, before, after;

  CHECK (draw ("small", 1, 0, 1) == 0);
  small = draw_many ("small", 300, 10000);
  large = draw_many ("large", 3000, 10000);
  before = draw_many ("more", 300, 40000);
  after = draw_many ("more", 300, 40000);
  fprintf (stderr, "10000 messages: %.2f s of work, and %.2f s in a large window; 40000: %.2f s, "
           "and as many again: %.2f s\n", small, large, before, after);
  CHECK (small > 0.);
  CHECK (large < 4. * small + 0.5);
  CHECK (after < 1.7 * before);
  stop_program ();
}

/* The user has a turn again and again while programs draw without a pause. A pause that is there
 * by chance is not enough for all of these. */
static void
check_busy (void)
{
  char name[100];
  pid_t processes[BUSY_PROGRAMS];
  giza_screen_event_t event;
  double until;
  int i, private_ones, named, closed, nturns = 0;

  for (i = 0; i < BUSY_PROGRAMS; i++)
    processes[i] = start_other ("draw on", "busy", name, sizeof (name));
  memset (&event, 0, sizeof (event));
  strcpy (event.name, "user");
  event.kind = GIZA_EVENT_CLOSE;
  event.is_queued = 1;
  until = _giza_seconds () + SOON;
  for (i = 0; i < BUSY_TURNS; i++)
    {
      closed = 0;
      CHECK (draw ("user", 1, i, 1) == 0);
      CHECK (act (event) == 0);
      while (closed == 0 && _giza_seconds () < until)
        count_windows (&private_ones, &named, &closed);
      nturns += closed;
    }
  CHECK (nturns == BUSY_TURNS);
  /* all of them were drawing until now */
  for (i = 0; i < BUSY_PROGRAMS; i++)
    CHECK (waitpid (processes[i], NULL, WNOHANG) == 0);
  stop_program ();
  for (i = 0; i < BUSY_PROGRAMS; i++)
    CHECK (wait_for (processes[i]) == 0);
}

/* A few programs can have all the devices that there can be in one. What wants to draw beyond
 * the limit gets the reason, and the window program can still be stopped. */
static void
check_connections (void)
{
  static int connections[MANY_CONNECTIONS];
  const giza_screen_request_t request = request_for ("connections", 1);
  giza_screen_page_t page;
  struct rlimit limit;
  int i, n = 0, fd = -1;

  CHECK (getrlimit (RLIMIT_NOFILE, &limit) == 0);
  limit.rlim_cur = MIN (limit.rlim_max, MANY_CONNECTIONS + 50);
  CHECK (setrlimit (RLIMIT_NOFILE, &limit) == 0);
  CHECK (draw ("connections", 1, 0, 1) == 0);
  while (n < MANY_CONNECTIONS && (fd = _giza_screen_connect (NULL, 0)) >= 0
         && _giza_screen_ask (fd, GIZA_MESSAGE_LIST, NULL, GIZA_MESSAGE_NAMES, NULL) == 0)
    connections[n++] = fd;
  CHECK (n >= 3 * GIZA_MAX_DEVICES);
  CHECK (fd >= 0 && strstr (_giza_screen_error (), "too many programs") != NULL);
  close (fd);
  CHECK (_giza_screen_open (&request, &page) == NULL);
  CHECK (strstr (_giza_screen_error (), "too many programs") != NULL);
  stop_program ();
  for (i = 0; i < n; i++)
    close (connections[i]);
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
  CHECK (close_screen (screen) == 0);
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

/* A socket that is connected with the window program, which has got no message */
static int
connect_without_greeting (void)
{
  struct sockaddr_un address;
  const int fd = socket (AF_UNIX, SOCK_STREAM, 0);

  memset (&address, 0, sizeof (address));
  address.sun_family = AF_UNIX;
  CHECK (_giza_screen_socket (NULL, address.sun_path, sizeof (address.sun_path)) == 0);
  CHECK (connect (fd, (struct sockaddr *) &address, sizeof (address)) == 0);
  CHECK (_giza_prepare_socket (fd) == 0);
  return fd;
}

/* Messages that are wrong end their connection, and no other */
static void
check_wrong_messages (void)
{
  giza_screen_t *screen = open_window ("wrong", 1);
  giza_bytes_t contents = encode_line (0), header = { NULL, 0, 0, 0 };
  int fd = connect_with_window ("wrong");

  CHECK (send_lines (screen, 0, 1));
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_STEPS, &contents, 0.) == GIZA_SOCKET_FINE);
  contents.data[contents.length - 1] ^= 1;
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_STEPS, &contents, 0.) == GIZA_SOCKET_FINE);
  CHECK (is_ended (fd, "cannot read what is to be drawn"));

  /* the number of the version of the list follows its first eight bytes */
  contents.data[contents.length - 1] ^= 1;
  contents.data[8] = 99;
  fd = connect_with_window ("wrong");
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_STEPS, &contents, 0.) == GIZA_SOCKET_FINE);
  CHECK (is_ended (fd, "is from another version of giza"));
  free (contents.data);

  fd = connect_with_window ("wrong");
  _giza_start_message (&header, GIZA_MESSAGE_STEPS, UINT32_C (0x7fffffff));
  CHECK (send (fd, header.data, header.length, 0) == (ssize_t) header.length);
  CHECK (is_ended (fd, "is longer than one can be"));

  /* a program that says something else before its version */
  fd = connect_without_greeting ();
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_LIST, NULL, 0.) == GIZA_SOCKET_FINE);
  CHECK (is_ended (fd, "has to say its version"));
  free (header.data);

  CHECK (send_lines (screen, 1, 1));
  CHECK (close_screen (screen) == 0);
  CHECK (count_lines ("wrong") == 2);
}

/* A program of an older version hears what to do, and other windows stay as they are */
static void
check_old_program (void)
{
  const giza_screen_request_t request = request_for ("old", 1);
  giza_bytes_t version = { NULL, 0, 0, 0 }, contents = { NULL, 0, 0, 0 };
  giza_message_t answer;
  int fd;

  CHECK (draw ("new", 1, 0, 2) == 0);
  fd = connect_without_greeting ();
  memset (&answer, 0, sizeof (answer));
  _giza_put_32 (&version, GIZA_SCREEN_PROTOCOL - 1);
  _giza_put_screen_request (&contents, &request);
  CHECK (_giza_screen_ask (fd, GIZA_MESSAGE_HELLO, &version, GIZA_MESSAGE_WELCOME, &answer) == 0);
  CHECK (answer.length == 4 && _giza_get_32 (answer.contents.data) == GIZA_SCREEN_PROTOCOL);
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_OPEN, &contents, 0.) == GIZA_SOCKET_FINE);
  CHECK (is_ended (fd, GIZA_OTHER_VERSION));
  _giza_message_free (&answer);
  free (version.data);
  free (contents.data);
  CHECK (count_lines ("new") == 2);
}

/* Programs that stop in the middle of a message, say nothing, or do not read what they asked
 * for. Others do not wait for them. */
static void
check_stuck (void)
{
  giza_bytes_t contents = encode_line (0), noise = encode (make_noise ());
  giza_bytes_t name = name_contents ("noise"), message = { NULL, 0, 0, 0 };
  const int half = connect_with_window ("stuck"), silent = connect_with_window ("stuck");
  const int deaf = connect_with_window ("noise");
  giza_socket_status_t status;
  double time;
  size_t written = 0;

  _giza_start_message (&message, GIZA_MESSAGE_STEPS, contents.length);
  _giza_put_bytes (&message, contents.data, contents.length / 2);
  CHECK (_giza_write_bytes (half, message.data, message.length, &written) == GIZA_SOCKET_FINE);

  /* The picture of this window has about 1200000 bytes, which is more than a socket takes: about
   * 200000 on Linux. When some of it can be read the window program still has the rest, and takes
   * no more requests until that is read. So there is no room for them after some time. */
  CHECK (_giza_message_send (deaf, GIZA_MESSAGE_STEPS, &noise, 0.) == GIZA_SOCKET_FINE);
  CHECK (_giza_message_send (deaf, GIZA_MESSAGE_PICTURE, &name, 0.) == GIZA_SOCKET_FINE);
  CHECK (_giza_wait_for_socket (deaf, POLLIN, _giza_seconds () + 5. * SOON) == GIZA_SOCKET_FINE);
  message.length = 0;
  _giza_start_message (&message, GIZA_MESSAGE_PICTURE, name.length);
  _giza_put_bytes (&message, name.data, name.length);
  do
    {
      written = 0;
      status = _giza_write_bytes (deaf, message.data, message.length, &written);
    }
  while (status == GIZA_SOCKET_FINE);
  CHECK (status == GIZA_SOCKET_WAIT);

  time = _giza_seconds ();
  CHECK (draw ("stuck", 1, 0, 6) == 0);
  CHECK (count_lines ("stuck") == 6);
  CHECK (_giza_seconds () - time < SOON);
  close (half);
  close (silent);
  close (deaf);
  CHECK (count_lines ("stuck") == 6);
  free (contents.data);
  free (noise.data);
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

/* Whether a command and its redirections, as sh reads them, only write how the window program is
 * used. All that is written comes from the standard output of sh. */
static int
shows_usage (int status, const char *text)
{
  char line[300], name[100], *output;
  int good;

  snprintf (line, sizeof (line), "'%s' %s", WINDOW_PROGRAM, text);
  snprintf (name, sizeof (name), "%s/output", directory);
  good = wait_for (start ("/bin/sh", (const char *const[]) { "-c", line, NULL }, name)) == status;
  output = slurp (name);
  good = good && output && strncmp (output, "Usage: ", 7) == 0;
  if (!good)
    fprintf (stderr, "%s says: %s\n", line, output ? output : "nothing");
  free (output);
  return good;
}

/* Who asks for help gets it on the standard output, and that is no error */
static void
check_help (void)
{
  static const char *const requests[] = {
    "--help", "-h", "help", "help make", "make --help", "make -h", "make a --help",
    "make a --size 300x200 -h", "make a b --help", "make a --wrong -h", "make --title --help",
    "destroy --help", "destroy -h", "destroy a --help", "destroy a -h", "destroy a b -h",
    "list --help", "list -h", "list x -h", "stop --help", "stop -h", "stop x --help",
    "ssh --help", "ssh -h", "ssh -p 22 -h"
  };
  const int before = (stop_program (), count_starts ());
  char line[100];
  size_t i;

  for (i = 0; i < sizeof (requests) / sizeof (requests[0]); i++)
    {
      snprintf (line, sizeof (line), "%s 2>/dev/null", requests[i]);
      CHECK (shows_usage (0, line));
    }
  CHECK (shows_usage (2, "2>&1 >/dev/null"));
  CHECK (count_starts () == before);

  /* a value is no option */
  CHECK (SAYS (2, "cannot be -h", "make", "a", "--size", "-h"));
  CHECK (SAYS (2, "one of its commands", "wrong", "-h"));
  CHECK (SAYS (0, "", "make", "a", "--title", "--help"));
  CHECK (count_starts () == before + 1);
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

  /* one that the user has closed has that after a tab */
  close_window ("made");
  CHECK (COMMAND (output, "list") == 0 && output
         && strcmp (output, "icon\nmade\tclosed\n") == 0);
  free (output);
  screen = _giza_screen_open (&request, &page);
  CHECK (screen && page.width == 600 && page.height == 450 && page.units_per_inch == 85.);
  CHECK (is_near (page.background[0], 0.2) && is_near (page.background[1], 0.4)
         && is_near (page.background[2], 0.6));
  CHECK (page.foreground[0] == 1. && page.foreground[1] == 1. && page.foreground[2] == 0.);

  /* a program whose window goes gets an error, and the others do not */
  CHECK (SAYS (0, "", "destroy", "made"));
  CHECK (send_lines (screen, 0, 1));
  CHECK (close_screen (screen) != 0);
  CHECK (strstr (_giza_screen_error (), "window made") != NULL);
  CHECK (COMMAND (output, "list") == 0 && output && strcmp (output, "icon\n") == 0);
  free (output);

  /* the defaults, and the colors of the environment */
  strcpy (request.name, "icon");
  screen = _giza_screen_open (&request, &page);
  CHECK (screen && page.width == 780 && page.height == 512);
  CHECK (page.background[1] == 0. && page.foreground[1] == 1.);
  CHECK (close_screen (screen) == 0);
  setenv ("PGPLOT_BACKGROUND", "white", 1);
  setenv ("PGPLOT_FOREGROUND", "blue", 1);
  CHECK (SAYS (0, "", "make", "paper", "--foreground", "red"));
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  strcpy (request.name, "paper");
  screen = _giza_screen_open (&request, &page);
  CHECK (screen && page.background[1] == 1. && page.foreground[0] == 1.
         && page.foreground[2] == 0.);
  CHECK (close_screen (screen) == 0);

  CHECK (SAYS (2, "Usage", "make"));
  CHECK (SAYS (2, "Usage", "make", "a", "b"));
  CHECK (SAYS (2, "Usage", "make", "a", "--size"));
  CHECK (SAYS (2, "Usage", "no-command"));
  CHECK (SAYS (2, "no option --size", "make", "--size", "300x200"));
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

/* The page that a window has for a program which opens it, asks for the usual one, and has chosen
 * some of that. The colors are three bytes. */
static int
has_page (const char *name, unsigned int chosen, int width, int height, uint32_t background,
          uint32_t foreground)
{
  giza_screen_request_t request = request_for (name, 1);
  giza_screen_page_t page;
  giza_screen_t *screen;
  uint32_t colours[2] = { 0, 0 };
  int i;

  memset (&page, 0, sizeof (page));
  request.chosen = chosen;
  screen = _giza_screen_open (&request, &page);
  if (!screen)
    fprintf (stderr, "%s\n", _giza_screen_error ());
  for (i = 0; i < 3; i++)
    {
      colours[0] = 256 * colours[0] + (uint32_t) (255. * page.background[i] + 0.5);
      colours[1] = 256 * colours[1] + (uint32_t) (255. * page.foreground[i] + 0.5);
    }
  if (close_screen (screen) == 0 && screen && page.width == width && page.height == height
      && colours[0] == background && colours[1] == foreground)
    return 1;
  fprintf (stderr, "\"%s\" has %d by %d pixels, #%06x and #%06x\n", name, page.width, page.height,
           (unsigned int) colours[0], (unsigned int) colours[1]);
  return 0;
}

/* A new window has what the user's file says of it, unless the program or a command has chosen
 * something else */
static void
check_defaults (void)
{
  static const char lines[] = "*background: yellow\ngiza*foreground: #0000ff\n"
    "giza*geometry: 600x450+40+30\ngiza*second*geometry: 400x300\n"
    "giza*second*background: white\n";
  const unsigned int size = GIZA_CHOSEN_WIDTH | GIZA_CHOSEN_HEIGHT;
  char other[100], *output;

  stop_program ();
  write_file (".Xdefaults", lines);
  CHECK (has_page ("first", 0, 600, 450, 0xffff00, 0x0000ff));
  CHECK (has_size_soon ("first", 600, 450));
  CHECK (has_page ("second", 0, 400, 300, 0xffffff, 0x0000ff));
  CHECK (has_page ("", 0, 600, 450, 0xffff00, 0x0000ff));
  CHECK (has_page ("sized", size, WIDTH, HEIGHT, 0xffff00, 0x0000ff));
  CHECK (has_page ("colored", GIZA_CHOSEN_BACKGROUND | GIZA_CHOSEN_FOREGROUND, 600, 450, 0,
                   0xffffff));

  CHECK (SAYS (0, "", "make", "a", "--size", "700x500"));
  CHECK (has_page ("a", 0, 700, 500, 0xffff00, 0x0000ff));
  CHECK (SAYS (0, "", "make", "b", "--background", "#336699"));
  CHECK (has_page ("b", 0, 600, 450, 0x336699, 0x0000ff));
  CHECK (SAYS (0, "", "make", "c", "--foreground", "rgb:f/0/0"));
  CHECK (has_page ("c", 0, 600, 450, 0xffff00, 0xff0000));
  /* one side of the size */
  CHECK (SAYS (0, "", "make", "d", "--width", "900"));
  CHECK (has_page ("d", 0, 900, 450, 0xffff00, 0x0000ff));
  CHECK (SAYS (0, "", "make", "e", "--height", "900"));
  CHECK (has_page ("e", 0, 600, 900, 0xffff00, 0x0000ff));
  CHECK (SAYS (0, "", "make", "f", "--width", "900", "--size", "500x400"));
  CHECK (has_page ("f", 0, 900, 400, 0xffff00, 0x0000ff));
  CHECK (SAYS (0, "", "make", "g", "--size", "500x400", "--height", "300"));
  CHECK (has_page ("g", 0, 500, 300, 0xffff00, 0x0000ff));
  CHECK (SAYS (2, "--width cannot be 0", "make", "h", "--width", "0"));
  CHECK (SAYS (2, "--width cannot be 9x", "make", "h", "--width", "9x"));
  CHECK (SAYS (2, "--height cannot be 16001", "make", "h", "--height", "16001"));
  CHECK (SAYS (2, "16000 by 16000 pixels", "make", "h", "--width", "16000", "--height", "16000"));
  CHECK (SAYS (2, "--height is no option, or has no value", "make", "h", "--height"));

  /* the environment counts only for what the file does not have. A change of the file is for new
   * windows. */
  write_file (".Xdefaults", "giza*foreground: red\n");
  setenv ("PGPLOT_BACKGROUND", "blue", 1);
  setenv ("PGPLOT_FOREGROUND", "blue", 1);
  CHECK (SAYS (0, "", "make", "environment"));
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  CHECK (has_page ("environment", 0, WIDTH, HEIGHT, 0x0000ff, 0xff0000));
  CHECK (has_page ("first", 0, 600, 450, 0xffff00, 0x0000ff));

  /* the other file, and the home directory of a program that is on another machine */
  write_file (".Xresources", "giza*geometry: 300x200\n");
  CHECK (has_page ("resources", 0, WIDTH, HEIGHT, 0, 0xff0000));
  snprintf (other, sizeof (other), "%s/.Xdefaults", directory);
  CHECK (unlink (other) == 0);
  setenv ("HOME", "/no such directory", 1);
  CHECK (has_page ("others", 0, 300, 200, 0, 0xffffff));
  setenv ("HOME", directory, 1);
  snprintf (other, sizeof (other), "%s/.Xresources", directory);
  CHECK (unlink (other) == 0);

  /* values that cannot be used stop nobody, and who makes a window hears of them */
  write_file (".Xdefaults", "giza*geometry: 80x99999999\ngiza*background: no such color\n"
              "giza*foreground: red\ngiza*background\n");
  CHECK (has_page ("wrong", 0, WIDTH, HEIGHT, 0, 0xff0000));
  CHECK (COMMAND (output, "make", "heard") == 0 && output);
  CHECK (count (output, "giza-window: The value \"80x99999999\" of geometry in ") == 1);
  CHECK (count (output, "giza-window: The value \"no such color\" of background in ") == 1);
  CHECK (count (output, "/.Xdefaults cannot be used\n") == 2 && count (output, "\n") == 2);
  free (output);
  CHECK (has_page ("heard", 0, WIDTH, HEIGHT, 0, 0xff0000));
  CHECK (COMMAND (output, "make", "quiet", "--size", "300x200", "--background", "blue") == 0
         && output && output[0] == '\0');
  free (output);

  write_file (".Xdefaults", "");
  stop_program ();
}

/* Programs that wait for a slow window program, on this machine and in a session of ssh */
static pid_t slow_ones[2];
static char slow_directories[2][sizeof (directory) + 10];

/* Starts them beside the other checks, as they need some time */
static void
begin_slow (void)
{
  static const char *const connections[] = { "", "192.0.2.1 50000 192.0.2.2 22" };
  char output[100];
  int i;

  for (i = 0; i < 2; i++)
    {
      snprintf (slow_directories[i], sizeof (slow_directories[i]), "%s/slow%d", directory, i);
      snprintf (output, sizeof (output), "%s-says", slow_directories[i]);
      slow_ones[i] = start (self, (const char *const[]) { "slow", slow_directories[i],
                                                          connections[i], NULL }, output);
    }
}

/* A display on another machine can take longer to answer, so that there is more time for it */
static void
end_slow (void)
{
  char output[100], *text;
  int i;

  for (i = 0; i < 2; i++)
    {
      CHECK (wait_for (slow_ones[i]) == 0);
      snprintf (output, sizeof (output), "%s-says", slow_directories[i]);
      text = slurp (output);
      if (!text || !strstr (text, i == 0 ? "was not ready after 10 s\n" : "started\n"))
        {
          fprintf (stderr, "with a slow window program: %s", text ? text : "nothing\n");
          failures++;
        }
      free (text);
    }
}

/* The window program of a session of ssh, and when its last window was closed */
static pid_t remote_program;
static double remote_time;

/* The seconds after which it ends */
#define REMOTE_SECONDS 60.

/* Starts one of its own, beside those of the other checks */
static void
begin_remote (void)
{
  char *usual_starts = strdup (starts_file), path[100];

  snprintf (path, sizeof (path), "%s/remote", directory);
  CHECK (mkdir (path, 0700) == 0);
  setenv ("GIZA_WINDOW_DIR", path, 1);
  setenv ("SSH_CONNECTION", "192.0.2.1 50000 192.0.2.2 22", 1);
  snprintf (starts_file, sizeof (starts_file), "%s/remote-starts", directory);
  setenv ("GIZA_TEST_STARTS", starts_file, 1);

  CHECK (draw ("remote", 1, 0, 1) == 0);
  remote_time = _giza_seconds ();
  close_window ("remote");
  remote_program = others[sizeof (others) / sizeof (others[0]) - 1] = last_started ();

  started[0] = 0;
  nstarted = 0;
  strcpy (starts_file, usual_starts);
  free (usual_starts);
  setenv ("GIZA_TEST_STARTS", starts_file, 1);
  setenv ("GIZA_WINDOW_DIR", directory, 1);
  unsetenv ("SSH_CONNECTION");
}

/* ssh waits for the programs that use its display, so this one does not keep it for long */
static void
end_remote (void)
{
  const double left = remote_time + REMOTE_SECONDS - _giza_seconds ();

  CHECK (left < 1. || send_signal (remote_program, 0));
  CHECK (ends_within (remote_program, MAX (left, 0.) + SOON));
  send_signal (others[sizeof (others) / sizeof (others[0]) - 1], SIGKILL);
  others[sizeof (others) / sizeof (others[0]) - 1] = 0;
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
  setenv ("SSH_CONNECTION", "192.0.2.1 50000 192.0.2.2 22", 1);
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
  CHECK (close_screen (screen) == 0);
  CHECK (ends_within (last_started (), 10.));
  CHECK (_giza_screen_connect (NULL, 0) == GIZA_SCREEN_NOBODY);
  unsetenv ("SSH_CONNECTION");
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
 *  What SDL gets for the windows
 *
 *************************************************************/

/* The directory where SDL writes each picture that it gets into a file */
static char frames[80];

/* The name of the window program, while there is another one for that */
static char *usual_program;

/* The window programs that are started from now on let SDL write its pictures */
static void
begin_frames (void)
{
  const char *const arguments[] = { "-rf", frames, NULL };
  char path[100];

  snprintf (frames, sizeof (frames), "%s/frames", directory);
  CHECK (wait_for (start ("/bin/rm", arguments, NULL)) == 0);
  CHECK (mkdir (frames, 0700) == 0);
  write_file ("in-frames", "#!/bin/sh\ncd \"$GIZA_WINDOW_DIR/frames\" || exit 1\n"
                "SDL_VIDEO_DUMMY_SAVE_FRAMES=1 exec \"$GIZA_WINDOW_DIR/program\" \"$@\"\n");
  snprintf (path, sizeof (path), "%s/in-frames", directory);
  usual_program = strdup (getenv ("GIZA_WINDOW_PROGRAM"));
  setenv ("GIZA_WINDOW_PROGRAM", path, 1);
}

static void
end_frames (void)
{
  setenv ("GIZA_WINDOW_PROGRAM", usual_program, 1);
  free (usual_program);
}

/* The number of pictures that SDL has got, and with a name that of the last one. The files have
 * these numbers at the end of their names. */
static int
count_frames (char *last, size_t size)
{
  DIR *all = opendir (frames);
  const struct dirent *file;
  int n = 0, highest = 0;

  CHECK (all != NULL);
  while (all && (file = readdir (all)))
    {
      const char *end = strrchr (file->d_name, '-');
      const int number = end && strstr (end, ".bmp") ? atoi (end + 1) : 0;

      n += number > 0;
      if (last && number > highest)
        {
          highest = number;
          snprintf (last, size, "%s/%s", frames, file->d_name);
        }
    }
  if (all)
    closedir (all);
  return n;
}

/* Whether there are soon more pictures than n */
static int
is_painted (int n)
{
  const double until = _giza_seconds () + SOON;

  while (count_frames (NULL, 0) <= n && _giza_seconds () < until)
    pause_for (0.01);
  return count_frames (NULL, 0) > n;
}

/* A number of some bytes, of which the lowest is the first */
static int
number_at (const unsigned char *bytes, int nbytes)
{
  uint32_t value = 0;

  while (nbytes-- > 0)
    value = 256 * value + bytes[nbytes];
  return (int) value;
}

/* The last picture that SDL has got, which the caller destroys, or NULL. The rows of the file are
 * from the bottom to the top, with three bytes for a pixel, and a multiple of four in each. */
static cairo_surface_t *
read_last_frame (void)
{
  char name[400] = "";
  cairo_surface_t *picture = NULL;
  const int n = count_frames (name, sizeof (name));
  FILE *file = n > 0 ? fopen (name, "rb") : NULL;
  unsigned char header[54], *row;
  int width = 0, height = 0, x, y;

  if (file && fread (header, sizeof (header), 1, file) == 1)
    {
      width = number_at (header + 18, 4);
      height = number_at (header + 22, 4);
      CHECK (header[0] == 'B' && header[1] == 'M' && number_at (header + 28, 2) == 24);
      CHECK (fseek (file, number_at (header + 10, 4), SEEK_SET) == 0);
    }
  row = calloc (1, (size_t) (3 * width + 4));
  if (_giza_is_screen_size (width, height))
    picture = cairo_image_surface_create (CAIRO_FORMAT_RGB24, width, height);
  for (y = height - 1; picture && y >= 0; y--)
    {
      uint32_t *pixels = (uint32_t *) (void *) (cairo_image_surface_get_data (picture)
                                                + y * cairo_image_surface_get_stride (picture));

      CHECK (fread (row, (size_t) ((3 * width + 3) / 4 * 4), 1, file) == 1);
      for (x = 0; x < width; x++)
        pixels[x] = (uint32_t) number_at (row + 3 * x, 3);
    }
  free (row);
  if (file)
    fclose (file);
  return picture;
}

/* Whether SDL has last got what the window program says that is in a window */
static int
is_shown (const char *window)
{
  cairo_surface_t *picture = get_picture (window), *frame = read_last_frame ();
  const int n = count_different (picture, frame);

  if (n != 0)
    fprintf (stderr, "SDL has got %d by %d pixels for %s, and %d of them are others\n",
             frame ? cairo_image_surface_get_width (frame) : 0,
             frame ? cairo_image_surface_get_height (frame) : 0, window, n);
  cairo_surface_destroy (picture);
  cairo_surface_destroy (frame);
  return n == 0;
}

/* Whether two colors are about the same */
static int
is_like (uint32_t a, uint32_t b)
{
  int shift, is_good = 1;

  for (shift = 0; shift < 24; shift += 8)
    is_good &= abs ((int) (a >> shift & 0xff) - (int) (b >> shift & 0xff)) < 8;
  return is_good;
}

/* SDL gets the picture of a window as it is, and stretched until it is painted at a new size */
static void
check_surface (void)
{
  const uint32_t paper = 0x336699;
  cairo_surface_t *frame;
  int n;

  begin_frames ();
  CHECK (SAYS (0, "", "make", "surface", "--size", "700x500", "--background", "#336699"));
  CHECK (draw ("surface", 1, 0, 6) == 0);
  CHECK (is_shown ("surface"));
  frame = read_last_frame ();
  CHECK (frame && pixel (frame, 350, FIRST_ROW) == 0xffffff && pixel (frame, 350, 450) == paper);
  cairo_surface_destroy (frame);

  n = count_frames (NULL, 0);
  resize ("surface", 1050, 1000);
  frame = read_last_frame ();
  CHECK (count_frames (NULL, 0) > n && has_size (frame, 1050, 1000));
  if (has_size (frame, 1050, 1000))
    {
      /* the row that is painted is two rows now */
      CHECK (is_like (pixel (frame, 1040, 2 * (FIRST_ROW + 30 * ROWS_PER_LINE)), paper));
      CHECK (!is_like (pixel (frame, 1040, 2 * FIRST_ROW + 1), paper));
    }
  cairo_surface_destroy (frame);
  CHECK (has_size_soon ("surface", 1050, 1000));
  CHECK (is_shown ("surface"));
  resize ("surface", 350, 250);
  CHECK (has_size_soon ("surface", 350, 250));
  CHECK (is_shown ("surface"));
  stop_program ();
  end_frames ();
}

/* The seconds that the window program works in a second in which nothing happens */
static double
seconds_when_idle (void)
{
  const double work = work_seconds (last_started ());

  pause_for (1.);
  return work_seconds (last_started ()) - work;
}

/* What the screen refuses for a moment, as while it changes, is painted later, and no program
 * hears of it. If that lasts, a program that draws gets the reason. */
static void
check_refused (void)
{
  static const char reason[] = "There is no surface in this test";
  giza_screen_event_t refuse = event_in ("", GIZA_EVENT_REFUSE);
  giza_screen_event_t drag = event_in ("refused", GIZA_EVENT_DRAG);
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_cursor_request_t request;
  giza_screen_t *screen;
  double idle, work;
  char *output;
  int fd, n;

  /* a display that shows nothing at all has no use, and the next window can have another one */
  begin_frames ();
  close (_giza_screen_connect (NULL, GIZA_SCREEN_MAY_START));
  refuse.code = INT_MAX;
  CHECK (act (refuse) == 0);
  CHECK (try_window ("refused", 1) == NULL);
  CHECK (strstr (_giza_screen_error (), "The window cannot be opened: ") != NULL
         && strstr (_giza_screen_error (), reason) != NULL);
  CHECK (ends_soon (last_started ()));
  n = count_starts ();
  CHECK (draw ("refused", 1, 0, 1) == 0);
  CHECK (count_starts () == n + 1);
  CHECK (is_shown ("refused"));
  pause_for (1.);
  idle = seconds_when_idle ();

  refuse.code = 4;
  CHECK (act (refuse) == 0);
  CHECK (draw ("refused", 1, 1, 1) == 0);
  CHECK (is_shown ("refused"));
  CHECK (act (refuse) == 0);
  CHECK (draw ("another", 1, 0, 3) == 0);
  CHECK (is_shown ("another"));
  CHECK (SAYS (0, "", "destroy", "another"));

  /* while the user drags the edge of a window it changes all the time */
  screen = open_window ("refused", 1);
  refuse.code = INT_MAX;
  drag.code = 3000;
  CHECK (act (refuse) == 0);
  CHECK (act (drag) == 0);
  CHECK (send_lines (screen, 2, 1));
  CHECK (close_screen (screen) == 0);
  refuse.code = 0;
  CHECK (act (refuse) == 0);
  CHECK (is_shown ("refused"));

  screen = open_window ("refused", 1);
  fd = connect_with_window ("refused");
  refuse.code = INT_MAX;
  CHECK (act (refuse) == 0);
  CHECK (send_lines (screen, 3, 1));
  CHECK (close_screen (screen) != 0);
  CHECK (strstr (_giza_screen_error (), reason) != NULL);
  CHECK (try_window ("another", 1) == NULL);
  CHECK (strstr (_giza_screen_error (), reason) != NULL);
  CHECK (SAYS (1, reason, "make", "another"));
  memset (&request, 0, sizeof (request));
  _giza_put_cursor_request (&contents, &request);
  CHECK (is_cursor_refused (fd, &contents, reason));
  free (contents.data);
  CHECK (COMMAND (output, "list") == 0 && output && strcmp (output, "refused\n") == 0);
  free (output);

  /* nobody has to hear of it if the user changes the window, and that is not tried without end */
  resize ("refused", 900, 600);
  pause_for (3.);
  work = seconds_when_idle ();
  printf ("idle: %.3f s of work, and %.3f s after a refusal\n", idle, work);
  CHECK (work < idle + 0.05);
  refuse.code = 4;
  CHECK (act (refuse) == 0);
  n = count_frames (NULL, 0);
  resize ("refused", 800, 500);
  CHECK (is_painted (n));
  CHECK (count_starts () > 0 && send_signal (last_started (), 0));
  CHECK (has_size_soon ("refused", 800, 500));
  CHECK (is_shown ("refused"));
  stop_program ();
  end_frames ();
}

/* Whether the window program says that a page has a size on the screen, and its window another one */
static int
is_measured (giza_screen_t *screen, int page_width, int page_height, int width, int height,
             int window_width, int window_height)
{
  giza_screen_size_t size = { 0, 0, 0, 0 };
  const int failed = _giza_screen_measure (screen, page_width, page_height, &size);

  if (!failed && size.width == width && size.height == height
      && size.window_width == window_width && size.window_height == window_height)
    return 1;
  fprintf (stderr, "%s, a page of %d by %d in a window of %d by %d\n",
           failed ? _giza_screen_error () : "measured", size.width, size.height, size.window_width,
           size.window_height);
  return 0;
}

/* A program asks how large its page is on the screen, and its window */
static void
check_measured (void)
{
  giza_screen_t *screen = open_window ("measured", 1), *other = open_window ("measured", 1);
  giza_screen_size_t size;
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  int fd = connect_with_window ("measured"), private_ones, named, closed;

  CHECK (send_lines (screen, 0, 1));
  CHECK (is_measured (screen, WIDTH, HEIGHT, WIDTH, HEIGHT, WIDTH, HEIGHT));
  /* a page that has not begun is that with its window */
  CHECK (is_measured (screen, 400, 300, 400, 300, WIDTH, HEIGHT));

  /* the page has margins now, but a new one would not have any */
  resize ("measured", 1000, 400);
  CHECK (is_measured (screen, WIDTH, HEIGHT, 610, 400, 1000, 400));
  CHECK (is_measured (screen, 400, 300, 400, 300, 1000, 400));
  CHECK (is_measured (screen, 1000, 400, 1000, 400, 1000, 400));
  resize ("measured", WIDTH, HEIGHT);
  CHECK (has_size_soon ("measured", WIDTH, HEIGHT));
  CHECK (count_lines ("measured") == 1);

  /* one that is closed is not shown for this, and that is no end of the connection */
  close_window ("measured");
  CHECK (_giza_screen_measure (screen, WIDTH, HEIGHT, &size) != 0);
  CHECK (strcmp (_giza_screen_error (), "The window measured is closed") == 0);
  count_windows (&private_ones, &named, &closed);
  CHECK (named == 1 && closed == 1);
  CHECK (send_lines (screen, 1, 1));
  CHECK (close_screen (screen) == 0);
  CHECK (count_lines ("measured") == 2);

  /* half of a size, and one that no page can have */
  _giza_put_32 (&contents, WIDTH);
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_MEASURE, &contents, 0.) == GIZA_SOCKET_FINE);
  CHECK (is_ended (fd, "cannot measure a page for this message"));
  _giza_put_32 (&contents, 0);
  fd = connect_with_window ("measured");
  CHECK (_giza_message_send (fd, GIZA_MESSAGE_MEASURE, &contents, 0.) == GIZA_SOCKET_FINE);
  CHECK (is_ended (fd, "cannot measure a page for this message"));
  free (contents.data);

  CHECK (SAYS (0, "", "destroy", "measured"));
  CHECK (_giza_screen_measure (other, WIDTH, HEIGHT, &size) != 0);
  CHECK (strcmp (_giza_screen_error (), "The window measured was destroyed") == 0);
  _giza_screen_free (other);
  stop_program ();
}

/* A window that takes the whole screen gives it back when it is closed, and has its size from
 * before when it is shown again */
static void
check_full_screen (void)
{
  char *output;

  begin_frames ();
  CHECK (draw ("full", 1, 0, 1) == 0);
  CHECK (act (event_in ("full", GIZA_EVENT_FULL_SCREEN)) == 0);
  /* the screen of the dummy driver */
  CHECK (has_size_soon ("full", 1024, 768));
  CHECK (draw ("full", 1, 1, 1) == 0);
  CHECK (is_shown ("full"));
  close_window ("full");
  CHECK (COMMAND (output, "list") == 0 && output && strcmp (output, "full\tclosed\n") == 0);
  free (output);
  CHECK (draw ("full", 1, 2, 1) == 0);
  CHECK (has_size_soon ("full", WIDTH, HEIGHT));
  CHECK (count_lines ("full") == 3);
  CHECK (is_shown ("full"));
  CHECK (act (event_in ("full", GIZA_EVENT_FULL_SCREEN)) == 0);
  CHECK (SAYS (0, "", "destroy", "full"));
  CHECK (draw ("full", 1, 0, 1) == 0);
  CHECK (act (event_in ("full", GIZA_EVENT_FULL_SCREEN)) == 0);
  stop_program ();
  end_frames ();
}

/* macOS hides all windows of a program that the user hides. They are not closed: the list says so,
 * and the program does not end. What draws in one of them shows it again. */
static void
check_hidden (void)
{
  char *output;
  giza_screen_t *screen;
  int before, n;

  begin_frames ();
  setenv ("GIZA_WINDOW_IDLE", "1", 1);
  CHECK (draw ("hidden", 1, 0, 1) == 0);
  CHECK (draw ("other", 1, 0, 1) == 0);
  before = count_starts ();
  screen = open_window ("shut", 1);
  CHECK (is_painted (2));
  close_window ("shut");
  CHECK (act (event_in ("hidden", GIZA_EVENT_HIDE)) == 0);
  CHECK (COMMAND (output, "list") == 0 && output
         && strcmp (output, "hidden\nother\nshut\tclosed\n") == 0);
  free (output);
  CHECK (SAYS (1, "There is already a window hidden", "make", "hidden"));
  CHECK (SAYS (0, "", "destroy", "other"));
  n = count_frames (NULL, 0);
  CHECK (close_screen (screen) == 0);
  pause_for (1.5);
  CHECK (send_signal (last_started (), 0));
  CHECK (count_frames (NULL, 0) == n);

  CHECK (draw ("hidden", 1, 1, 1) == 0);
  CHECK (is_painted (n));
  CHECK (count_starts () == before);
  CHECK (count_lines ("hidden") == 2);
  CHECK (COMMAND (output, "list") == 0 && output && strcmp (output, "hidden\nshut\tclosed\n") == 0);
  free (output);

  /* the closed one is shown by what draws in it, and the hidden one can be closed */
  CHECK (act (event_in ("hidden", GIZA_EVENT_HIDE)) == 0);
  CHECK (draw ("shut", 1, 0, 3) == 0);
  CHECK (COMMAND (output, "list") == 0 && output && strcmp (output, "hidden\nshut\n") == 0);
  free (output);
  close_window ("shut");
  close_window ("hidden");
  CHECK (ends_within (last_started (), 10.));
  unsetenv ("GIZA_WINDOW_IDLE");
  end_frames ();
}

/*************************************************************
 *
 *  The test
 *
 *************************************************************/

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
    return be_another_program (argv + 1, argc - 1);

  set_up ();
  begin_remote ();
  begin_slow ();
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
  check_old_program ();
  check_stuck ();
  check_many_messages ();
  check_busy ();
  check_connections ();
  check_owner ();
  check_version ();
  check_other_machine ();
  check_no_display ();
  check_no_program ();
  check_no_tests ();
  check_help ();
  check_commands ();
  check_defaults ();
  check_idle ();
  check_closed ();
  check_surface ();
  check_refused ();
  check_measured ();
  check_full_screen ();
  check_hidden ();
  end_slow ();
  end_remote ();
  clean_up ();
  return failures;
}
