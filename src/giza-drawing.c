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
 * Every call that puts ink on a page, other than those for the pixels of a
 * window or a PNG file, and the list of steps that a page can be kept as.
 *
 * On most devices ink is drawn on the surface of the device by cairo. If the
 * device has a list, which a file with one of PGPLOT's pages has unless it is PNG,
 * nothing is drawn there. Each call adds a step to the list instead, and
 * _giza_drawing_replay draws the steps when the page is complete. A window of the
 * window program has a list too, and that program draws the steps. The context of
 * the device still has the path, the color, the line style, the font and the
 * clip, and text is measured with it.
 *
 * A step has all that is needed to draw it on any surface, also in another
 * program. It does not refer to the device, or to a font that cairo has loaded.
 */

#include "giza-private.h"
#include "giza-colour-private.h"
#include "giza-drawing-private.h"
#include "giza-output-file-private.h"
#include "giza-set-font-private.h"
#include "giza-stroke-private.h"
#include <giza.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/*************************************************************
 *
 *  What steps share
 *
 *************************************************************/

void
_giza_release_pen (giza_step_pen_t *pen)
{
  if (pen && --pen->references == 0)
    free (pen);
}

void
_giza_release_font (giza_step_font_t *font)
{
  if (!font || --font->references > 0)
    return;

  free (font->family);
  free (font);
}

void
_giza_release_path (giza_step_path_t *path)
{
  if (!path || --path->references > 0)
    return;

  free (path->cairo.data);
  free (path);
}

void
_giza_release_image (giza_step_image_t *image)
{
  if (!image || --image->references > 0)
    return;

  cairo_surface_destroy (image->pixels);
  free (image->indices);
  free (image);
}

/**
 * Frees what a step has
 */
void
_giza_clear_step (giza_step_t *step)
{
  _giza_release_pen (step->pen);
  _giza_release_path (step->path);
  _giza_release_path (step->outline);
  _giza_release_font (step->font);
  free (step->text);
  free (step->pieces);
  _giza_release_image (step->image);
}

static int
_giza_same_matrix (const cairo_matrix_t *a, const cairo_matrix_t *b)
{
  return a->xx == b->xx && a->yx == b->yx && a->xy == b->xy && a->yy == b->yy
    && a->x0 == b->x0 && a->y0 == b->y0;
}

static int
_giza_same_box (const giza_box_t *a, const giza_box_t *b)
{
  return a->x1 == b->x1 && a->y1 == b->y1 && a->x2 == b->x2 && a->y2 == b->y2;
}

/* Whether two pens are the same except for the place where the dashes start */
static int
_giza_same_pen_and_dashes (const giza_step_pen_t *a, const giza_step_pen_t *b)
{
  int i;

  for (i = 0; i < 4; i++)
    if (a->colour[i] != b->colour[i])
      return 0;
  if (a->ndashes != b->ndashes)
    return 0;
  for (i = 0; i < a->ndashes; i++)
    if (a->dashes[i] != b->dashes[i])
      return 0;

  return a->colour_index == b->colour_index && a->op == b->op
    && _giza_same_box (&a->clip, &b->clip) && _giza_same_matrix (&a->matrix, &b->matrix)
    && a->line_width == b->line_width && a->cap == b->cap && a->join == b->join
    && a->miter_limit == b->miter_limit;
}

static int
_giza_same_pen (const giza_step_pen_t *a, const giza_step_pen_t *b)
{
  return _giza_same_pen_and_dashes (a, b) && a->dash_offset == b->dash_offset;
}

static int
_giza_same_path (const cairo_path_t *a, const cairo_path_t *b)
{
  int i, j;

  if (a->num_data != b->num_data)
    return 0;

  for (i = 0; i < a->num_data; i += a->data[i].header.length)
    {
      if (a->data[i].header.type != b->data[i].header.type
          || a->data[i].header.length != b->data[i].header.length)
        return 0;
      for (j = 1; j < a->data[i].header.length; j++)
        if (a->data[i + j].point.x != b->data[i + j].point.x
            || a->data[i + j].point.y != b->data[i + j].point.y)
          return 0;
    }
  return 1;
}

/* The same for two paths that a step can have, or not */
static int
_giza_same_step_path (const giza_step_path_t *a, const giza_step_path_t *b)
{
  return a == b || (a && b && _giza_same_path (&a->cairo, &b->cairo));
}

static int
_giza_same_font (const giza_step_font_t *a, const giza_step_font_t *b)
{
  return a == b
    || (a && b && strcmp (a->family, b->family) == 0 && a->slant == b->slant
        && a->weight == b->weight && a->from_file == b->from_file
        && _giza_same_matrix (&a->matrix, &b->matrix));
}

static int
_giza_same_text (const giza_step_t *a, const giza_step_t *b)
{
  int i;

  if (a->npieces != b->npieces)
    return 0;
  for (i = 0; i < a->npieces; i++)
    if (a->pieces[i].x != b->pieces[i].x || a->pieces[i].y != b->pieces[i].y
        || a->pieces[i].length != b->pieces[i].length)
      return 0;
  return a->npieces == 0 || memcmp (a->text, b->text, _giza_text_size (a)) == 0;
}

static int
_giza_same_image (const giza_step_image_t *a, const giza_step_image_t *b)
{
  int width, height, row;

  if (a == b)
    return 1;
  if (!a || !b || a->extend != b->extend || a->filter != b->filter)
    return 0;

  width = cairo_image_surface_get_width (a->pixels);
  height = cairo_image_surface_get_height (a->pixels);
  if (width != cairo_image_surface_get_width (b->pixels)
      || height != cairo_image_surface_get_height (b->pixels))
    return 0;
  for (row = 0; row < height; row++)
    if (memcmp (cairo_image_surface_get_data (a->pixels)
                + row * cairo_image_surface_get_stride (a->pixels),
                cairo_image_surface_get_data (b->pixels)
                + row * cairo_image_surface_get_stride (b->pixels), 4 * (size_t) width) != 0)
      return 0;
  return 1;
}

