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
#include "giza-window-cursor.h"
#include "giza-window-defaults.h"
#include "giza-window-macos.h"
#include "giza-window-ssh.h"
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

#define PROGRAM "giza-window"

/* The page of a new window: that of /GWM */
#define DEFAULT_WIDTH 780
#define DEFAULT_HEIGHT 512
#define DEFAULT_UNITS_PER_INCH 85.

/* A property of a window of SDL: the window that it belongs to */
#define WINDOW_PROPERTY "giza.window"

/* The same: what the events up to now have said of a window that SDL says is minimized. SDL says
 * so when it reads the events, and those from before it was minimized can still come after that. */
#define MINIMIZED_PROPERTY "giza.minimized"
#define IS_NOT_YET_MINIMIZED 0
#define IS_MINIMIZED 1
#define IS_BACK 2                /* on the screen, though SDL still says that it is minimized */

/* An event of this program: the user drags the edge of a window for some milliseconds. Only tests
 * have it. */
#define DRAG_EVENT (SDL_EVENT_USER + 1)

/* Seconds between two looks at the events of SDL while there is no window. On macOS a window that
 * is destroyed goes from the screen at the first look after that. So there are more looks for some
 * milliseconds. */
#define PAUSE 1.
#define SHORT_PAUSE 0.02
#define SHORT_PAUSES_TIME 250

/* Milliseconds after the keyboard went back at which a window is put in front again */
static const Uint64 lift_times[] = { 100, 250, 500 };

static giza_server_t *server;

/* The main thread waits for the user, and is not in the middle of anything else */
static int is_waiting;

/* Until when there are short pauses, on the clock of SDL */
static Uint64 short_pauses_end;

/* The window that is to stay in front after the keyboard went back, or 0 if there is none yet, when
 * that was, and how many of the lifts are over */
static SDL_WindowID left_window;
static Uint64 left_time;
static size_t nlifts = SDL_arraysize (lift_times);

/* SDL has shown a picture */
static int has_shown;

/* The pictures that are refused next, for a test */
static int nrefused;

/*************************************************************
 *
 *  Windows on the screen
 *
 *************************************************************/

/* The window that SDL shows, or NULL if there is none any more */
static giza_shown_t *
window_of (SDL_Window *shown)
{
  return shown ? SDL_GetPointerProperty (SDL_GetWindowProperties (shown), WINDOW_PROPERTY, NULL)
    : NULL;
}

/* What the events have said, which is one of the three above */
static Sint64
minimized_state_of (SDL_Window *shown)
{
  return SDL_GetNumberProperty (SDL_GetWindowProperties (shown), MINIMIZED_PROPERTY,
                                IS_NOT_YET_MINIMIZED);
}

static void
set_minimized_state (SDL_Window *shown, Sint64 state)
{
  SDL_SetNumberProperty (SDL_GetWindowProperties (shown), MINIMIZED_PROPERTY, state);
}

/* Whether a window is minimized. Before version 3.4.22 SDL goes on to say so of one that is back
 * on the screen, if a window manager of X11 has no _NET_WM_STATE. */
static int
is_minimized (SDL_Window *shown)
{
  return (SDL_GetWindowFlags (shown) & SDL_WINDOW_MINIMIZED)
    && minimized_state_of (shown) != IS_BACK;
}

/* Whether the user sees a window, which can be NULL, if no other one is before it */
static int
is_on_screen (SDL_Window *shown)
{
  return shown && !(SDL_GetWindowFlags (shown) & SDL_WINDOW_HIDDEN) && !is_minimized (shown);
}

