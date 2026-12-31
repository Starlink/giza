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
 *
 * So a window that is used for a long time would need more and more memory. The steps that are
 * under later ones are forgotten, and if the others take too much the older ones become an image
 * of the page at the present size.
 */

#include "giza-private.h"
#include "giza-shared.h"
#include "giza-window-sheet.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct giza_sheet
{
  int width, height;             /* of the page, in its units */
  double units_per_inch;
  double background[3];
  giza_drawing_t *drawing;       /* what is on the page */
  cairo_surface_t *picture;
  double scale;                  /* pixels to a unit */
  double left, top;              /* where the page is on the picture: whole pixels */
  size_t bytes;                  /* that the steps take */
  size_t most_bytes;             /* that they can take */
  int has_new_cover;             /* since the last look for steps that are under others there is
                                    one that they can be under */
  int next_steps;                /* there is another look when there are more steps than this, */
  size_t next_bytes;             /* or when they take more memory */
};

/* So many steps, or bytes, are not worth a look at which of them can be seen. Otherwise there
 * is one when there is twice as much as after the last one. */
#define FEW_STEPS 100
#define FEW_BYTES ((size_t) 16 << 20)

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

/* The pixels for a unit of a page that is as large as it can be on a picture */
static double
_giza_find_scale (int width, int height, int picture_width, int picture_height)
{
  return MIN ((double) picture_width / width, (double) picture_height / height);
}

/* The pixels on which a side of a page is, the last of which it can cover in part */
static double
_giza_cover_side (double scale, int side)
{
  return ceil (scale * side - ROUNDING);
}

void
_giza_cover_picture (int width, int height, int picture_width, int picture_height,
                     int *covered_width, int *covered_height)
{
  const double scale = _giza_find_scale (width, height, picture_width, picture_height);

  *covered_width = (int) _giza_cover_side (scale, width);
  *covered_height = (int) _giza_cover_side (scale, height);
}

/* Finds the place of the page on the picture */
static void
_giza_place_page (giza_sheet_t *sheet)
{
  const int width = cairo_image_surface_get_width (sheet->picture);
  const int height = cairo_image_surface_get_height (sheet->picture);

  sheet->scale = _giza_find_scale (sheet->width, sheet->height, width, height);
  sheet->left = floor ((width - sheet->scale * sheet->width) / 2. + ROUNDING);
  sheet->top = floor ((height - sheet->scale * sheet->height) / 2. + ROUNDING);
}

static void
_giza_paint_background (const giza_sheet_t *sheet, cairo_surface_t *picture)
{
  cairo_t *context = cairo_create (picture);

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
  cairo_rectangle (context, 0., 0., _giza_cover_side (sheet->scale, sheet->width),
                   _giza_cover_side (sheet->scale, sheet->height));
  cairo_clip (context);
  cairo_scale (context, sheet->scale, sheet->scale);
  return context;
}

/* Paints steps over what is on a picture, on the pixels that the page is on. Returns nonzero if
 * any is missing, for lack of memory. */
