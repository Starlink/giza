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
 * The devices that draw in windows of the window program: /GWM, /XSERVE, and /XWINDOW where
 * that is not Giza's own X window.
 *
 * Such a device has one of PGPLOT's pages, in units of a pixel, in both styles of pages. What
 * is drawn on it is a list of steps, as for a PDF file, and its surface only measures text.
 * The window program has the picture. It gets the steps from time to time, after which the
 * list is empty again, and keeps them, so that another program can add to them.
 */

#include "giza-private.h"
#include "giza-driver-screen-private.h"

#ifdef _GIZA_HAS_SCREEN

#include "giza-band-private.h"
#include "giza-colour-private.h"
#include "giza-drawing-private.h"
#include "giza-drivers-private.h"
#include "giza-io-private.h"
#include "giza-output-file-private.h"
#include "giza-screen-connect-private.h"
#include "giza-transforms-private.h"
#include <giza.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The pages of new windows, in pixels: those of gwmdriv.c and xwdriv.c */
#define GWM_WIDTH 780
#define GWM_HEIGHT 512
#define X_WIDTH 867
#define X_HEIGHT 669

/* The most anchor points of a band, which are the last ones. A message has no room for many
 * more. */
#define MAX_ANCHORS 4000

/* The pixels of an image that count as one more mark in a part of the steps */
#define PIXELS_PER_MARK 4096

/*************************************************************
 *
 *  Errors
 *
 *************************************************************/

/* Reports that something is missing in the window, and keeps the reason for PGQINF. The same
 * one is reported once, as nothing can be drawn any more after the connection is lost. */
static void
_giza_report_failure (const char *reason)
{
  giza_screen_device_t *screen = Dev[id].screen;

  if (screen->failure && strcmp (screen->failure, reason) == 0)
    return;
  free (screen->failure);
  screen->failure = strdup (reason);
  _giza_error ("giza_flush_device", "Error drawing in window \"%s\": %s", screen->window,
               reason);
  _giza_set_write_error (screen->window, reason);
}

/*************************************************************
 *
 *  Sending steps
 *
 *************************************************************/

/* The number of marks that a step counts as in a part */
static int
_giza_weigh_step (const giza_step_t *step)
{
  int n = _giza_count_marks (step);

  if (step->image)
    n += cairo_image_surface_get_width (step->image->pixels)
      * cairo_image_surface_get_height (step->image->pixels) / PIXELS_PER_MARK;
  return n;
}

/* The place that a message can have which is nearest to one on the page or outside of it */
static double
_giza_limit_place (double place)
{
  const double most = floor (8388608. / GIZA_RECORDED_PER_UNIT);

  return isnan (place) ? 0. : _giza_set_in_range (place, -most, most);
}

/* Moves the points of a path that are too far away for a message to the furthest place that it
 * can have. They have been moved before: cairo has none beyond 2^23 units. */
static void
_giza_limit_path (giza_step_path_t *path)
{
  int i, j;

  for (i = 0; path && i < path->cairo.num_data; i += path->cairo.data[i].header.length)
    for (j = 1; j < path->cairo.data[i].header.length; j++)
      {
        cairo_path_data_t *data = &path->cairo.data[i + j];

        data->point.x = _giza_limit_place (data->point.x);
        data->point.y = _giza_limit_place (data->point.y);
      }
}

/* Whether some text starts so far away that none of it can be on the page */
static int
_giza_is_far_text (const giza_step_t *step)
{
  int i;

  for (i = 0; i < step->npieces; i++)
    if (!_giza_is_sound_place (step->pieces[i].x) || !_giza_is_sound_place (step->pieces[i].y))
      return 1;
  return 0;
}

/* Makes the steps such that a message can have those that are far outside of the page */
static void
_giza_limit_steps (giza_drawing_t *drawing)
{
  int i, n = 0;

  for (i = 0; i < drawing->nsteps; i++)
    {
      _giza_limit_path (drawing->steps[i].path);
      _giza_limit_path (drawing->steps[i].outline);
      if (_giza_is_far_text (&drawing->steps[i]))
        _giza_clear_step (&drawing->steps[i]);
      else
        drawing->steps[n++] = drawing->steps[i];
    }
  drawing->nsteps = n;
}