/**
 * Whether two steps draw the same
 */
int
_giza_same_step (const giza_step_t *a, const giza_step_t *b)
{
  return a->kind == b->kind && a->rule == b->rule && _giza_same_pen (a->pen, b->pen)
    && _giza_same_step_path (a->path, b->path)
    && _giza_same_step_path (a->outline, b->outline)
    && _giza_same_font (a->font, b->font) && _giza_same_text (a, b)
    && _giza_same_image (a->image, b->image);
}

/**
 * Whether two steps fill the same area, in whatever colors
 */
int
_giza_same_area (const giza_step_t *a, const giza_step_t *b)
{
  return a->rule == b->rule && _giza_same_box (&a->pen->clip, &b->pen->clip)
    && _giza_same_step_path (a->path, b->path);
}

/**
 * Whether all the pixels of an image, which has CAIRO_FORMAT_ARGB32, are opaque
 */
int
_giza_image_is_opaque (cairo_surface_t *pixels)
{
  const int width = cairo_image_surface_get_width (pixels);
  const int height = cairo_image_surface_get_height (pixels);
  int x, y;

  for (y = 0; y < height; y++)
    {
      const uint32_t *row = (const uint32_t *) (const void *)
        (cairo_image_surface_get_data (pixels)
         + (ptrdiff_t) y * cairo_image_surface_get_stride (pixels));

      for (x = 0; x < width; x++)
        if (row[x] >> 24 != 255)
          return 0;
    }
  return 1;
}

/*************************************************************
 *
 *  Adding steps
 *
 *************************************************************/

/* Remember why a step is missing */
static void
_giza_fail (cairo_status_t status)
{
  if (Dev[id].drawing->status == CAIRO_STATUS_SUCCESS)
    Dev[id].drawing->status = status;
}

/* The pen of the current context, for which _giza_context_is_good has to be true */
static giza_step_pen_t
_giza_current_pen (void)
{
  cairo_t *context = Dev[id].context;
  giza_step_pen_t pen;

  memset (&pen, 0, sizeof (pen));
  pen.references = 1;
  pen.colour_index = Dev[id].ci;
  cairo_pattern_get_rgba (cairo_get_source (context), &pen.colour[0], &pen.colour[1],
                          &pen.colour[2], &pen.colour[3]);
  pen.op = cairo_get_operator (context);
  pen.clip = Dev[id].clip_box;
  cairo_get_matrix (context, &pen.matrix);
  pen.line_width = cairo_get_line_width (context);
  pen.cap = cairo_get_line_cap (context);
  pen.join = cairo_get_line_join (context);
  pen.miter_limit = cairo_get_miter_limit (context);
  pen.ndashes = cairo_get_dash_count (context);
  cairo_get_dash (context, pen.dashes, &pen.dash_offset);
  return pen;
}

/* The last step of the current list, or NULL if there is none */
static giza_step_t *
_giza_last_step (void)
{
  giza_drawing_t *drawing = Dev[id].drawing;

  return drawing->nsteps > 0 ? &drawing->steps[drawing->nsteps - 1] : NULL;
}

/* The places for steps in the first array of a list */
#define FEW_PLACES 64

/* Moves the steps of a list to an array with another number of places. Returns 0 if there is no
 * memory for it. This does not use realloc, which makes a large block longer where it is on macOS:
 * the memory of such a block is not used again after it is freed, so a program that fills and
 * empties a list many times would take more and more. */
static int
_giza_set_places (giza_drawing_t *drawing, int size)
{
  giza_step_t *steps = malloc ((size_t) size * sizeof (*steps));

  if (!steps)
    return 0;
  if (drawing->nsteps > 0)
    memcpy (steps, drawing->steps, (size_t) drawing->nsteps * sizeof (*steps));
  free (drawing->steps);
  drawing->steps = steps;
  drawing->size = size;
  return 1;
}

/**
 * Puts a step at the end of a drawing, which then has what the step has. Returns 0 if there
 * is no memory for it, and then what it has is freed.
 */
int
_giza_drawing_add (giza_drawing_t *drawing, giza_step_t step)
{
  if (drawing->nsteps == drawing->size
      && !_giza_set_places (drawing, drawing->size > 0 ? 2 * drawing->size : FEW_PLACES))
    {
      _giza_clear_step (&step);
      return 0;
    }
  drawing->steps[drawing->nsteps++] = step;
  return 1;
}

/**
 * Gives back most of the memory for places in the array of a list that has no steps there any more.
 * There are as many places left as after an array has grown.
 */
void
_giza_drawing_trim (giza_drawing_t *drawing)
{
  /* the longer array is still good if there is no memory for another */
  if (drawing->size > FEW_PLACES && drawing->nsteps <= drawing->size / 4)
    _giza_set_places (drawing, MAX (2 * drawing->nsteps, FEW_PLACES));
}

/* Puts a step at the end of the current list, which then owns what the step has.
 * It is drawn with the pen of the current context. */
static void
_giza_add_step (giza_step_t step)
{
  giza_drawing_t *drawing = Dev[id].drawing;
  const giza_step_t *last = _giza_last_step ();
  const giza_step_pen_t pen = _giza_current_pen ();

  if (last && _giza_same_pen (last->pen, &pen))
    {
      step.pen = last->pen;
      step.pen->references++;
    }
  else
    {
      step.pen = malloc (sizeof (*step.pen));
      if (step.pen)
        *step.pen = pen;
    }

  if (!step.pen)
    _giza_clear_step (&step);
  if (!step.pen || !_giza_drawing_add (drawing, step))
    _giza_fail (CAIRO_STATUS_NO_MEMORY);
}