/* What macOS has for a window, or NULL */
static void *
macos_window_of (SDL_Window *shown)
{
  return SDL_GetPointerProperty (SDL_GetWindowProperties (shown),
                                 SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
}

/* Puts a window before those of other programs, on macOS, where a window does not come there
 * without the keyboard */
static void
put_in_front (SDL_Window *shown)
{
  if (is_on_screen (shown))
    _giza_macos_put_in_front (macos_window_of (shown));
}

/* Passes over the lifts whose time has come. Returns nonzero if there are any. */
static int
is_lift_due (void)
{
  const Uint64 elapsed = (SDL_GetTicksNS () - left_time) / 1000000;
  const size_t n = nlifts;

  while (nlifts < SDL_arraysize (lift_times) && elapsed >= lift_times[nlifts])
    nlifts++;
  return nlifts > n;
}

/* The keyboard goes back. A window, which can be NULL, stays in front, or one that is shown soon
 * after. */
static void
start_lifts (SDL_Window *shown)
{
  left_window = shown ? SDL_GetWindowID (shown) : 0;
  left_time = SDL_GetTicksNS ();
  nlifts = 0;
  put_in_front (shown);
}

/* The windows of the program that gets the keyboard back come to the front some time later, and
 * nothing says when. This puts the window that is to stay there before them again, a few times,
 * unless the user goes elsewhere. It looks where the keyboard is also without such a window.
 * Returns the milliseconds until it has to be called, or -1. */
static Sint32
lift_left_window (void)
{
  SDL_Window *shown;
  Sint64 elapsed;

  if (is_lift_due ())
    {
      shown = SDL_GetWindowFromID (left_window);
      if (!_giza_macos_is_given_back ())
        nlifts = SDL_arraysize (lift_times);
      else if (is_on_screen (shown))
        {
          /* a program that hides may only be hidden after the window was shown */
          _giza_macos_unhide ();
          put_in_front (shown);
        }
    }
  if (nlifts == SDL_arraysize (lift_times))
    {
      _giza_macos_end_giving_back ();
      return -1;
    }
  elapsed = (Sint64) (SDL_GetTicksNS () - left_time) / 1000000;
  return (Sint32) MAX ((Sint64) lift_times[nlifts] - elapsed, 0);
}

/* If no window is left that the user sees, the keyboard goes back on macOS, where a program
 * keeps it without a window. That is to the program that had it, or if nobody knows which one that
 * was, to the one that macOS chooses. */
static void
check_windows (void)
{
  int n = 0, nseen = 0, i;
  SDL_Window **windows = SDL_GetWindows (&n);

  for (i = 0; i < n; i++)
    nseen += !(SDL_GetWindowFlags (windows[i]) & SDL_WINDOW_HIDDEN);
  SDL_free (windows);
  if (nseen == 0 && (_giza_macos_give_back () || _giza_macos_hide ()))
    start_lifts (NULL);
}

/* The pointer is a cross in a window whose cursor a program waits for */
static void
choose_pointer (void)
{
  static SDL_Cursor *cross;
  const giza_shown_t *window = window_of (SDL_GetMouseFocus ());

  if (!cross)
    cross = SDL_CreateSystemCursor (SDL_SYSTEM_CURSOR_CROSSHAIR);
  SDL_SetCursor (cross && window && _giza_cursor_is_wanted (window) ? cross
                 : SDL_GetDefaultCursor ());
}

/* What XLookupString of X11 makes of a key that is pressed with Control */
static char
control_character (SDL_Keycode key)
{
  if ((key >= '@' && key < 0x7f) || key == ' ')
    return (char) (key & 0x1f);
  if (key >= '3' && key <= '7')
    return (char) (key - '3' + 27);
  if (key == '8')
    return 0x7f;
  return key == '/' ? 0x1f : '\0';
}

/* The character of a key that writes nothing, or 0 */
static char
key_character (const SDL_KeyboardEvent *key)
{
  switch (key->key)
    {
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      return '\r';
    case SDLK_BACKSPACE:
    case SDLK_TAB:
    case SDLK_ESCAPE:
    case SDLK_DELETE:
      return (char) key->key;
    default:
      return key->mod & SDL_KMOD_CTRL ? control_character (key->key) : '\0';
    }
}

/* A window that takes the whole screen gives it back, and gets its size from before. On macOS it
 * has a desktop of its own, which would stay and be empty if the window were hidden there. Both
 * ways take some time, and SDL says only at the end of the first that the window has the screen. */
static void
leave_full_screen (SDL_Window *shown)
{
  SDL_SyncWindow (shown);
  if (SDL_GetWindowFlags (shown) & SDL_WINDOW_FULLSCREEN)
    {
      SDL_SetWindowFullscreen (shown, false);
      SDL_SyncWindow (shown);
    }
}

/* The user closes a window, which keeps its drawing */
static void
close_window (giza_shown_t *window)
{
  leave_full_screen (window->display);
  _giza_macos_do_not_fade (macos_window_of (window->display));
  SDL_HideWindow (window->display);
  check_windows ();
  _giza_server_window_closed (server, window);
}

#ifdef __APPLE__
/* A key is pressed with Command. Elsewhere on macOS the menu has these keys, but this program has
 * none. They are not for the program that waits for the cursor. */
static void
handle_command_key (giza_shown_t *window, const SDL_KeyboardEvent *key)
{
  if (key->repeat || (key->mod & (SDL_KMOD_SHIFT | SDL_KMOD_CTRL | SDL_KMOD_ALT)))
    return;
  if (key->key == SDLK_W)
    close_window (window);
  else if (key->key == SDLK_M)
    SDL_MinimizeWindow (window->display);
  else if (key->key == SDLK_Q)
    _giza_server_stop (server);
}
#endif

/* A key is pressed. As in gwmdriv.c the arrow keys, which are also on the keypad, move the
 * cursor by a pixel of the page, or by ten with Shift. */
static void
handle_key (giza_shown_t *window, const SDL_KeyboardEvent *key)
{
  const int step = key->mod & SDL_KMOD_SHIFT ? 10 : 1;
  SDL_Event next;
  const int has_text = SDL_PeepEvents (&next, 1, SDL_PEEKEVENT, SDL_EVENT_FIRST,
                                       SDL_EVENT_USER - 1) == 1
    && next.type == SDL_EVENT_TEXT_INPUT;

#ifdef __APPLE__
  if (key->mod & SDL_KMOD_GUI)
    {
      if (has_text)
        SDL_PeepEvents (&next, 1, SDL_GETEVENT, SDL_EVENT_TEXT_INPUT, SDL_EVENT_TEXT_INPUT);
      handle_command_key (window, key);
      return;
    }
#endif
  /* what a key writes follows it at once, and counts instead of it */
  if (has_text)
    return;

  switch (key->key)
    {
    case SDLK_LEFT:
    case SDLK_KP_4:
      _giza_cursor_stepped (server, window, -step, 0);
      break;
    case SDLK_RIGHT:
    case SDLK_KP_6:
      _giza_cursor_stepped (server, window, step, 0);
      break;
    case SDLK_UP:
    case SDLK_KP_8:
      _giza_cursor_stepped (server, window, 0, -step);
      break;
    case SDLK_DOWN:
    case SDLK_KP_2:
      _giza_cursor_stepped (server, window, 0, step);
      break;
    default:
      _giza_cursor_typed (server, window, key_character (key));
    }
}

/* The keyboard or the mouse is used in a window */
static void
handle_input (giza_shown_t *window, const SDL_Event *event)
{
  const double density = SDL_GetWindowPixelDensity (window->display);

  switch (event->type)
    {
    case SDL_EVENT_KEY_DOWN:
      handle_key (window, &event->key);
      break;
    case SDL_EVENT_TEXT_INPUT:
      /* only what is a single byte */
      if (event->text.text[0] && !event->text.text[1])
        _giza_cursor_typed (server, window, event->text.text[0]);
      break;
    case SDL_EVENT_MOUSE_MOTION:
      _giza_cursor_moved (window, density * event->motion.x, density * event->motion.y,
                          density);
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      _giza_cursor_clicked (server, window, event->button.button, density * event->button.x,
                            density * event->button.y, density);
      break;
    default:
      break;
    }
}

/* A window that was minimized is on the screen again */
static void
welcome_window (giza_shown_t *window, Sint64 state)
{
  set_minimized_state (window->display, state);
  if (_giza_cursor_is_wanted (window))
    SDL_RaiseWindow (window->display);
  _giza_cursor_returned (server, window);
  window->is_changed = 1;
}

/* What SDL does while the user drags the edge of a window on macOS: it does not return, and says
 * many times that the window is to be painted */
static void
drag_window (SDL_Window *shown, int milliseconds)
{
  const Uint64 end = SDL_GetTicks () + (Uint64) milliseconds;
  SDL_Event event;

  is_waiting = 1;
  while (SDL_GetTicks () < end)
    {
      SDL_zero (event);
      event.type = SDL_EVENT_WINDOW_EXPOSED;
      event.window.windowID = SDL_GetWindowID (shown);
      event.window.data1 = 1;
      SDL_PushEvent (&event);
      SDL_Delay (16);
    }
  is_waiting = 0;
}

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
  shown = SDL_GetWindowFromEvent (event);
  window = window_of (shown);
  if (!window)
    return;

  switch (event->type)
    {
    case SDL_EVENT_WINDOW_MINIMIZED:
      set_minimized_state (shown, IS_MINIMIZED);
      break;
    case SDL_EVENT_WINDOW_OCCLUDED:
      /* if it is minimized once more SDL says only that nothing is seen of the window */
      if (minimized_state_of (shown) == IS_BACK)
        set_minimized_state (shown, IS_MINIMIZED);
      break;
    case SDL_EVENT_WINDOW_RESTORED:
      welcome_window (window, IS_NOT_YET_MINIMIZED);
      break;
    case SDL_EVENT_WINDOW_EXPOSED:
      /* X11 says this only of windows that are on the screen */
      if (!(SDL_GetWindowFlags (shown) & SDL_WINDOW_MINIMIZED))
        set_minimized_state (shown, IS_NOT_YET_MINIMIZED);
      else if (minimized_state_of (shown) == IS_MINIMIZED
               && strcmp (SDL_GetCurrentVideoDriver (), "x11") == 0)
        welcome_window (window, IS_BACK);
      window->is_changed = 1;
      break;
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      window->is_changed = 1;
      break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      close_window (window);
      break;
    case DRAG_EVENT:
      drag_window (shown, event->user.code);
      break;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
      choose_pointer ();
      break;
    default:
      handle_input (window, event);
      break;
    }
}