/* Sends some of the steps. If it could take too much to draw them, each half is sent by
 * itself, so that only a step for which that is so is missing. */
static void
_giza_send_part (const giza_drawing_t *drawing, int first, int n)
{
  giza_drawing_t part = *drawing;
  int status;

  part.steps += first;
  part.nsteps = n;
  status = _giza_screen_send (Dev[id].screen->connection, &part, Dev[id].page.width,
                              Dev[id].page.height);
  if (status == GIZA_SCREEN_TOO_MUCH && n > 1)
    {
      _giza_send_part (drawing, first, n / 2);
      _giza_send_part (drawing, first + n / 2, n - n / 2);
    }
  else if (status != 0)
    _giza_report_failure (_giza_screen_error ());
}

/* Leaves nothing of the steps of the current drawing */
static void
_giza_forget_steps (void)
{
  giza_drawing_t *drawing = Dev[id].drawing;
  int i;

  for (i = 0; i < drawing->nsteps; i++)
    _giza_clear_step (&drawing->steps[i]);
  drawing->nsteps = 0;
  drawing->status = CAIRO_STATUS_SUCCESS;
}

/* Sends the steps of the current drawing, which has none then */
static void
_giza_send_drawing (void)
{
  giza_drawing_t *drawing = Dev[id].drawing;
  int first = 0, nmarks = 0, i;

  if (!drawing || drawing->status != CAIRO_STATUS_SUCCESS)
    _giza_report_failure (cairo_status_to_string (drawing ? drawing->status
                                                  : CAIRO_STATUS_NO_MEMORY));
  if (!drawing)
    return;

  _giza_limit_steps (drawing);
  for (i = 0; i < drawing->nsteps; i++)
    {
      const int weight = _giza_weigh_step (&drawing->steps[i]);

      if (i > first && nmarks + weight > MARKS_IN_PART)
        {
          _giza_send_part (drawing, first, i - first);
          first = i;
          nmarks = 0;
        }
      nmarks += weight;
    }
  if (drawing->nsteps > first)
    _giza_send_part (drawing, first, drawing->nsteps - first);
  _giza_forget_steps ();
}

/* Clears the window and gives it the current page. The paper is color 0. */
static void
_giza_begin_page (void)
{
  giza_screen_device_t *screen = Dev[id].screen;
  giza_page_t *page = &Dev[id].page;
  giza_drawing_t *drawing = Dev[id].drawing;

  if (_giza_screen_change_page (screen->connection, Dev[id].width, Dev[id].height) != 0)
    _giza_report_failure (_giza_screen_error ());
  screen->is_new_page = 0;
  memcpy (screen->paper, screen->background, sizeof (screen->paper));
  page->default_width = page->width;
  page->default_height = page->height;

  /* before what is on the page already */
  Dev[id].drawing = _giza_drawing_create (0);
  _giza_draw_new_background ();
  _giza_send_drawing ();
  _giza_drawing_destroy (Dev[id].drawing);
  Dev[id].drawing = drawing;
  memcpy (screen->paper, _giza_colours ()->index[GIZA_BACKGROUND_COLOUR],
          sizeof (screen->paper));
}

/**
 * Sends all steps that are new, as GRTERM does. After that the window has the whole plot, however
 * long the program waits before it goes on.
 *
 * The first thing that is drawn on a page clears the window, as GRBPIC does it. Until then the
 * window has what was there before, and what puts no ink on the page does not count.
 */
void
_giza_flush_device_screen (void)
{
  giza_page_t *page = &Dev[id].page;

  if (Dev[id].drawing && Dev[id].screen->is_new_page)
    {
      if (!_giza_page_is_drawn ())
        {
          _giza_forget_steps ();
          return;
        }
      _giza_begin_page ();
    }
  if (Dev[id].drawing && page->adds && !page->continued)
    page->continued = _giza_page_is_drawn ();
  _giza_send_drawing ();
}

/**
 * Does so before the device is closed. It does not wait for long if the program has left a wait
 * before, such as one in here.
 */
void
_giza_flush_last_page_screen (void)
{
  _giza_screen_end_wait (Dev[id].screen->connection);
  _giza_flush_device_screen ();
}