/* Puts elements of a path at the end of another, for which there has to be memory */
static void
_giza_append_elements (giza_step_path_t *path, const cairo_path_data_t *data, int num_data)
{
  int i;

  memcpy (path->cairo.data + path->cairo.num_data, data, (size_t) num_data * sizeof (*data));
  for (i = 0; i < num_data; i += data[i].header.length)
    path->last = path->cairo.num_data + i;
  path->cairo.num_data += num_data;
}

/* A copy of a path of cairo, or NULL if there is no memory for it */
static giza_step_path_t *
_giza_new_path (const cairo_path_t *cairo)
{
  giza_step_path_t *path = calloc (1, sizeof (*path));
  cairo_path_data_t *data = malloc ((size_t) cairo->num_data * sizeof (*data));

  if (!path || !data)
    {
      _giza_fail (CAIRO_STATUS_NO_MEMORY);
      free (path);
      free (data);
      return NULL;
    }

  path->references = 1;
  path->cairo.status = CAIRO_STATUS_SUCCESS;
  path->cairo.data = data;
  path->size = cairo->num_data;
  _giza_append_elements (path, cairo->data, cairo->num_data);
  return path;
}

/* The path of the current context in the units of the device, or NULL if there is
 * nothing to draw. The caller destroys it. */
static cairo_path_t *
_giza_copy_current_path (void)
{
  cairo_t *context = Dev[id].context;
  cairo_path_t *cairo;
  cairo_matrix_t matrix;
  int i = 0;

  cairo_get_matrix (context, &matrix);
  cairo_identity_matrix (context);
  cairo = cairo_copy_path (context);
  cairo_set_matrix (context, &matrix);

  /* a path that only moves the pen draws nothing */
  while (i < cairo->num_data && cairo->data[i].header.type == CAIRO_PATH_MOVE_TO)
    i += cairo->data[i].header.length;
  if (i >= cairo->num_data)
    {
      if (cairo->status != CAIRO_STATUS_SUCCESS)
        _giza_fail (cairo->status);
      cairo_path_destroy (cairo);
      return NULL;
    }
  return cairo;
}

/* The same path for a step, which is that of the last step if they are the same */
static giza_step_path_t *
_giza_current_path (void)
{
  const giza_step_t *last = _giza_last_step ();
  cairo_path_t *cairo = _giza_copy_current_path ();
  giza_step_path_t *path;

  if (!cairo)
    return NULL;

  if (last && last->path && _giza_same_path (&last->path->cairo, cairo))
    {
      last->path->references++;
      path = last->path;
    }
  else
    path = _giza_new_path (cairo);

  cairo_path_destroy (cairo);
  return path;
}

/* Puts elements at the end of the path of a step, which gets a path of its own if it
 * shares one. Returns 0 if there is no memory for them. */
static int
_giza_extend_path (giza_step_t *step, const cairo_path_data_t *data, int num_data)
{
  giza_step_path_t *path = step->path;

  if (path->references > 1)
    {
      path = _giza_new_path (&path->cairo);
      if (!path)
        return 0;
      _giza_release_path (step->path);
      step->path = path;
    }

  if (path->cairo.num_data + num_data > path->size)
    {
      const int size = MAX (2 * path->size, path->cairo.num_data + num_data);
      cairo_path_data_t *longer = realloc (path->cairo.data, (size_t) size * sizeof (*longer));

      if (!longer)
        return 0;
      path->cairo.data = longer;
      path->size = size;
    }

  _giza_append_elements (path, data, num_data);
  return 1;
}

/* A line that has this many pieces does not get more. The time that a viewer needs for a
 * line can grow much faster than its length: with 200000 points in one line, Ghostscript
 * took 27 s for a dashed one and librsvg 60 s for a solid one, and 0.7 s and 1 s with
 * 1000 in each. With longer lines the files are less than 1% smaller. */
#define MAX_PIECES 1000

/* Whether a step is a line that looks the same if the current pen goes on from its end as
 * if that draws another line. This is so if the pen is the same, opaque, and has round
 * ends and corners. The dashes have to go on too. */
static int
_giza_can_go_on (const giza_step_t *step)
{
  const giza_drawing_t *drawing = Dev[id].drawing;
  const giza_step_pen_t pen = _giza_current_pen ();
  cairo_path_data_type_t end;

  if (step->kind != GIZA_STEP_LINE || step->outline)
    return 0;

  end = step->path->cairo.data[step->path->last].header.type;
  return (end == CAIRO_PATH_LINE_TO || end == CAIRO_PATH_CURVE_TO)
    && pen.colour[3] == 1. && pen.op == CAIRO_OPERATOR_OVER
    && pen.cap == CAIRO_LINE_CAP_ROUND && pen.join == CAIRO_LINE_JOIN_ROUND
    && _giza_same_pen_and_dashes (step->pen, &pen)
    && (pen.ndashes == 0 || (Dev[id].dash == drawing->dash
                             && Dev[id].dash_offset == drawing->dash_offset));
}

static int
_giza_same_point (const cairo_path_data_t *a, const cairo_path_data_t *b)
{
  return a->point.x == b->point.x && a->point.y == b->point.y;
}

/**
 * Makes the current path a part of the last step, if that is a line which goes on with it.
 * Returns whether it did.
 *
 * A dashed line does not come back to its start, for the reason that is given at
 * _giza_stroke_dashes.
 */
static int
_giza_join_last_line (void)
{
  giza_step_t *last = _giza_last_step ();
  const cairo_path_data_t *start = NULL, *first, *end;
  cairo_path_t *line;
  int i, length, closed = 0, joins;

  /* a piece has two elements, and so has the move to the start */
  if (!last || !_giza_can_go_on (last) || last->path->cairo.num_data >= 2 * (MAX_PIECES + 1))
    return 0;

  line = _giza_copy_current_path ();
  if (!line)
    return 0;

  /* what follows the first moves */
  for (i = 0; i < line->num_data; i += line->data[i].header.length)
    {
      if (!start && line->data[i].header.type != CAIRO_PATH_MOVE_TO)
        start = &line->data[i];
      closed |= line->data[i].header.type == CAIRO_PATH_CLOSE_PATH;
    }
  length = (int) (line->data + line->num_data - start);

  first = &last->path->cairo.data[1];
  end = &last->path->cairo.data[last->path->cairo.num_data - 1];
  joins = !closed && _giza_same_point (&start[-1], end)
    && (last->pen->ndashes == 0 || !_giza_same_point (&start[length - 1], first));
  if (joins && !_giza_extend_path (last, start, length))
    _giza_fail (CAIRO_STATUS_NO_MEMORY);

  cairo_path_destroy (line);
  return joins;
}

