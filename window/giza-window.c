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
 * The program that keeps the windows of other programs open, and the commands for its user.
 *
 * It is started by the first program that needs a window, and by "make". From then on it owns
 * all windows of its user on a display. Everything that has to do with SDL is in this file.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-window-server.h"
#include "giza-colour-private.h"
#include "giza-screen-connect-private.h"
#include "giza-version.h"
#include <SDL3/SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/* giza-window-macos.c */
void _giza_set_activation_policy (void);

#define PROGRAM "giza-window"

/* The page of a new window: that of /GWM */
#define DEFAULT_WIDTH 780
#define DEFAULT_HEIGHT 512
#define DEFAULT_UNITS_PER_INCH 85.

/* A property of a window of SDL: the window that it belongs to */
#define WINDOW_PROPERTY "giza.window"

/* Seconds between two looks at the events of SDL while there is no window */
#define PAUSE 1.

static giza_server_t *server;

/*************************************************************
 *
 *  Windows on the screen
 *
 *************************************************************/

/* Does what an event of SDL says */
static void
handle_event (const SDL_Event *event)
{
  SDL_Window *shown;
  giza_shown_t *window;

  if (event->type == SDL_EVENT_QUIT)
    {
      _giza_server_stop (server);
      return;
    }
  if (event->type < SDL_EVENT_WINDOW_FIRST || event->type > SDL_EVENT_WINDOW_LAST)
    return;
  /* the window can be destroyed since */
  shown = SDL_GetWindowFromID (event->window.windowID);
  window = shown ? SDL_GetPointerProperty (SDL_GetWindowProperties (shown), WINDOW_PROPERTY,
                                           NULL) : NULL;
  if (!window)
    return;

  switch (event->type)
    {
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      window->is_changed = 1;
      break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      SDL_HideWindow (shown);
      _giza_server_window_closed (server);
      break;
    default:
      break;
    }
}

static const char *
create_window (giza_shown_t *window, const giza_screen_make_t *make)
{
  SDL_Window *shown = SDL_CreateWindow (window->title, window->page.width, window->page.height,
                                        SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE
                                        | SDL_WINDOW_HIGH_PIXEL_DENSITY);

  if (!shown)
    return SDL_GetError ();
  if (!SDL_SetPointerProperty (SDL_GetWindowProperties (shown), WINDOW_PROPERTY, window))
    {
      SDL_DestroyWindow (shown);
      return SDL_GetError ();
    }
  window->display = shown;
  if (make->has_position)
    SDL_SetWindowPosition (shown, make->x, make->y);
  if (make->is_iconic)
    SDL_MinimizeWindow (shown);
  SDL_ShowWindow (shown);
  return NULL;
}

static void
destroy_window (giza_shown_t *window)
{
  SDL_DestroyWindow (window->display);
  window->display = NULL;
}

static int
is_window_hidden (const giza_shown_t *window)
{
  return (SDL_GetWindowFlags (window->display) & SDL_WINDOW_HIDDEN) != 0;
}

static void
show_window (giza_shown_t *window)
{
  SDL_ShowWindow (window->display);
}

static void
fit_window (giza_shown_t *window)
{
  SDL_SetWindowSize (window->display, window->page.width, window->page.height);
}

static void
measure_window (const giza_shown_t *window, int *width, int *height)
{
  if (!SDL_GetWindowSizeInPixels (window->display, width, height) || *width < 1 || *height < 1)
    {
      *width = window->page.width;
      *height = window->page.height;
    }
}

/* Shows the picture of a window. One that cannot be seen gets an event when that changes. */
static void
paint_window (giza_shown_t *window)
{
  cairo_surface_t *picture = _giza_sheet_picture (window->sheet);
  const int width = cairo_image_surface_get_width (picture);
  const int height = cairo_image_surface_get_height (picture);
  SDL_Surface *source, *target;

  if (SDL_GetWindowFlags (window->display)
      & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED))
    return;

  /* both formats are 32 bits in the order of the machine, with blue in the lowest ones */
  cairo_surface_flush (picture);
  source = SDL_CreateSurfaceFrom (width, height, SDL_PIXELFORMAT_XRGB8888,
                                  cairo_image_surface_get_data (picture),
                                  cairo_image_surface_get_stride (picture));
  target = SDL_GetWindowSurface (window->display);
  if (source && target)
    {
      if (target->w == width && target->h == height)
        SDL_BlitSurface (source, NULL, target, NULL);
      else
        SDL_BlitSurfaceScaled (source, NULL, target, NULL, SDL_SCALEMODE_LINEAR);
      SDL_UpdateWindowSurface (window->display);
    }
  SDL_DestroySurface (source);
}