/*************************************************************
 *
 *  The cursor
 *
 *************************************************************/

/* Sends what is drawn, so that the user sees it. As in GRCURS a page on which nothing is drawn
 * begins now. */
static void
_giza_show_page (void)
{
  _giza_flush_device_screen ();
  if (Dev[id].screen->is_new_page)
    _giza_begin_page ();
}

/* Changes world coordinates to those of the page */
static void
_giza_find_on_page (double *x, double *y)
{
  cairo_user_to_device (Dev[id].context, x, y);
  *x = _giza_limit_place (*x);
  *y = _giza_limit_place (*y);
}

/**
 * Waits until the user has pressed a key or a button, and returns the character and the place in
 * world coordinates. If moveCurs is 1 the cursor starts at (x, y), and otherwise where it is.
 *
 * Returns 0, or 1 if the user has closed the window or there is none any more. Then the character
 * is 0.
 */
int
_giza_get_key_press_screen (int mode, int moveCurs, int nanc, const double *xanc,
                            const double *yanc, double *x, double *y, char *ch)
{
  const int old_trans = _giza_get_trans ();
  const int n = MIN (nanc, MAX_ANCHORS);
  double xanchor[MAX_ANCHORS], yanchor[MAX_ANCHORS];
  giza_cursor_request_t request;
  int i, failed;

  _giza_show_page ();

  memset (&request, 0, sizeof (request));
  _giza_describe_band (mode, &request.shape);
  _giza_set_trans (GIZA_TRANS_WORLD);
  for (i = 0; i < n; i++)
    {
      xanchor[i] = xanc[nanc - n + i];
      yanchor[i] = yanc[nanc - n + i];
      _giza_find_on_page (&xanchor[i], &yanchor[i]);
    }
  request.shape.nanchors = n;
  request.shape.x = xanchor;
  request.shape.y = yanchor;
  request.has_position = moveCurs != 0;
  if (request.has_position)
    {
      request.x = *x;
      request.y = *y;
      _giza_find_on_page (&request.x, &request.y);
    }

  failed = _giza_screen_cursor (Dev[id].screen->connection, &request, x, y, ch);
  if (!failed)
    cairo_device_to_user (Dev[id].context, x, y);
  else
    *ch = '\0';
  _giza_set_trans (old_trans);
  if (failed && failed != GIZA_SCREEN_CLOSED)
    _giza_report_failure (_giza_screen_error ());
  return failed != 0;
}

/**
 * Waits until fd can be read, or the user has pressed a button in the window or has closed it.
 * Returns what giza_wait_fd_or_click does.
 */
int
_giza_wait_fd_or_click_screen (int fd)
{
  char ch = '\0';
  int failed;

  _giza_flush_device_screen ();
  failed = _giza_screen_click (Dev[id].screen->connection, fd, &ch);
  if (failed == GIZA_SCREEN_CLOSED)
    return -1;
  if (failed)
    _giza_report_failure (_giza_screen_error ());
  return ch != '\0';
}

/*************************************************************
 *
 *  Windows
 *
 *************************************************************/

static int
_giza_is_gwm (const giza_device_kind_t *kind)
{
  return kind->window && strcmp (kind->name, "GWM") == 0;
}

/* Whether an open device of this program has a window with a name */
static int
_giza_has_window (const char *name)
{
  int i;

  for (i = 0; i < GIZA_MAX_DEVICES; i++)
    if (Dev[i].deviceOpen && Dev[i].screen && Dev[i].kind->window
        && strcmp (Dev[i].screen->window, name) == 0)
      return 1;
  return 0;
}

/* The number of the last /GWM device that is open, or 0 */
static int
_giza_last_gwm (void)
{
  int i, number = 0;

  for (i = 0; i < GIZA_MAX_DEVICES; i++)
    if (Dev[i].deviceOpen && Dev[i].screen)
      number = MAX (number, Dev[i].screen->number);
  return number;
}

/* Gives a device without a file name the one that a blank one stands for. As in the drivers of
 * PGPLOT, that is another one while a device of this program has it. Then PGQINF returns it,
 * and it always does for /GWM. */