/* Whether a step can be added. After an error cairo draws nothing more with a
 * context, and a pen has no room for more than GIZA_MAX_DASHES. The step is missing
 * then, and the error is remembered as the reason. */
static int
_giza_context_is_good (void)
{
  cairo_status_t status = cairo_status (Dev[id].context);

  if (status == CAIRO_STATUS_SUCCESS
      && cairo_get_dash_count (Dev[id].context) > GIZA_MAX_DASHES)
    status = CAIRO_STATUS_INVALID_DASH;
  if (status != CAIRO_STATUS_SUCCESS)
    _giza_fail (status);
  return status == CAIRO_STATUS_SUCCESS;
}

/* The rule is that of a fill, and WINDING for a line */
static void
_giza_add_path (giza_step_kind_t kind, cairo_fill_rule_t rule, int keep_path)
{
  giza_step_t step;

  if (!_giza_context_is_good ())
    return;

  if (kind != GIZA_STEP_LINE || !_giza_join_last_line ())
    {
      memset (&step, 0, sizeof (step));
      step.kind = kind;
      step.rule = rule;
      step.path = _giza_current_path ();
      if (step.path)
        _giza_add_step (step);
    }
  if (!keep_path)
    cairo_new_path (Dev[id].context);
}

/**
 * Draws a line along the current path, which is kept or not
 */
void
_giza_ink_stroke (int keep_path)
{
  if (Dev[id].drawing)
    _giza_add_path (GIZA_STEP_LINE, CAIRO_FILL_RULE_WINDING, keep_path);
  else if (keep_path)
    cairo_stroke_preserve (Dev[id].context);
  else
    cairo_stroke (Dev[id].context);
}

/**
 * Remembers where the last step, which is a dashed line, ends in its pattern
 */
void
_giza_keep_end_of_dashes (void)
{
  if (!Dev[id].drawing)
    return;

  Dev[id].drawing->dash = Dev[id].dash;
  Dev[id].drawing->dash_offset = Dev[id].dash_offset;
}

/* Fills the current path, or clips to it, by a rule */
static void
_giza_use_inside (cairo_t *context, cairo_fill_rule_t rule, void (*action) (cairo_t *))
{
  const cairo_fill_rule_t old_rule = cairo_get_fill_rule (context);

  cairo_set_fill_rule (context, rule);
  action (context);
  cairo_set_fill_rule (context, old_rule);
}

/**
 * Draws lines along the current path where they are inside of an outline, which is
 * in the units of the current matrix. The path is not kept. The rule is that of _giza_ink_fill.
 */
void
_giza_ink_stroke_inside (const cairo_path_t *outline)
{
  cairo_t *context = Dev[id].context;
  cairo_path_t *lines;
  giza_step_t step;

  if (!Dev[id].drawing)
    {
      lines = cairo_copy_path (context);
      cairo_save (context);
      cairo_new_path (context);
      cairo_append_path (context, outline);
      _giza_use_inside (context, CAIRO_FILL_RULE_EVEN_ODD, cairo_clip);
      cairo_append_path (context, lines);
      cairo_stroke (context);
      cairo_restore (context);
      cairo_path_destroy (lines);
      return;
    }

  if (!_giza_context_is_good ())
    return;

  memset (&step, 0, sizeof (step));
  step.kind = GIZA_STEP_LINE;
  step.rule = CAIRO_FILL_RULE_EVEN_ODD;
  step.path = _giza_current_path ();
  cairo_new_path (context);
  cairo_append_path (context, outline);
  step.outline = _giza_current_path ();
  cairo_new_path (context);
  if (step.path && step.outline)
    _giza_add_step (step);
  else
    _giza_clear_step (&step);
}

/**
 * Fills the current path, which is kept or not, by the rule of grfa.f and psdriv.f: a point is
 * inside if a line from it to the outside crosses the path an odd number of times
 */
void
_giza_ink_fill (int keep_path)
{
  if (Dev[id].drawing)
    _giza_add_path (GIZA_STEP_FILL, CAIRO_FILL_RULE_EVEN_ODD, keep_path);
  else
    _giza_use_inside (Dev[id].context, CAIRO_FILL_RULE_EVEN_ODD,
                      keep_path ? cairo_fill_preserve : cairo_fill);
}

/**
 * Fills the current path, which is not kept, where it goes around a point more often in one
 * direction than in the other. So a part that is covered twice in one direction has no gap.
 */
void
_giza_ink_fill_around (void)
{
  if (Dev[id].drawing)
    _giza_add_path (GIZA_STEP_FILL, CAIRO_FILL_RULE_WINDING, 0);
  else
    _giza_use_inside (Dev[id].context, CAIRO_FILL_RULE_WINDING, cairo_fill);
}

/* The font of the current device, which is that of the last step if it is the same,
 * or NULL if there is no memory for it */