/* A window comes to the front when it is shown, but does not get the keyboard. While the keyboard
 * goes back it is the one that stays there, and not the window that was left before. */
static void
show_window (giza_shown_t *window)
{
  _giza_macos_unhide ();
  /* one that was minimized when the user closed it would be that again */
  if (is_minimized (window->display))
    SDL_RestoreWindow (window->display);
  SDL_ShowWindow (window->display);
  put_in_front (window->display);
  is_lift_due ();
  left_window = SDL_GetWindowID (window->display);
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
    {
      SDL_MinimizeWindow (shown);
      SDL_ShowWindow (shown);
    }
  else
    show_window (window);
  return NULL;
}

static void
destroy_window (giza_shown_t *window)
{
  /* the desktop of a window goes with the program too */
  if (_giza_server_is_running (server))
    leave_full_screen (window->display);
  _giza_macos_do_not_fade (macos_window_of (window->display));
  SDL_DestroyWindow (window->display);
  window->display = NULL;
  short_pauses_end = SDL_GetTicks () + SHORT_PAUSES_TIME;
  check_windows ();
}

/* Whether a window is not on the screen, as the user has closed it, or as macOS hides all windows of
 * this program. That does not count one that is minimized. */
static int
is_window_hidden (const giza_shown_t *window)
{
  return (SDL_GetWindowFlags (window->display) & SDL_WINDOW_HIDDEN) != 0;
}