/* Gives SDL the events that a user would have caused, and does what follows from them unless
 * they are to wait like those of a user */
static void
act_in_window (giza_shown_t *window, const giza_screen_event_t *what)
{
  const SDL_WindowID shown = SDL_GetWindowID (window->display);
  SDL_Event event;

  SDL_zero (event);
  switch (what->kind)
    {
    case GIZA_EVENT_KEY:
      event.type = SDL_EVENT_KEY_DOWN;
      event.key.windowID = shown;
      event.key.key = (SDL_Keycode) what->code;
      event.key.down = true;
      break;
    case GIZA_EVENT_BUTTON:
      event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
      event.button.windowID = shown;
      event.button.button = (Uint8) what->code;
      event.button.down = true;
      event.button.x = (float) what->x;
      event.button.y = (float) what->y;
      break;
    case GIZA_EVENT_MOVE:
      event.type = SDL_EVENT_MOUSE_MOTION;
      event.motion.windowID = shown;
      event.motion.x = (float) what->x;
      event.motion.y = (float) what->y;
      break;
    case GIZA_EVENT_RESIZE:
      SDL_SetWindowSize (window->display, what->width, what->height);
      SDL_SyncWindow (window->display);
      break;
    case GIZA_EVENT_CLOSE:
      event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
      event.window.windowID = shown;
      break;
    }
  if (event.type != 0)
    SDL_PushEvent (&event);
  if (what->is_queued)
    return;

  /* the events of the program itself are not among these */
  SDL_PumpEvents ();
  while (SDL_PeepEvents (&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_USER - 1) > 0)
    handle_event (&event);
}

static int
wake_up (void)
{
  SDL_Event event;

  SDL_zero (event);
  event.type = SDL_EVENT_USER;
  return !SDL_PushEvent (&event);
}

static const giza_display_t display = {
  create_window, destroy_window, is_window_hidden, show_window, fit_window, measure_window,
  paint_window, act_in_window, wake_up
};

/* Does what the user wants, if there is anything */
static void
handle_events (void)
{
  SDL_Event event;

  while (SDL_PollEvent (&event))
    handle_event (&event);
}

/* Waits until the user or another program wants something. SDL can only wait if it has a
 * window. */
static void
wait_for_something (void)
{
  SDL_Event event;

  if (!_giza_server_has_windows (server))
    _giza_server_wait (server, PAUSE);
  else if (SDL_WaitEvent (&event))
    handle_event (&event);
  else
    SDL_Delay (10);
}

/*************************************************************
 *
 *  The program that keeps the windows
 *
 *************************************************************/

/* Tells the program that has started this one how that went. Returns nonzero if it does not
 * wait for that any more. */
static int
report (char what, const char *format, ...)
{
  char message[512] = { what };
  va_list arguments;
  ssize_t n;

  va_start (arguments, format);
  vsnprintf (message + 1, sizeof (message) - 1, format, arguments);
  va_end (arguments);
  do
    n = write (GIZA_SCREEN_PIPE, message, strlen (message));
  while (n < 0 && errno == EINTR);
  close (GIZA_SCREEN_PIPE);
  return n < 0;
}

/* What the user sees of a program that is not one: no place among those that are running, and
 * no focus for its windows unless the user gives it */