static giza_step_font_t *
_giza_current_font (void)
{
  const giza_font_t *current = Dev[id].Font;
  const giza_step_t *last = _giza_last_step ();
  giza_step_font_t *font = last ? last->font : NULL;
  cairo_matrix_t matrix;

  if (!current)
    return NULL;

  cairo_get_font_matrix (Dev[id].context, &matrix);
  if (font && strcmp (font->family, current->family) == 0
      && font->from_file == current->from_file && font->slant == current->slant
      && font->weight == current->weight && _giza_same_matrix (&font->matrix, &matrix))
    {
      font->references++;
      return font;
    }

  font = malloc (sizeof (*font));
  if (!font)
    return NULL;
  font->references = 1;
  font->family = strdup (current->family);
  font->from_file = current->from_file;
  font->slant = current->slant;
  font->weight = current->weight;
  font->matrix = matrix;
  if (!font->family)
    {
      free (font);
      return NULL;
    }
  return font;
}

/**
 * The number of bytes that the text of a step has, with the zero byte of each piece
 */
size_t
_giza_text_size (const giza_step_t *step)
{
  const giza_step_piece_t *last;

  if (step->npieces == 0)
    return 0;
  last = &step->pieces[step->npieces - 1];
  return (size_t) last->start + (size_t) last->length + 1;
}

/**
 * The number of marks in a step, each of which cairo draws by itself: the pieces of a text,
 * and one for any other step
 */
int
_giza_count_marks (const giza_step_t *step)
{
  return step->kind == GIZA_STEP_TEXT ? step->npieces : 1;
}

/* Puts a piece of text at the end of what a step has. Returns 0 if there is no memory
 * for it. */
static int
_giza_append_text (giza_step_t *step, const char *text, giza_step_piece_t piece)
{
  const size_t start = _giza_text_size (step);
  char *longer = realloc (step->text, start + (size_t) piece.length + 1);
  giza_step_piece_t *pieces;

  if (!longer)
    return 0;
  step->text = longer;

  pieces = realloc (step->pieces, ((size_t) step->npieces + 1) * sizeof (*pieces));
  if (!pieces)
    return 0;
  step->pieces = pieces;

  piece.start = (int) start;
  memcpy (step->text + start, text, (size_t) piece.length + 1);
  step->pieces[step->npieces++] = piece;
  return 1;
}

/* The current point in the units of the device */
static void
_giza_get_device_point (double *x, double *y)
{
  cairo_get_current_point (Dev[id].context, x, y);
  cairo_user_to_device (Dev[id].context, x, y);
}

/* Adds a piece of text to the current list, which starts at the current point. It
 * becomes part of the last step if it goes on where that ends. */
static void
_giza_add_text (const char *text)
{
  giza_drawing_t *drawing = Dev[id].drawing;
  giza_step_t *last = _giza_last_step ();
  const giza_step_pen_t pen = _giza_current_pen ();
  giza_step_font_t *font = _giza_current_font ();
  giza_step_piece_t piece;
  giza_step_t step;

  piece.start = 0;
  piece.length = (int) strlen (text);
  _giza_get_device_point (&piece.x, &piece.y);

  if (last && last->kind == GIZA_STEP_TEXT && last->font == font
      && _giza_same_pen (last->pen, &pen)
      && piece.x == drawing->text_x && piece.y == drawing->text_y)
    {
      _giza_release_font (font);
      if (!_giza_append_text (last, text, piece))
        _giza_fail (CAIRO_STATUS_NO_MEMORY);
      return;
    }

  memset (&step, 0, sizeof (step));
  step.kind = GIZA_STEP_TEXT;
  step.font = font;
  if (font && _giza_append_text (&step, text, piece))
    _giza_add_step (step);
  else
    {
      _giza_fail (CAIRO_STATUS_NO_MEMORY);
      _giza_clear_step (&step);
    }
}

/**
 * Writes text from the current point, which moves to where the next character goes
 */
void
_giza_ink_text (const char *text)
{
  cairo_t *context = Dev[id].context;
  cairo_text_extents_t extents;
  double x, y;

  if (!Dev[id].drawing)
    {
      cairo_show_text (context, text);
      return;
    }

  cairo_get_current_point (context, &x, &y);
  cairo_text_extents (context, text, &extents);
  if (!_giza_context_is_good ())
    return;

  /* the window program cannot have a font that this one has loaded from a file */
  if (Dev[id].screen && Dev[id].Font && Dev[id].Font->from_file)
    {
      /* the parts of a letter can overlap, and are filled there too */
      cairo_text_path (context, text);
      _giza_add_path (GIZA_STEP_FILL, CAIRO_FILL_RULE_WINDING, 0);
    }
  else
    {
      _giza_add_text (text);
    }
  cairo_move_to (context, x + extents.x_advance, y + extents.y_advance);
  _giza_get_device_point (&Dev[id].drawing->text_x, &Dev[id].drawing->text_y);
}

/* An image for a step with a copy of the pixels, which owns the color indices, or NULL
 * if it cannot be made, and then the indices are freed */
static giza_step_image_t *
_giza_new_image (cairo_surface_t *pixels, uint16_t *indices)
{
  const int width = cairo_image_surface_get_width (pixels);
  const int height = cairo_image_surface_get_height (pixels);
  giza_step_image_t *image = calloc (1, sizeof (*image));
  cairo_status_t status = cairo_surface_status (pixels);
  int row;

  if (!image)
    {
      _giza_fail (CAIRO_STATUS_NO_MEMORY);
      free (indices);
      return NULL;
    }

  image->references = 1;
  image->indices = indices;
  image->pixels = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, width, height);
  if (status == CAIRO_STATUS_SUCCESS)
    status = cairo_surface_status (image->pixels);
  if (status != CAIRO_STATUS_SUCCESS)
    {
      _giza_fail (status);
      _giza_release_image (image);
      return NULL;
    }

  cairo_surface_flush (pixels);
  for (row = 0; row < height; row++)
    memcpy (cairo_image_surface_get_data (image->pixels)
            + row * cairo_image_surface_get_stride (image->pixels),
            cairo_image_surface_get_data (pixels)
            + row * cairo_image_surface_get_stride (pixels), 4 * (size_t) width);
  cairo_surface_mark_dirty (image->pixels);
  return image;
}

