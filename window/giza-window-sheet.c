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
 * The page of a window, as a list of steps, and the picture that these are painted on.
 *
 * The picture has the size of the window in pixels. The page is scaled to fit in it and is in
 * its middle. What is beside it has the color of the background, whatever is drawn. New steps
 * are painted over what is there, which gives the same picture as painting all of them again.
 */

#include "giza-private.h"
#include "giza-window-sheet.h"
#include <math.h>
#include <stdlib.h>

struct giza_sheet
{
  int width, height;             /* of the page, in its units */
  double units_per_inch;
  double background[3];
  giza_drawing_t *drawing;       /* what is on the page */
  cairo_surface_t *picture;
  double scale;                  /* pixels to a unit */
  double left, top;              /* where the page is on the picture: whole pixels */
};

/* The part of a pixel at the edge of the page that rounding can add to it */
#define ROUNDING 1.e-6

static cairo_surface_t *
_giza_new_picture (int width, int height)
{
  cairo_surface_t *picture = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, width, height);

  if (cairo_surface_status (picture) == CAIRO_STATUS_SUCCESS)
    return picture;
  cairo_surface_destroy (picture);
  return NULL;
}

/* Finds the place of the page on the picture */
static void
_giza_place_page (giza_sheet_t *sheet)
{
  const double width = cairo_image_surface_get_width (sheet->picture);
  const double height = cairo_image_surface_get_height (sheet->picture);

  sheet->scale = MIN (width / sheet->width, height / sheet->height);
  sheet->left = floor ((width - sheet->scale * sheet->width) / 2. + ROUNDING);
  sheet->top = floor ((height - sheet->scale * sheet->height) / 2. + ROUNDING);
}

static void
_giza_paint_background (const giza_sheet_t *sheet)
{
  cairo_t *context = cairo_create (sheet->picture);

  cairo_set_source_rgb (context, sheet->background[0], sheet->background[1],
                        sheet->background[2]);
  cairo_paint (context);
  cairo_destroy (context);
}

/**
 * Creates a context that draws in the units of the page on a picture with the size of the sheet's
 */
cairo_t *
_giza_sheet_context (const giza_sheet_t *sheet, cairo_surface_t *picture)
{
  cairo_t *context = cairo_create (picture);

  cairo_translate (context, sheet->left, sheet->top);
  cairo_rectangle (context, 0., 0., ceil (sheet->scale * sheet->width - ROUNDING),
                   ceil (sheet->scale * sheet->height - ROUNDING));
  cairo_clip (context);
  cairo_scale (context, sheet->scale, sheet->scale);
  return context;
}

/* Paints steps over what is there, on the pixels that the page is on. Returns nonzero if any
 * is missing, for lack of memory. */
static int
_giza_paint_steps (const giza_sheet_t *sheet, const giza_drawing_t *steps)
{
  cairo_t *context = _giza_sheet_context (sheet, sheet->picture);
  cairo_font_options_t *options = cairo_font_options_create ();
  cairo_status_t status;

  /* A program measures each font without hinting before it draws with it, and cairo keeps that for
   * the font. Here it is set, so that text has the pixels that it has in a PNG file. */
  cairo_font_options_set_hint_style (options, CAIRO_HINT_STYLE_NONE);
  cairo_set_font_options (context, options);
  cairo_font_options_destroy (options);
  _giza_drawing_paint (steps, context);
  status = cairo_status (context);
  cairo_destroy (context);
  return status != CAIRO_STATUS_SUCCESS;
}

/**
 * An empty page of a size in its own units, or NULL if there is no memory
 */
giza_sheet_t *
_giza_sheet_create (int width, int height, double units_per_inch, const double background[3])
{
  giza_sheet_t *sheet = calloc (1, sizeof (*sheet));
  int i;

  if (!sheet)
    return NULL;

  sheet->width = width;
  sheet->height = height;
  sheet->units_per_inch = units_per_inch;
  for (i = 0; i < 3; i++)
    sheet->background[i] = background[i];
  sheet->drawing = _giza_drawing_create (0);
  sheet->picture = _giza_new_picture (width, height);
  if (!sheet->drawing || !sheet->picture)
    {
      _giza_sheet_destroy (sheet);
      return NULL;
    }
  _giza_place_page (sheet);
  _giza_paint_background (sheet);
  return sheet;
}