static void
set_hints (void)
{
  SDL_SetHint (SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  SDL_SetHint (SDL_HINT_MAC_BACKGROUND_APP, "1");
  /* windows that are closed can be opened again */
  SDL_SetHint (SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
  SDL_SetHint (SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
  SDL_SetHint (SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
  /* so that a signal ends it at once */
  SDL_SetHint (SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  SDL_SetAppMetadata ("Giza", GIZA_VERSION_STRING, PROGRAM);
}

/* Takes hold of the display. Returns nonzero if there is none, which is reported. */
static int
start_display (void)
{
  const char *driver;

  set_hints ();
  if (!SDL_Init (SDL_INIT_VIDEO))
    return report (GIZA_SCREEN_IS_REFUSED, "The window program cannot use the display: %s",
                   SDL_GetError ()), 1;

  /* without a window system this one would take the whole console */
  driver = SDL_GetCurrentVideoDriver ();
  if (strcmp (driver, "kmsdrm") == 0 && !SDL_GetHint (SDL_HINT_VIDEO_DRIVER))
    {
      SDL_Quit ();
      return report (GIZA_SCREEN_IS_REFUSED, "The window program cannot use the display: "
                     "there is no window system"), 1;
    }
  /* as for a remote login while nobody uses the screen. This program would serve everybody who
   * asks later, and could show nothing. */
  if (SDL_GetPrimaryDisplay () == 0)
    {
      SDL_Quit ();
      return report (GIZA_SCREEN_IS_REFUSED, "The window program cannot use the display: "
                     "there is no screen"), 1;
    }
#ifdef __APPLE__
  if (strcmp (driver, "cocoa") == 0)
    _giza_set_activation_policy ();
#endif
  return 0;
}

static int
serve (void)
{
  char reason[1024];

  signal (SIGPIPE, SIG_IGN);
  umask (077);
  /* a program that a library starts must not keep it open, as its end is also a message */
  fcntl (GIZA_SCREEN_PIPE, F_SETFD, FD_CLOEXEC);
  if (start_display () != 0)
    return 1;
  server = _giza_server_create (&display, reason, sizeof (reason));
  if (!server)
    report (GIZA_SCREEN_IS_REFUSED, "%s", reason);
  /* if nobody waits for it, as the program that has started it was ended, it is not needed */
  else if (report (GIZA_SCREEN_IS_READY, "") == 0)
    {
      _giza_server_open (server);
      while (_giza_server_is_running (server))
        {
          if (_giza_server_work (server) == 0)
            wait_for_something ();
          handle_events ();
        }
    }
  _giza_server_destroy (server);
  SDL_Quit ();
  return server == NULL;
}

/*************************************************************
 *
 *  Commands
 *
 *************************************************************/

/* Writes how to use the program, after what is wrong if there is something */
static int
show_usage (const char *format, ...)
{
  va_list arguments;

  if (format)
    {
      fprintf (stderr, PROGRAM ": ");
      va_start (arguments, format);
      vfprintf (stderr, format, arguments);
      va_end (arguments);
      fprintf (stderr, "\n");
    }
  fprintf (format ? stderr : stdout,
           "Usage: " PROGRAM " make NAME [--size WIDTHxHEIGHT] [--position X,Y]\n"
           "                   [--title TITLE] [--background COLOR] [--foreground COLOR]\n"
           "                   [--iconic]\n"
           "       " PROGRAM " destroy NAME\n"
           "       " PROGRAM " list\n"
           "       " PROGRAM " stop\n"
           "\n"
           "Sizes and positions are in pixels. A color is a name or #RRGGBB.\n");
  return format ? 2 : 0;
}

/* Reads a color: its name, as in PGPLOT_BACKGROUND, or # and six digits. Returns nonzero if it
 * is neither. */
static int
read_colour (const char *text, double colour[3])
{
  unsigned int part[3];
  float rgb[3];
  int i;

  if (text[0] == '#')
    {
      if (strlen (text) != 7 || strspn (text + 1, "0123456789abcdefABCDEF") != 6
          || sscanf (text + 1, "%2x%2x%2x", &part[0], &part[1], &part[2]) != 3)
        return 1;
      for (i = 0; i < 3; i++)
        colour[i] = part[i] / 255.;
      return 0;
    }
  if (_giza_find_colour (text, 1, rgb, NULL) != 0)
    return 1;
  for (i = 0; i < 3; i++)
    colour[i] = rgb[i];
  return 0;
}

/* The color that a variable of the environment names, if there is one */
static void
read_colour_of (const char *variable, double colour[3])
{
  const char *name = _giza_environment (variable);

  if (name && read_colour (name, colour) != 0)
    fprintf (stderr, PROGRAM ": No color has the name \"%s\" of %s\n", name, variable);
}

/* Two whole numbers with something between them, and nothing else */
static int
read_pair (const char *text, char between, int *first, int *second)
{
  char found, more;

  return sscanf (text, "%d%c%d%c", first, &found, second, &more) != 3 || found != between;
}

/* Reads what a new window is to be. Returns nonzero, after a message, if that is wrong. */
static int
read_options (int n, char **arguments, giza_screen_make_t *make)
{
  giza_screen_request_t *window = &make->window;
  int i;

  for (i = 0; i < n; i++)
    {
      const char *option = arguments[i], *value = i + 1 < n ? arguments[i + 1] : NULL;

      if (strcmp (option, "--iconic") == 0)
        {
          make->is_iconic = 1;
          continue;
        }
      if (option[0] != '-')
        return show_usage ("There can only be one name");
      if (!value)
        return show_usage ("%s is no option, or has no value", option);
      i++;
      if (strcmp (option, "--size") == 0)
        {
          if (read_pair (value, 'x', &window->width, &window->height) != 0
              || !_giza_is_screen_size (window->width, window->height))
            return show_usage ("The value of --size cannot be %s", value);
        }
      else if (strcmp (option, "--position") == 0)
        {
          if (read_pair (value, ',', &make->x, &make->y) != 0)
            return show_usage ("The value of --position cannot be %s", value);
          make->has_position = 1;
        }
      else if (strcmp (option, "--title") == 0)
        snprintf (window->title, sizeof (window->title), "%s", value);
      else if (strcmp (option, "--background") == 0
               || strcmp (option, "--foreground") == 0)
        {
          if (read_colour (value, option[2] == 'b' ? window->background
                           : window->foreground) != 0)
            return show_usage ("No color has the name \"%s\"", value);
        }
      else
        return show_usage ("There is no option %s", option);
    }
  return 0;
}

/* Sends a message to the window program, or to the one that has a window of its own. Returns
 * the status of the command, after a message if it failed, or -1 if there is no program. */
static int
ask (const char *window, int how, giza_message_type_t type, const giza_bytes_t *contents,
     giza_message_type_t wanted, giza_message_t *answer)
{
  const int fd = _giza_screen_connect (window, how);

  if (fd == GIZA_SCREEN_NOBODY)
    return -1;
  if (fd < 0 || _giza_screen_ask (fd, type, contents, wanted, answer) != 0)
    {
      fprintf (stderr, PROGRAM ": %s\n", _giza_screen_error ());
      return 1;
    }
  close (fd);
  return 0;
}

static int
make_window (const char *name, int n, char **arguments)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_screen_make_t make;
  int status, i;

  memset (&make, 0, sizeof (make));
  if (name[0] == '-')
    return show_usage ("There is no option %s", name);
  if (strlen (name) >= sizeof (make.window.name))
    return show_usage ("The name is too long");
  strcpy (make.window.name, name);
  make.window.width = DEFAULT_WIDTH;
  make.window.height = DEFAULT_HEIGHT;
  make.window.units_per_inch = DEFAULT_UNITS_PER_INCH;
  for (i = 0; i < 3; i++)
    make.window.foreground[i] = 1.;
  read_colour_of ("PGPLOT_BACKGROUND", make.window.background);
  read_colour_of ("PGPLOT_FOREGROUND", make.window.foreground);
  status = read_options (n, arguments, &make);
  if (status != 0)
    return status;

  _giza_put_screen_make (&contents, &make);
  status = ask (name, GIZA_SCREEN_MAY_START, GIZA_MESSAGE_MAKE, &contents, GIZA_MESSAGE_DONE,
                NULL);
  free (contents.data);
  return status;
}

static int
destroy (const char *name)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  int status;

  _giza_put_text (&contents, name);
  status = ask (name, 0, GIZA_MESSAGE_DESTROY, &contents, GIZA_MESSAGE_DONE, NULL);
  free (contents.data);
  if (status >= 0)
    return status;
  fprintf (stderr, PROGRAM ": There is no window %s\n", name);
  return 1;
}

/* Writes the names of the windows. Those without one belong to programs that are running. */
static int
list_windows (void)
{
  giza_message_t answer;
  giza_reader_t reader;
  giza_screen_name_t name;
  const int status = ask (NULL, 0, GIZA_MESSAGE_LIST, NULL, GIZA_MESSAGE_NAMES, &answer);

  if (status != 0)
    return MAX (status, 0);
  for (reader = _giza_message_contents (&answer); reader.left > 0 && !reader.error;)
    {
      _giza_read_screen_name (&reader, &name);
      if (!reader.error && !name.is_private)
        printf ("%s\n", name.name);
    }
  _giza_message_free (&answer);
  return 0;
}

static int
stop (void)
{
  const int status = ask (NULL, GIZA_SCREEN_ANY_VERSION, GIZA_MESSAGE_STOP, NULL,
                          GIZA_MESSAGE_DONE, NULL);

  return MAX (status, 0);
}

int
main (int argc, char **argv)
{
  const char *command = argc > 1 ? argv[1] : "";
  struct stat info;

  if (strcmp (command, GIZA_SCREEN_SERVE) == 0 && argc == 2
      && fstat (GIZA_SCREEN_PIPE, &info) == 0 && S_ISFIFO (info.st_mode))
    return serve ();
  if (strcmp (command, "--help") == 0)
    return show_usage (NULL);
  if (strcmp (command, "make") == 0 && argc > 2)
    return make_window (argv[2], argc - 3, argv + 3);
  if (strcmp (command, "destroy") == 0 && argc == 3)
    return destroy (argv[2]);
  if (strcmp (command, "list") == 0 && argc == 2)
    return list_windows ();
  if (strcmp (command, "stop") == 0 && argc == 2)
    return stop ();
  return show_usage ("This is not one of its commands");
}