/* Whether each pixel of an image stays an area in one color, as with PGIMAG, and is not
 * blended with its neighbors. The fast filter of cairo is the nearest one. */
static int
_giza_filter_is_sharp (cairo_filter_t filter)
{
  return filter == CAIRO_FILTER_NEAREST || filter == CAIRO_FILTER_FAST;
}

/* Paints an image with cairo, one unit to a pixel of it */
static void
_giza_paint_image (cairo_t *context, cairo_surface_t *image, cairo_extend_t extend,
                   cairo_filter_t filter)
{
  cairo_pattern_t *pattern;

  cairo_set_source_surface (context, image, 0, 0);
  pattern = cairo_get_source (context);
  cairo_pattern_set_extend (pattern, extend);
  cairo_pattern_set_filter (pattern, filter);
  cairo_paint (context);
}

/* Paints an image on a device whose background is clear. What is beside the image
 * has to stay as it is, so only the pixels of the device that are in it are painted.
 * The path, which holds the position of the pen, is kept. */
static void
_giza_replace_by_image (cairo_t *context, cairo_surface_t *image, cairo_filter_t filter)
{
  cairo_path_t *path = cairo_copy_path (context);
  cairo_pattern_t *pattern;

  cairo_set_source_surface (context, image, 0, 0);
  pattern = cairo_get_source (context);
  cairo_pattern_set_extend (pattern, CAIRO_EXTEND_PAD);
  cairo_pattern_set_filter (pattern, filter);

  cairo_new_path (context);
  cairo_rectangle (context, 0., 0., cairo_image_surface_get_width (image),
                   cairo_image_surface_get_height (image));
  cairo_set_antialias (context, CAIRO_ANTIALIAS_NONE);
  cairo_fill (context);
  cairo_append_path (context, path);
  cairo_path_destroy (path);
}

/**
 * Paints an image, one unit to a pixel of it, on the current device. The color
 * index of each pixel, row by row, is only needed on a device with a list. The step
 * then has the array, and without a step it is freed.
 *
 * If the background is clear the image replaces what is there, so that its pixels in
 * color 0 leave holes. An image which has transparent pixels of its own
 * (see_through) is painted over what is there, as on any other device.
 */
void
_giza_ink_image (cairo_surface_t *image, uint16_t *indices, cairo_extend_t extend,
                 cairo_filter_t filter, int see_through)
{
  cairo_t *context = Dev[id].context;
  giza_step_t step;

  if (Dev[id].drawing)
    {
      if (!_giza_context_is_good ())
        {
          free (indices);
          return;
        }

      memset (&step, 0, sizeof (step));
      step.kind = GIZA_STEP_IMAGE;
      step.image = _giza_new_image (image, indices);
      if (!step.image)
        return;
      step.image->extend = extend;
      step.image->filter = filter;
      step.image->see_through = see_through;
      _giza_add_step (step);
      return;
    }

  free (indices);
  if (_giza_filter_is_sharp (filter))
    _giza_keep_images_sharp ();
  if (_giza_background_is_clear ())
    cairo_set_operator (context, see_through ? CAIRO_OPERATOR_OVER : CAIRO_OPERATOR_SOURCE);

  if (_giza_background_is_clear () && !see_through && extend == CAIRO_EXTEND_NONE)
    _giza_replace_by_image (context, image, filter);
  else
    _giza_paint_image (context, image, extend, filter);
}

/**
 * Gives the whole page the current color. The current context must have no clip. What was
 * on the page is no longer in the list.
 */
void
_giza_ink_clear (void)
{
  giza_step_t step;

  if (!Dev[id].drawing)
    {
      cairo_paint (Dev[id].context);
      return;
    }

  if (!_giza_context_is_good ())
    return;

  memset (&step, 0, sizeof (step));
  step.kind = GIZA_STEP_CLEAR;
  _giza_add_step (step);
  _giza_drop_erased (Dev[id].drawing);
}

/*************************************************************
 *
 *  The clip
 *
 *************************************************************/

/* The limits of the current path, or of the clip, in the units of the device.
 * Those of a path are exact, and so are those of the clip when there is none, as
 * the surface has whole units of its own. */
static giza_box_t
_giza_device_limits (void (*get_limits) (cairo_t *, double *, double *, double *, double *))
{
  cairo_t *context = Dev[id].context;
  cairo_matrix_t matrix;
  giza_box_t box;

  cairo_get_matrix (context, &matrix);
  cairo_identity_matrix (context);
  get_limits (context, &box.x1, &box.y1, &box.x2, &box.y2);
  cairo_set_matrix (context, &matrix);
  return box;
}

/**
 * Lets the whole surface be drawn on
 */
void
_giza_clip_reset (void)
{
  cairo_reset_clip (Dev[id].context);
  if (Dev[id].page.units_per_inch > 0.)
    Dev[id].clip_box = _giza_device_limits (cairo_clip_extents);
}

/**
 * Restricts drawing to the part of the clip that is in a rectangle, whose sides are
 * those of the page. The path is not kept.
 */
void
_giza_clip_rectangle (double x, double y, double width, double height)
{
  cairo_rectangle (Dev[id].context, x, y, width, height);
  if (Dev[id].page.units_per_inch > 0.)
    {
      giza_box_t *clip = &Dev[id].clip_box;
      const giza_box_t box = _giza_device_limits (cairo_path_extents);

      clip->x1 = MAX (clip->x1, box.x1);
      clip->y1 = MAX (clip->y1, box.y1);
      clip->x2 = MIN (clip->x2, box.x2);
      clip->y2 = MIN (clip->y2, box.y2);
    }
  cairo_clip (Dev[id].context);
}

/**
 * The limits of what is in both the current path and the clip, in the units of the
 * current matrix. They are those of whole units of the surface.
 */
void
_giza_clip_limits_inside_path (double *x1, double *y1, double *x2, double *y2)
{
  cairo_save (Dev[id].context);
  cairo_clip_preserve (Dev[id].context);
  cairo_clip_extents (Dev[id].context, x1, y1, x2, y2);
  cairo_restore (Dev[id].context);
}