static void
_giza_name_window (char *name, size_t size)
{
  const giza_device_kind_t *kind = Dev[id].kind;
  const int last_gwm = _giza_last_gwm ();
  int number = 2;

  if (Dev[id].named && !_giza_is_blank (Dev[id].prefix))
    {
      snprintf (name, size, "%s", Dev[id].prefix);
      return;
    }

  Dev[id].prefix[0] = '\0';
  snprintf (name, size, "%s", kind->window ? kind->window : "");
  if (_giza_is_gwm (kind))
    {
      if (last_gwm > 0)
        snprintf (name, size, "x%dwindows", last_gwm + 1);
      snprintf (Dev[id].prefix, sizeof (Dev[id].prefix), "%s", name);
    }
  else if (kind->window && _giza_has_window (name))
    {
      do
        snprintf (name, size, "%d", number++);
      while (_giza_has_window (name));
      snprintf (Dev[id].prefix, sizeof (Dev[id].prefix), "%s", name);
    }
}

/* Whether a name of /XWINDOW is one that xwdriv.c would open on the display of this program. It
 * is "[window@][display]" or "[window]", where the window is a number. This device has a new
 * window for every number. */
static int
_giza_is_on_display (const char *name)
{
  const char *display = name, *own = _giza_environment ("DISPLAY");
  size_t length;
  char *end;

  (void) strtol (name, &end, 10);
  if (*end == '@')
    display = end + 1;
  else if (*end == '\0')
    display = end;
  length = _giza_display_length (display);
  return _giza_is_blank (display)
    || (own && _giza_display_length (own) == length && strncmp (display, own, length) == 0);
}

/* The color that a variable of the environment names, or a gray */
static void
_giza_find_first_colour (const char *variable, double gray, double colour[3])
{
  const char *name = _giza_environment (variable);
  float rgb[3];
  int i;

  if (!name || _giza_look_up_colour (name, rgb) != 0)
    for (i = 0; i < 3; i++)
      rgb[i] = (float) gray;
  for (i = 0; i < 3; i++)
    colour[i] = rgb[i];
}

/* Opens the window of the current device, for which some of what a new one has was chosen. Returns
 * nonzero, after a message, if that fails. */
static int
_giza_open_window (unsigned int chosen, giza_screen_page_t *found)
{
  giza_screen_device_t *screen = Dev[id].screen;
  const giza_page_t *page = &Dev[id].page;
  giza_screen_request_t request;

  memset (&request, 0, sizeof (request));
  _giza_name_window (request.name, sizeof (request.name));
  snprintf (screen->window, sizeof (screen->window), "%s",
            request.name[0] ? request.name : "/XWINDOW");
  request.width = _giza_nint (page->width * page->units_per_inch);
  request.height = _giza_nint (page->height * page->units_per_inch);
  request.units_per_inch = page->units_per_inch;
  request.chosen = chosen;
  /* a window is cleared when a page begins, and not when it is opened */
  request.append = 1;

  if (!Dev[id].kind->window)
    {
      if (!_giza_is_on_display (request.name))
        {
          _giza_error ("giza_open_device", "Cannot open window \"%s\": It can only be on the "
                       "display of this program", request.name);
          return 1;
        }
      memcpy (request.title, request.name, sizeof (request.title));
      request.name[0] = '\0';
      request.is_private = 1;
    }
  if (!_giza_is_screen_size (request.width, request.height))
    {
      _giza_error ("giza_open_device", "Cannot open window \"%s\": It cannot have a page of %d "
                   "by %d pixels", screen->window, request.width, request.height);
      return 1;
    }
  _giza_find_first_colour ("PGPLOT_BACKGROUND", 0., request.background);
  _giza_find_first_colour ("PGPLOT_FOREGROUND", 1., request.foreground);

  screen->connection = _giza_screen_open (&request, found);
  if (!screen->connection)
    _giza_error ("giza_open_device", "Cannot open window \"%s\": %s", screen->window,
                 _giza_screen_error ());
  return screen->connection == NULL;
}