/* Whether a window can get another size now. SDL gives one that fills the screen its new size later,
 * or not at all. */
static int
can_fit_window (const giza_shown_t *window)
{
  return (SDL_GetWindowFlags (window->display)
          & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED)) == 0;
}

static void
measure_units (const giza_shown_t *window, int *width, int *height)
{
  if (!SDL_GetWindowSize (window->display, width, height) || *width < 1 || *height < 1)
    {
      *width = window->page.width;
      *height = window->page.height;
    }
}

/* Waits for the window manager, but not for long, as the page is painted at the new size next. A
 * window that fills the screen and has the size already does not get it again, as it would have that
 * size also when the user makes it smaller. For any other window SDL can say a size that is about to
 * change, as the one before has not come yet. */
static void
fit_window (giza_shown_t *window)
{
  int width, height;

  measure_units (window, &width, &height);
  if (!can_fit_window (window) && width == window->page.width && height == window->page.height)
    return;
  SDL_SetWindowSize (window->display, window->page.width, window->page.height);
  SDL_SyncWindow (window->display);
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

/* What SDL has for the picture of a window, or NULL */
static SDL_Surface *
surface_of (SDL_Window *shown)
{
  if (nrefused == 0)
    return SDL_GetWindowSurface (shown);
  nrefused--;
  SDL_SetError ("There is no surface in this test");
  return NULL;
}

/* Why SDL cannot show a picture, which is the same text until the next time. Its driver for Wayland
 * needs OpenGL or Vulkan for all windows, and that for X11 does not. Only another window program can
 * have that driver, and this one ends only if it has never shown a picture. */
static const char *
find_refusal (void)
{
  static char reason[600];
  const char *driver = SDL_GetCurrentVideoDriver ();

  snprintf (reason, sizeof (reason), "%s%s", SDL_GetError (),
            !has_shown && driver && strcmp (driver, "wayland") == 0
            && _giza_environment ("DISPLAY")
            ? ". It may work with SDL_VIDEO_DRIVER=x11 in the environment" : "");
  return reason;
}

/* Shows a picture in a window. One that cannot be seen gets an event when that changes. */
static const char *
paint_window (giza_shown_t *window, cairo_surface_t *picture, int *is_shown)
{
  const int width = cairo_image_surface_get_width (picture);
  const int height = cairo_image_surface_get_height (picture);
  SDL_Surface *source, *target;
  int is_blitted;

  if (!is_on_screen (window->display)
      || (SDL_GetWindowFlags (window->display) & SDL_WINDOW_OCCLUDED))
    return NULL;

  /* both formats are 32 bits in the order of the machine, with blue in the lowest ones */
  cairo_surface_flush (picture);
  source = SDL_CreateSurfaceFrom (width, height, SDL_PIXELFORMAT_XRGB8888,
                                  cairo_image_surface_get_data (picture),
                                  cairo_image_surface_get_stride (picture));
  target = surface_of (window->display);
  if (!source || !target)
    is_blitted = 0;
  else if (target->w == width && target->h == height)
    is_blitted = SDL_BlitSurface (source, NULL, target, NULL);
  else
    is_blitted = SDL_BlitSurfaceScaled (source, NULL, target, NULL, SDL_SCALEMODE_LINEAR);
  *is_shown = is_blitted && SDL_UpdateWindowSurface (window->display);
  has_shown |= *is_shown;
  SDL_DestroySurface (source);
  return *is_shown ? NULL : find_refusal ();
}

/* Waits until SDL knows more of what the window system does with a window */
static void
settle_window (giza_shown_t *window)
{
  (void) window;
  SDL_PumpEvents ();
  SDL_Delay (50);
}

/* What the user did in a window that SDL has not been asked for yet, and which is dropped */
typedef struct {
  giza_shown_t *window;
  SDL_WindowID shown;
  double density;
  int only_movements;
} old_input_t;

/* For SDL_FilterEvents: false for an event that is dropped. The cursor still follows the pointer
 * to where it is, unless that is about to be put elsewhere. */
static bool SDLCALL
is_no_old_input (void *argument, SDL_Event *event)
{
  const old_input_t *old = argument;

  switch (event->type)
    {
    case SDL_EVENT_KEY_DOWN:
      return old->only_movements || event->key.windowID != old->shown;
    case SDL_EVENT_TEXT_INPUT:
      return old->only_movements || event->text.windowID != old->shown;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      return old->only_movements || event->button.windowID != old->shown;
    case SDL_EVENT_MOUSE_MOTION:
      if (event->motion.windowID != old->shown)
        return true;
      if (!old->only_movements)
        _giza_cursor_moved (old->window, old->density * event->motion.x,
                            old->density * event->motion.y, old->density);
      return false;
    default:
      return true;
    }
}

/* Drops the keys, buttons and movements of a window that are still in the queue, as xwdriv.c does
 * when a program asks for the cursor. All other events stay there in their order. The times of
 * events do not say what was before, as each window system has its own clock for them. */
static void
drop_old_input (giza_shown_t *window, int only_movements)
{
  old_input_t old;

  old.window = window;
  old.shown = SDL_GetWindowID (window->display);
  old.density = SDL_GetWindowPixelDensity (window->display);
  old.only_movements = only_movements;
  SDL_PumpEvents ();
  SDL_FilterEvents (is_no_old_input, &old);
}

/* A window that a program waits for comes to the front with the keyboard, also if the user has
 * minimized it. That it is restored can take some time. */
static void
begin_input (giza_shown_t *window, int only_clicks)
{
  SDL_Window *shown = window->display;

  if (only_clicks)
    {
      drop_old_input (window, 0);
      return;
    }
  nlifts = SDL_arraysize (lift_times);
  _giza_macos_remember_front ();
  _giza_macos_unhide ();
  if (is_minimized (shown))
    SDL_RestoreWindow (shown);
  SDL_RaiseWindow (shown);
  SDL_StartTextInput (shown);
  choose_pointer ();
  drop_old_input (window, 0);
}

static void
end_input (giza_shown_t *window)
{
  SDL_StopTextInput (window->display);
  choose_pointer ();
}

/* Moves the pointer to a place in a window, in pixels, where the window system allows that. A
 * window that is restored is still minimized until SDL says that it is not. */
static int
place_pointer (giza_shown_t *window, double x, double y)
{
  const double density = SDL_GetWindowPixelDensity (window->display);
  int left = 0, top = 0;

  drop_old_input (window, 1);
  if (is_minimized (window->display))
    return 1;
  /* SDL_WarpMouseInWindow does nothing in a window that is minimized for SDL */
  if ((SDL_GetWindowFlags (window->display) & SDL_WINDOW_MINIMIZED)
      && SDL_GetWindowPosition (window->display, &left, &top))
    SDL_WarpMouseGlobal ((float) (left + x / density), (float) (top + y / density));
  else
    SDL_WarpMouseInWindow (window->display, (float) (x / density), (float) (y / density));
  return 0;
}

/* Gives the keyboard back to the program that had it before the first one asked for a cursor.
 * Only macOS needs that, where a window that is in front without the keyboard has to be put
 * there. */
static void
leave_window (giza_shown_t *window)
{
  if (_giza_macos_give_back ())
    start_lifts (window ? window->display : NULL);
}

/* What macOS does with all windows when the user hides the program */
static void
hide_all_windows (void)
{
  int n = 0, i;
  SDL_Window **windows = SDL_GetWindows (&n);

  for (i = 0; i < n; i++)
    SDL_HideWindow (windows[i]);
  SDL_free (windows);
}

/* Gives SDL the events that a user would have caused, and does what follows from them unless
 * they are to wait like those of a user */
static void
act_in_window (giza_shown_t *window, const giza_screen_event_t *what)
{
  static char text[sizeof (what->text)];        /* until SDL is done with the event */
  const Uint64 long_ago = 1;                    /* window systems can have another clock */
  const SDL_WindowID shown = window ? SDL_GetWindowID (window->display) : 0;
  SDL_Event event;

  SDL_zero (event);
  switch (what->kind)
    {
    case GIZA_EVENT_KEY:
      event.type = SDL_EVENT_KEY_DOWN;
      event.key.windowID = shown;
      event.key.key = (SDL_Keycode) what->code;
      event.key.mod = (SDL_Keymod) what->modifiers;
      event.key.down = true;
      if (!what->text[0])
        break;
      event.common.timestamp = long_ago;
      SDL_PushEvent (&event);
      SDL_zero (event);
      memcpy (text, what->text, sizeof (text));
      event.type = SDL_EVENT_TEXT_INPUT;
      event.text.windowID = shown;
      event.text.text = text;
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
    case GIZA_EVENT_DRAG:
      event.type = DRAG_EVENT;
      event.user.windowID = shown;
      event.user.code = what->code;
      break;
    case GIZA_EVENT_HIDE:
      hide_all_windows ();
      break;
    case GIZA_EVENT_FULL_SCREEN:
      SDL_SetWindowFullscreen (window->display, true);
      if (!what->is_queued)
        SDL_SyncWindow (window->display);
      break;
    case GIZA_EVENT_REFUSE:
      nrefused = MAX (what->code, 0);
      break;
    }
  event.common.timestamp = long_ago;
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
  create_window, destroy_window, is_window_hidden, show_window, fit_window, can_fit_window,
  measure_window, measure_units, paint_window, settle_window, begin_input, end_input,
  place_pointer, leave_window, act_in_window, wake_up
};

/* While the user drags the edge of a window on macOS, SDL does not return from the look for events.
 * It says many times that the window is to be painted, which this function can do, as it gets these
 * events in the main thread. All others can come in any thread. Programs that draw go on too. */
static bool SDLCALL
serve_while_dragged (void *argument, SDL_Event *event)
{
  giza_shown_t *window;

  (void) argument;
  if (event->type == SDL_EVENT_WINDOW_EXPOSED && event->window.data1 && is_waiting)
    {
      is_waiting = 0;
      window = window_of (SDL_GetWindowFromEvent (event));
      if (window)
        window->is_changed = 1;
      _giza_server_work (server, 1);
      is_waiting = 1;
    }
  return true;
}

/* The next event that is there, or that comes in some milliseconds if these are not 0. Negative
 * ones have no end. */
static bool
get_event (SDL_Event *event, Sint32 milliseconds)
{
  bool is_there;

  is_waiting = 1;
  is_there = SDL_WaitEventTimeout (event, milliseconds);
  is_waiting = 0;
  return is_there;
}

/* Does what the user wants, if there is anything */
static void
handle_events (void)
{
  SDL_Event event;

  while (get_event (&event, 0))
    handle_event (&event);
}

/* Waits until the user or another program wants something, but not longer than some
 * milliseconds, if these are not negative. SDL can only wait if it has a window. */
static void
wait_for_something (Sint32 milliseconds)
{
  SDL_Event event;

  if (!_giza_server_has_windows (server))
    _giza_server_wait (server, SDL_GetTicks () < short_pauses_end ? SHORT_PAUSE : PAUSE);
  else if (get_event (&event, milliseconds))
    handle_event (&event);
  else if (milliseconds < 0)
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
 * no focus for its windows unless the user gives it or a program waits for the cursor */
static void
set_hints (void)
{
  SDL_SetHint (SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
  SDL_SetHint (SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "1");
  /* a click in a window without the focus counts too, as with X11 */
  SDL_SetHint (SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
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
  const char *driver = SDL_GetHint (SDL_HINT_VIDEO_DRIVER);

  set_hints ();
  /* a window comes to the front without the keyboard only if macOS knows this before SDL */
  if (!driver || strcmp (driver, "cocoa") == 0)
    _giza_macos_set_policy ();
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
  if (strcmp (driver, "cocoa") == 0)
    _giza_macos_start ();
  /* SDL would try OpenGL first. That fails with many X servers on another machine, and an error of
   * X that comes from it ends this program. The variable of the same name is stronger than this. */
  if (strcmp (driver, "x11") == 0)
    SDL_SetHint (SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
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
      SDL_AddEventWatch (serve_while_dragged, NULL);
      while (_giza_server_is_running (server))
        {
          const int is_busy = _giza_server_work (server, 0);
          const Sint32 lift = lift_left_window (), pause = _giza_server_pause (server);

          _giza_macos_stay_awake (_giza_server_is_used (server));
          if (!is_busy)
            wait_for_something (lift < 0 || (pause >= 0 && pause < lift) ? pause : lift);
          handle_events ();
        }
      SDL_RemoveEventWatch (serve_while_dragged, NULL);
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

/* Whether an argument asks how to use the program */
static int
is_help (const char *argument)
{
  return strcmp (argument, "-h") == 0 || strcmp (argument, "--help") == 0;
}

/* Whether one of the arguments after a command does so, whatever is wrong with the others. A value of
 * an option of "make" does not. After "ssh" the arguments are those of ssh. */
static int
asks_for_help (const char *command, int n, char **arguments)
{
  static const char *const with_value[] = {
    "--size", "--width", "--height", "--position", "--title", "--background", "--foreground"
  };
  const int is_make = strcmp (command, "make") == 0;
  size_t option;
  int i;

  if (!is_make && strcmp (command, "destroy") != 0 && strcmp (command, "list") != 0
      && strcmp (command, "stop") != 0)
    return 0;
  for (i = 0; i < n; i++)
    {
      if (is_help (arguments[i]))
        return 1;
      /* the first argument of "make" is a name */
      for (option = 0; is_make && i > 0 && option < sizeof (with_value) / sizeof (with_value[0]);
           option++)
        if (strcmp (arguments[i], with_value[option]) == 0)
          {
            i++;
            break;
          }
    }
  return 0;
}

/* Writes how to use the program, and returns a status */
static int
write_usage (FILE *file, int status)
{
  fprintf (file,
           "Usage: " PROGRAM " make NAME [--size WIDTHxHEIGHT] [--width N] [--height N]\n"
           "                   [--position X,Y] [--title TITLE] [--background COLOR]\n"
           "                   [--foreground COLOR] [--iconic]\n"
           "       " PROGRAM " destroy NAME\n"
           "       " PROGRAM " list\n"
           "       " PROGRAM " stop\n"
           "       " PROGRAM " ssh [OPTION-OF-SSH]... HOST [COMMAND]\n"
           "       " PROGRAM " help\n"
           "\n"
           "Sizes and positions are in pixels. A color is a name, #RRGGBB or rgb:RR/GG/BB.\n"
           "What is not given for a new window is taken from the file ~/.Xdefaults, if it has\n"
           "a line for it such as giza*background: blue or giza*NAME*geometry: 600x450\n"
           "\n"
           "The list has the name of a window on each line, and after a tab the word closed\n"
           "if the user has closed it.\n"
           "\n"
           "The one with ssh logs in to another machine, or runs a command there, and\n"
           "programs that use giza there draw in windows on this one.\n"
           "Programs on the other machine can draw in your windows and read your clicks and\n"
           "the keys that you type in them. Use it only with machines that you trust.\n");
  return status;
}

/* Says what is wrong, and how to use the program. Returns the status for that. */
static int
show_usage (const char *format, ...)
{
  va_list arguments;

  fprintf (stderr, PROGRAM ": ");
  va_start (arguments, format);
  vfprintf (stderr, format, arguments);
  va_end (arguments);
  fprintf (stderr, "\n");
  return write_usage (stderr, 2);
}

/* The color that a variable of the environment names, if there is one */
static void
read_colour_of (const char *variable, double colour[3])
{
  const char *name = _giza_environment (variable);

  if (name && _giza_read_window_colour (name, colour) != 0)
    fprintf (stderr, PROGRAM ": No color has the name \"%s\" of %s\n", name, variable);
}

/* Two whole numbers with something between them, and nothing else */
static int
read_pair (const char *text, char between, int *first, int *second)
{
  char found, more;

  return sscanf (text, "%d%c%d%c", first, &found, second, &more) != 3 || found != between;
}

/* The width or the height of a page, and nothing else */
static int
read_side (const char *text, int *side)
{
  char more;

  return sscanf (text, "%d%c", side, &more) != 1 || !_giza_is_screen_size (*side, 1);
}

/* Reads what a new window is to be. Returns nonzero, after a message, if that is wrong. */
static int
read_options (int n, char **arguments, giza_screen_make_t *make)
{
  giza_screen_request_t *window = &make->window;
  int width = 0, height = 0, i;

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
          window->chosen |= GIZA_CHOSEN_WIDTH | GIZA_CHOSEN_HEIGHT;
        }
      else if (strcmp (option, "--width") == 0 || strcmp (option, "--height") == 0)
        {
          if (read_side (value, option[2] == 'w' ? &width : &height) != 0)
            return show_usage ("The value of %s cannot be %s", option, value);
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
          if (_giza_read_window_colour (value, option[2] == 'b' ? window->background
                                        : window->foreground) != 0)
            return show_usage ("No color has the name \"%s\"", value);
          window->chosen |= option[2] == 'b' ? GIZA_CHOSEN_BACKGROUND : GIZA_CHOSEN_FOREGROUND;
        }
      else
        return show_usage ("There is no option %s", option);
    }

  /* these are stronger than --size, wherever they are */
  if (width > 0)
    {
      window->width = width;
      window->chosen |= GIZA_CHOSEN_WIDTH;
    }
  if (height > 0)
    {
      window->height = height;
      window->chosen |= GIZA_CHOSEN_HEIGHT;
    }
  if (!_giza_is_screen_size (window->width, window->height))
    return show_usage ("A window cannot have a page of %d by %d pixels", window->width,
                       window->height);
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

/* Writes what the window program says about the defaults of a window that it has made. These are on
 * the machine with the window, and the error output of that program is seen by nobody. Returns the
 * status of the command. */
static int
write_lines (giza_message_t *answer)
{
  giza_reader_t reader = _giza_message_contents (answer);
  char *lines = malloc (answer->length + 1);
  int is_read = 0;

  if (lines)
    {
      _giza_read_text (&reader, lines, answer->length + 1);
      is_read = !reader.error;
    }
  if (is_read)
    fputs (lines, stderr);
  else
    fprintf (stderr, PROGRAM ": The window program sent something that cannot be read\n");
  free (lines);
  _giza_message_free (answer);
  return !is_read;
}

static int
make_window (const char *name, int n, char **arguments)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_screen_make_t make;
  giza_message_t answer;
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
  status = ask (name, GIZA_SCREEN_MAY_START, GIZA_MESSAGE_MAKE, &contents, GIZA_MESSAGE_MADE,
                &answer);
  free (contents.data);
  return status == 0 ? write_lines (&answer) : status;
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

/* Writes the names of the windows, and which of them the user has closed. A name has no tab. Those
 * without one belong to programs that are running. */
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
        printf ("%s%s\n", name.name, name.is_closed ? "\tclosed" : "");
    }
  _giza_message_free (&answer);
  return 0;
}

/* Logs in to another machine, or runs a command there */
static int
run_ssh (int n, char **arguments)
{
  const int status = _giza_window_ssh (n, arguments);

  if (status == GIZA_SSH_HELP)
    return write_usage (stdout, 0);
  return status == GIZA_SSH_NO_HOST ? show_usage ("ssh needs the name of a machine") : status;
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
  if (argc < 2)
    return write_usage (stderr, 2);
  if (is_help (command) || strcmp (command, "help") == 0
      || asks_for_help (command, argc - 2, argv + 2))
    return write_usage (stdout, 0);
  if (strcmp (command, "make") == 0 && argc > 2)
    return make_window (argv[2], argc - 3, argv + 3);
  if (strcmp (command, "destroy") == 0 && argc == 3)
    return destroy (argv[2]);
  if (strcmp (command, "list") == 0 && argc == 2)
    return list_windows ();
  if (strcmp (command, "stop") == 0 && argc == 2)
    return stop ();
  if (strcmp (command, "ssh") == 0)
    return run_ssh (argc - 2, argv + 2);
  return show_usage ("This is not one of its commands");
}