static int
_giza_paint_steps (const giza_sheet_t *sheet, const giza_drawing_t *steps,
                   cairo_surface_t *picture)
{
  cairo_t *context = _giza_sheet_context (sheet, picture);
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

/*************************************************************
 *
 *  The memory of the steps
 *
 *************************************************************/

/* Counts the memory again when some steps are gone, after that for their places is given back */
static void
_giza_count_rest (giza_sheet_t *sheet)
{
  _giza_drawing_trim (sheet->drawing);
  sheet->bytes = _giza_drawing_bytes (sheet->drawing);
}

/* All steps have been looked at, or there are none */
static void
_giza_forget_looks (giza_sheet_t *sheet)
{
  _giza_count_rest (sheet);
  sheet->has_new_cover = 0;
  sheet->next_steps = 2 * sheet->drawing->nsteps + FEW_STEPS;
  sheet->next_bytes = 2 * sheet->bytes + FEW_BYTES;
}

/* A step that paints a picture of the present size again. It has the picture then, which without
 * memory for the step is destroyed. Returns 0 in that case. */
static int
_giza_make_picture_step (const giza_sheet_t *sheet, cairo_surface_t *picture, giza_step_t *step)
{
  giza_step_pen_t *pen = calloc (1, sizeof (*pen));
  giza_step_image_t *image = calloc (1, sizeof (*image));
  const giza_box_t clip = {
    -sheet->width, -sheet->height, 2. * sheet->width, 2. * sheet->height
  };

  if (!pen || !image)
    {
      free (pen);
      free (image);
      cairo_surface_destroy (picture);
      return 0;
    }

  pen->references = 1;
  pen->colour_index = GIZA_FOREGROUND_COLOUR;
  pen->colour[3] = 1.;
  pen->op = CAIRO_OPERATOR_OVER;
  /* more than the page, whose last pixels can be there only in part. All of them are painted. */
  pen->clip = clip;
  cairo_matrix_init (&pen->matrix, 1. / sheet->scale, 0., 0., 1. / sheet->scale,
                     -sheet->left / sheet->scale, -sheet->top / sheet->scale);
  image->references = 1;
  image->pixels = picture;
  /* at the same size cairo copies the pixels, and at others this looks best */
  image->extend = CAIRO_EXTEND_PAD;
  image->filter = CAIRO_FILTER_GOOD;

  memset (step, 0, sizeof (*step));
  step->kind = GIZA_STEP_IMAGE;
  step->pen = pen;
  step->image = image;
  return 1;
}

/* Replaces the older half of the steps by an image of what they look like. Returns 0, and leaves
 * them, if there is no memory for it. */
static int
_giza_flatten_half (giza_sheet_t *sheet)
{
  giza_drawing_t *drawing = sheet->drawing, older = *drawing;
  cairo_surface_t *picture = _giza_new_picture (cairo_image_surface_get_width (sheet->picture),
                                                cairo_image_surface_get_height (sheet->picture));
  giza_step_t step;
  int i;

  if (!picture)
    return 0;
  /* one of two steps can be such an image already */
  older.nsteps = drawing->nsteps <= 2 ? drawing->nsteps : MAX (2, (drawing->nsteps + 1) / 2);
  _giza_paint_background (sheet, picture);
  if (_giza_paint_steps (sheet, &older, picture) != 0)
    {
      cairo_surface_destroy (picture);
      return 0;
    }
  if (!_giza_make_picture_step (sheet, picture, &step))
    return 0;

  for (i = 0; i < older.nsteps; i++)
    _giza_clear_step (&drawing->steps[i]);
  drawing->steps[0] = step;
  drawing->nsteps -= older.nsteps - 1;
  memmove (drawing->steps + 1, drawing->steps + older.nsteps,
           (size_t) (drawing->nsteps - 1) * sizeof (*drawing->steps));
  return 1;
}

/* Keeps the steps below the limit. Two pictures are the least, so that an image of the page and
 * some new steps have room there. */
static void
_giza_keep_limit (giza_sheet_t *sheet)
{
  const size_t picture = (size_t) cairo_image_surface_get_stride (sheet->picture)
    * (size_t) cairo_image_surface_get_height (sheet->picture);
  const size_t most = MAX (sheet->most_bytes, 2 * picture);
  int has_more = 1;

  if (sheet->bytes <= most)
    return;
  _giza_sheet_tidy (sheet);
  while (sheet->bytes > most && has_more)
    {
      /* a single step can be a large image, but what replaces it is the least there can be */
      has_more = sheet->drawing->nsteps > 1;
      has_more &= _giza_flatten_half (sheet);
      _giza_count_rest (sheet);
    }
}

void
_giza_sheet_limit (giza_sheet_t *sheet, size_t bytes)
{
  sheet->most_bytes = bytes;
  _giza_keep_limit (sheet);
}

/**
 * Forgets the steps that are under later ones. The picture stays as it is.
 */
void
_giza_sheet_tidy (giza_sheet_t *sheet)
{
  if (!sheet->has_new_cover)
    return;
  _giza_drawing_forget_covered (sheet->drawing);
  _giza_forget_looks (sheet);
}

const giza_drawing_t *
_giza_sheet_drawing (const giza_sheet_t *sheet)
{
  return sheet->drawing;
}

/*************************************************************
 *
 *  The sheet
 *
 *************************************************************/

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
  _giza_paint_background (sheet, sheet->picture);
  sheet->most_bytes = SIZE_MAX;
  _giza_forget_looks (sheet);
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
 * missing, for lack of memory. Older ones can become an image.
 */
int
_giza_sheet_add (giza_sheet_t *sheet, giza_drawing_t *steps)
{
  giza_drawing_t *drawing = sheet->drawing;
  giza_drawing_t added;
  const int first = drawing->nsteps, size = drawing->size;
  int i, is_erased = 0, failed = 0;

  for (i = 0; i < steps->nsteps; i++)
    {
      const giza_step_kind_t kind = steps->steps[i].kind;

      is_erased |= kind == GIZA_STEP_CLEAR;
      sheet->has_new_cover |= kind == GIZA_STEP_FILL || kind == GIZA_STEP_IMAGE;
      failed |= !_giza_drawing_add (drawing, steps->steps[i]);
    }
  steps->nsteps = 0;             /* the other list has them now */
  _giza_drawing_destroy (steps);

  added = *drawing;
  added.steps += first;
  added.nsteps -= first;
  added.size -= size;            /* the array has grown by this */
  sheet->bytes += _giza_drawing_bytes (&added);
  failed |= added.nsteps > 0 && _giza_paint_steps (sheet, &added, sheet->picture);
  /* these look at all steps, of which there can be very many */
  if (is_erased && _giza_drop_erased (drawing) > 0)
    _giza_count_rest (sheet);
  if (drawing->nsteps > sheet->next_steps || sheet->bytes > sheet->next_bytes)
    _giza_sheet_tidy (sheet);
  _giza_keep_limit (sheet);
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
  _giza_forget_looks (sheet);
  sheet->width = width;
  sheet->height = height;
  _giza_place_page (sheet);
  _giza_paint_background (sheet, sheet->picture);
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
  _giza_paint_background (sheet, sheet->picture);
  return _giza_paint_steps (sheet, sheet->drawing, sheet->picture);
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