/**
 * Saves the state of the current context, with its clip
 */
void
_giza_save_context (giza_box_t *clip)
{
  cairo_save (Dev[id].context);
  *clip = Dev[id].clip_box;
}

/**
 * Goes back to that state
 */
void
_giza_restore_context (const giza_box_t *clip)
{
  cairo_restore (Dev[id].context);
  Dev[id].clip_box = *clip;
}

/*************************************************************
 *
 *  The list
 *
 *************************************************************/

/**
 * An empty list for a page which has holes or not, or NULL if there is no memory
 */
giza_drawing_t *
_giza_drawing_create (int holes)
{
  giza_drawing_t *drawing = calloc (1, sizeof (*drawing));

  if (drawing)
    {
      drawing->holes = holes;
      drawing->dash = GIZA_NO_DASH;
    }
  return drawing;
}

/**
 * Frees a list, which can be NULL
 */
void
_giza_drawing_destroy (giza_drawing_t *drawing)
{
  int i;

  if (!drawing)
    return;

  for (i = 0; i < drawing->nsteps; i++)
    _giza_clear_step (&drawing->steps[i]);
  free (drawing->steps);
  free (drawing);
}

/**
 * The number of steps in a list
 */
int
_giza_drawing_length (const giza_drawing_t *drawing)
{
  return drawing->nsteps;
}

/* The part of the memory of something that each of those who share it accounts for */
static double
_giza_share (size_t bytes, int references)
{
  return (double) bytes / references;
}

static double
_giza_path_bytes (const giza_step_path_t *path)
{
  return path ? _giza_share (sizeof (*path) + (size_t) path->size * sizeof (*path->cairo.data),
                             path->references) : 0.;
}

static double
_giza_image_bytes (const giza_step_image_t *image)
{
  const size_t width = (size_t) cairo_image_surface_get_width (image->pixels);
  const size_t height = (size_t) cairo_image_surface_get_height (image->pixels);
  const size_t stride = (size_t) cairo_image_surface_get_stride (image->pixels);
  const size_t indices = image->indices ? width * sizeof (*image->indices) : 0;

  return _giza_share (sizeof (*image) + height * (stride + indices), image->references);
}

/**
 * The memory that the steps of a list take, in bytes, and the array that has places for them and
 * for more. What some of them share counts once.
 */
size_t
_giza_drawing_bytes (const giza_drawing_t *drawing)
{
  double bytes = (double) drawing->size * (double) sizeof (*drawing->steps);
  int i;

  for (i = 0; i < drawing->nsteps; i++)
    {
      const giza_step_t *step = &drawing->steps[i];

      bytes += (double) (_giza_text_size (step) + (size_t) step->npieces * sizeof (*step->pieces));
      bytes += _giza_share (sizeof (*step->pen), step->pen->references);
      bytes += _giza_path_bytes (step->path) + _giza_path_bytes (step->outline);
      if (step->font)
        bytes += _giza_share (sizeof (*step->font) + strlen (step->font->family) + 1,
                              step->font->references);
      if (step->image)
        bytes += _giza_image_bytes (step->image);
    }
  return (size_t) (bytes + 0.5);
}

/* The first step that can be seen: the last one that clears the page, unless its color is
 * transparent, or the first of all */
static int
_giza_find_first_seen (const giza_drawing_t *drawing)
{
  int i;

  for (i = drawing->nsteps - 1; i > 0; i--)
    if (drawing->steps[i].kind == GIZA_STEP_CLEAR && drawing->steps[i].pen->colour[3] == 1.)
      return i;
  return 0;
}

/**
 * Removes the steps before the last one that clears the page, and returns their number
 */
int
_giza_drop_erased (giza_drawing_t *drawing)
{
  const int first = _giza_find_first_seen (drawing);
  int i;

  if (first == 0)
    return 0;

  for (i = 0; i < first; i++)
    _giza_clear_step (&drawing->steps[i]);
  drawing->nsteps -= first;
  memmove (drawing->steps, drawing->steps + first,
           (size_t) drawing->nsteps * sizeof (*drawing->steps));
  return first;
}

/* Whether a step puts ink inside its clip. Clearing the page always does, and has no
 * limits that cairo could give. */
static int
_giza_step_has_ink (giza_step_t *step)
{
  giza_drawing_t drawing;
  cairo_surface_t *surface;
  cairo_t *context;
  double x, y, width, height;

  if (step->kind == GIZA_STEP_CLEAR)
    return 1;

  memset (&drawing, 0, sizeof (drawing));
  drawing.steps = step;
  drawing.nsteps = 1;
  surface = cairo_recording_surface_create (CAIRO_CONTENT_COLOR_ALPHA, NULL);
  context = cairo_create (surface);
  _giza_drawing_replay (&drawing, context);
  cairo_destroy (context);
  cairo_recording_surface_ink_extents (surface, &x, &y, &width, &height);
  cairo_surface_destroy (surface);
  return width > 0. || height > 0.;
}

/**
 * Whether any step puts ink inside its clip, in whatever color, or did so before it was
 * removed with all that it erased
 */
int
_giza_drawing_has_ink (const giza_drawing_t *drawing)
{
  int i;

  if (drawing->hole_removed)
    return 1;
  for (i = 0; i < drawing->nsteps; i++)
    if (_giza_step_has_ink (&drawing->steps[i]))
      return 1;
  return 0;
}

static void
_giza_use_clip (cairo_t *context, const giza_box_t *clip)
{
  cairo_new_path (context);
  cairo_rectangle (context, clip->x1, clip->y1, MAX (0., clip->x2 - clip->x1),
                   MAX (0., clip->y2 - clip->y1));
  cairo_clip (context);
}