/**
 * Opens a window, which is a new one with a page of the given or the usual size, or is there
 * with a page and colors of its own. The user's file can have another usual size, and colors, for
 * a new one. What is in a window stays until something is drawn or giza_change_page is called, and
 * with /APPEND until that is called again.
 *
 * Returns 0, or -1 after a message.
 */
int
_giza_open_device_screen (double width, double height, int units)
{
  giza_page_t *page = &Dev[id].page;
  giza_screen_page_t found;
  unsigned int chosen = GIZA_CHOSEN_WIDTH | GIZA_CHOSEN_HEIGHT;
  giza_screen_device_t *screen = calloc (1, sizeof (*screen));

  Dev[id].screen = screen;
  if (!screen)
    {
      _giza_error ("giza_open_device", "Could not allocate memory for a window");
      return -1;
    }
  if (_giza_is_gwm (Dev[id].kind))
    screen->number = _giza_last_gwm () + 1;

  if (!(width > 0. && height > 0. && units > 0))
    {
      width = _giza_is_gwm (Dev[id].kind) ? GWM_WIDTH : X_WIDTH;
      height = _giza_is_gwm (Dev[id].kind) ? GWM_HEIGHT : X_HEIGHT;
      units = GIZA_UNITS_PIXELS;
      chosen = 0;
    }
  _giza_page_init (page, Dev[id].kind, width, height, units);
  if (_giza_open_window (chosen, &found) != 0)
    return -1;

  page->units_per_inch = found.units_per_inch;
  page->width = page->default_width = found.width / found.units_per_inch;
  page->height = page->default_height = found.height / found.units_per_inch;
  page->adds = Dev[id].append;
  screen->is_new_page = !page->adds;
  page->continued = page->adds && found.has_plot;
  memcpy (screen->background, found.background, sizeof (screen->background));
  memcpy (screen->foreground, found.foreground, sizeof (screen->foreground));
  memcpy (screen->paper, found.background, sizeof (screen->paper));

  if (_giza_begin_paged_device () != 0)
    return -1;
  Dev[id].isInteractive = 1;
  return 0;
}

/**
 * Ends the page, on which nothing more can be drawn, and starts one of the device's current
 * size with a new cairo context. The window gets that when something is drawn on it.
 */
void
_giza_end_page_screen (void)
{
  _giza_flush_device_screen ();
  _giza_new_drawing ();
  Dev[id].screen->is_new_page = 1;
}

/**
 * Clears the window, and its page gets the device's current size
 */
void
_giza_change_page_screen (void)
{
  _giza_end_page_screen ();
  /* what is there from other programs is gone */
  Dev[id].page.adds = Dev[id].page.continued = 0;
  _giza_begin_page ();
}

/**
 * How many pixels of the screen the current page covers, or will cover if the window does not have
 * it yet, and the size in inches of a page that would fill the window. What is drawn is not sent
 * for this, and no page begins.
 *
 * Returns nonzero if the user has closed the window or it cannot be asked. That is not reported: if
 * the connection is lost, the next thing that is drawn is an error.
 */
int
_giza_measure_screen (int *width, int *height, double *window_width, double *window_height)
{
  giza_screen_size_t size;

  if (_giza_screen_measure (Dev[id].screen->connection, Dev[id].width, Dev[id].height, &size) != 0)
    return 1;
  *width = size.width;
  *height = size.height;
  *window_width = size.window_width / Dev[id].page.units_per_inch;
  *window_height = size.window_height / Dev[id].page.units_per_inch;
  return 0;
}

/**
 * Waits until all is painted that was sent, which comes before the device is closed
 */
void
_giza_finish_device_screen (void)
{
  struct giza_screen *connection = Dev[id].screen->connection;

  if (connection && _giza_screen_finish (connection) != 0)
    _giza_report_failure (_giza_screen_error ());
}

/**
 * Closes the connection. A window that does not stay goes.
 */
void
_giza_close_device_screen (void)
{
  giza_screen_device_t *screen = Dev[id].screen;

  /* a jump out of this leaves nothing that could be used or freed again */
  Dev[id].screen = NULL;
  if (screen)
    {
      _giza_screen_free (screen->connection);
      free (screen->failure);
    }
  free (screen);
  if (Dev[id].surface)
    _giza_free_drawing ();
}

#endif