/**
 * Frees a sheet, which can be NULL
 */
void
_giza_sheet_destroy (giza_sheet_t *sheet)
{
  if (!sheet)
    return;

  _giza_drawing_destroy (sheet->drawing);
  if (sheet->picture)
    cairo_surface_destroy (sheet->picture);
  free (sheet);
}

/**
 * Adds steps to the page and paints them. The list is freed. Returns nonzero if any of them is
 * missing, for lack of memory.
 */
int
_giza_sheet_add (giza_sheet_t *sheet, giza_drawing_t *steps)
{
  giza_drawing_t *drawing = sheet->drawing;
  giza_drawing_t added;
  const int first = drawing->nsteps;
  int i, is_erased = 0, failed = 0;

  for (i = 0; i < steps->nsteps; i++)
    {
      is_erased |= steps->steps[i].kind == GIZA_STEP_CLEAR;
      failed |= !_giza_drawing_add (drawing, steps->steps[i]);
    }
  steps->nsteps = 0;             /* the other list has them now */
  _giza_drawing_destroy (steps);

  added = *drawing;
  added.steps += first;
  added.nsteps -= first;
  failed |= added.nsteps > 0 && _giza_paint_steps (sheet, &added);
  /* this looks at all steps, of which there can be very many */
  if (is_erased)
    _giza_drop_erased (drawing);
  return failed;
}

/**
 * Removes all steps, and gives the page a size in its units. The picture stays as large as it
 * is.
 */
void
_giza_sheet_clear (giza_sheet_t *sheet, int width, int height)
{
  int i;

  for (i = 0; i < sheet->drawing->nsteps; i++)
    _giza_clear_step (&sheet->drawing->steps[i]);
  sheet->drawing->nsteps = 0;
  sheet->width = width;
  sheet->height = height;
  _giza_place_page (sheet);
  _giza_paint_background (sheet);
}

/**
 * Whether there are steps on the page, apart from those that give it a color
 */
int
_giza_sheet_has_plot (const giza_sheet_t *sheet)
{
  int i;

  for (i = 0; i < sheet->drawing->nsteps; i++)
    if (sheet->drawing->steps[i].kind != GIZA_STEP_CLEAR)
      return 1;
  return 0;
}

/**
 * Gives the picture a size in pixels, and paints it again unless it has that. Without memory
 * the picture stays as it is, and the result is nonzero.
 */
int
_giza_sheet_resize (giza_sheet_t *sheet, int width, int height)
{
  cairo_surface_t *picture;

  if (width == cairo_image_surface_get_width (sheet->picture)
      && height == cairo_image_surface_get_height (sheet->picture))
    return 0;

  picture = _giza_new_picture (width, height);
  if (!picture)
    return 1;
  cairo_surface_destroy (sheet->picture);
  sheet->picture = picture;
  _giza_place_page (sheet);
  _giza_paint_background (sheet);
  return _giza_paint_steps (sheet, sheet->drawing);
}

/**
 * The picture, which stays the sheet's
 */
cairo_surface_t *
_giza_sheet_picture (const giza_sheet_t *sheet)
{
  return sheet->picture;
}

/**
 * Changes a place on the picture, in pixels, to the same on the page, in its units
 */
void
_giza_sheet_to_page (const giza_sheet_t *sheet, double *x, double *y)
{
  *x = (*x - sheet->left) / sheet->scale;
  *y = (*y - sheet->top) / sheet->scale;
}

/**
 * Changes a place on the page to the same on the picture
 */
void
_giza_sheet_to_picture (const giza_sheet_t *sheet, double *x, double *y)
{
  *x = *x * sheet->scale + sheet->left;
  *y = *y * sheet->scale + sheet->top;
}