/* Sets what a step is drawn with, except its clip and its matrix */
static void
_giza_use_pen (cairo_t *context, const giza_step_pen_t *pen)
{
  cairo_set_operator (context, pen->op);
  cairo_set_source_rgba (context, pen->colour[0], pen->colour[1], pen->colour[2],
                         pen->colour[3]);
  cairo_set_line_width (context, pen->line_width);
  cairo_set_line_cap (context, pen->cap);
  cairo_set_line_join (context, pen->join);
  cairo_set_miter_limit (context, pen->miter_limit);
  cairo_set_dash (context, pen->dashes, pen->ndashes, pen->dash_offset);
}

/* Writes each piece of some text in its place, which is in the units of the first
 * matrix. The characters have those of the second. */
static void
_giza_replay_text (cairo_t *context, const giza_step_t *step, const cairo_matrix_t *device,
                   const cairo_matrix_t *matrix)
{
  const giza_font_t *font =
    _giza_cache_get_font_again (step->font->family, step->font->slant, step->font->weight,
                                step->font->from_file);
  int i;

  if (font)
    _giza_use_font (context, font);
  cairo_set_font_matrix (context, &step->font->matrix);

  for (i = 0; i < step->npieces; i++)
    {
      const giza_step_piece_t *piece = &step->pieces[i];

      cairo_set_matrix (context, device);
      cairo_move_to (context, piece->x, piece->y);
      cairo_set_matrix (context, matrix);
      cairo_show_text (context, step->text + piece->start);
    }
  cairo_new_path (context);
}

/* Draws a step with the pen that is set, from the units of the device, and leaves the
 * path empty and the matrix changed */
static void
_giza_replay_step (cairo_t *context, const giza_step_t *step, int on_image)
{
  cairo_matrix_t device, matrix;

  cairo_get_matrix (context, &device);
  cairo_matrix_multiply (&matrix, &step->pen->matrix, &device);

  switch (step->kind)
    {
    case GIZA_STEP_LINE:
      if (step->outline)
        {
          cairo_append_path (context, &step->outline->cairo);
          _giza_use_inside (context, step->rule, cairo_clip);
        }
      cairo_append_path (context, &step->path->cairo);
      cairo_set_matrix (context, &matrix);
      if (on_image && !step->outline)
        _giza_stroke_rows (context);
      else
        cairo_stroke (context);
      break;
    case GIZA_STEP_FILL:
      cairo_append_path (context, &step->path->cairo);
      _giza_use_inside (context, step->rule, cairo_fill);
      break;
    case GIZA_STEP_TEXT:
      _giza_replay_text (context, step, &device, &matrix);
      break;
    case GIZA_STEP_IMAGE:
      cairo_set_matrix (context, &matrix);
      _giza_paint_image (context, step->image->pixels, step->image->extend,
                         step->image->filter);
      break;
    case GIZA_STEP_CLEAR:
      cairo_paint (context);
      break;
    }
}

/**
 * Whether an image in a list is sharp
 */
int
_giza_has_sharp_image (const giza_drawing_t *drawing)
{
  int i;

  for (i = 0; i < drawing->nsteps; i++)
    if (drawing->steps[i].kind == GIZA_STEP_IMAGE
        && _giza_filter_is_sharp (drawing->steps[i].image->filter))
      return 1;
  return 0;
}

/**
 * Starts to draw the steps of a list in parts, as _giza_drawing_replay draws them all. The
 * list must not change until _giza_replay_end.
 */
void
_giza_replay_start (giza_replay_t *replay, const giza_drawing_t *drawing)
{
  replay->drawing = drawing;
  replay->holes = drawing->holes ? _giza_holes_create (drawing) : NULL;
  replay->next = _giza_find_first_seen (drawing);
  replay->on_image = 0;
}

/**
 * Draws the next part and returns the number of marks in it, as _giza_count_marks counts
 * them. The part ends with the step that completes the number asked for, or with the list.
 */
int
_giza_replay_part (giza_replay_t *replay, cairo_t *context, int most)
{
  const giza_drawing_t *drawing = replay->drawing;
  giza_holes_t *holes = replay->holes;
  int nmarks = 0;

  while (replay->next < drawing->nsteps && nmarks < most)
    {
      const int i = replay->next++;
      const giza_step_t *step = &drawing->steps[i];

      if ((holes && _giza_holes_pass (holes, i))
          || (drawing->holes && _giza_is_blank_clear (step)))
        continue;

      cairo_save (context);
      if (step->kind != GIZA_STEP_CLEAR)
        _giza_use_clip (context, &step->pen->clip);
      if (holes)
        _giza_holes_clip (holes, i, context);
      _giza_use_pen (context, step->pen);
      _giza_replay_step (context, step, replay->on_image);
      cairo_restore (context);
      nmarks += _giza_count_marks (step);
    }
  return nmarks;
}

void
_giza_replay_end (giza_replay_t *replay)
{
  _giza_holes_destroy (replay->holes);
}

/**
 * Draws the steps of a list with a context, whose matrix gives the place and size of a
 * unit of the device that they come from. The context is left as it was, but without
 * a path.
 *
 * If the list has holes (giza-drawing-holes.c) each step is drawn without the parts that
 * are in one of a later step, and nothing is drawn for the hole itself or to clear the
 * page. Without memory for the holes their areas are painted.
 */
void
_giza_drawing_replay (const giza_drawing_t *drawing, cairo_t *context)
{
  giza_replay_t replay;

  _giza_replay_start (&replay, drawing);
  _giza_replay_part (&replay, context, INT_MAX);
  _giza_replay_end (&replay);
}

/**
 * The same if the context is one of an image. The pixels are equal, and long lines take much
 * less time.
 */
void
_giza_drawing_paint (const giza_drawing_t *drawing, cairo_t *context)
{
  giza_replay_t replay;

  _giza_replay_start (&replay, drawing);
  replay.on_image = 1;
  _giza_replay_part (&replay, context, INT_MAX);
  _giza_replay_end (&replay);
}
