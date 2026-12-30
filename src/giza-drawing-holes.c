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
 * Holes in the pages of PDF and SVG files, and the removal of steps that cannot be seen.
 *
 * In PGPLOT color 0 is the background, and a program erases a part of a page by filling
 * it in color 0. Such a file can be placed on something that is not white, which shows
 * where nothing is drawn. So if color 0 is white, which is the color of paper, an area
 * that is filled in it is a hole: the steps before it are drawn without that part, and
 * the area itself is not drawn. Every other step in color 0 is painted.
 *
 * The list has the area as a step, and the steps before it as they are. A hole becomes
 * a clip when they are drawn, so that lines, text and images stay what they are. The
 * step of the hole can go when no step before it needs it any more.
 *
 * A step touches a hole, or is inside of one, by its shape: some lines with their
 * width, or some outlines. The shape is never smaller than the ink, so that a step can
 * get a clip that it does not need, but is not removed if any of it may be seen.
 *
 * The list of a window has no holes, and all of its steps are painted. There a step can go
 * when it is under a later one.
 *
 * All coordinates are in the units of the device, of which a file has 1000 to the inch.
 */

#include "giza-private.h"
#include "giza-colour-private.h"
#include "giza-drawing-private.h"
#include "giza-set-font-private.h"
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* How far a line that stands for a curve can be from it */
#define FLATNESS 0.1

/* How much of a step can be outside of a hole that it is said to be inside of, or of
 * one hole in another. Two areas with the same sides differ by up to 0.004, as cairo has
 * the points of a path in 1/256 of its own units, of which there are 1152 to the inch. */
#define SLACK 0.01

/* Lines that are closer than this are taken to touch, whatever the rounding is */
#define TOUCH 1.e-6

/* The size of the font that text is measured with, and the margin around the text as a
 * fraction of the size, for surfaces that move the outlines of letters to their pixels */
#define FONT_SIZE 1000.
#define TEXT_MARGIN 0.02

/* The most clips that a step gets. Each is one more element that the step is in in an SVG
 * file, and readers limit how many that can be. */
#define MAX_CLIPS 10

/* The outline of a hole is written in the file for each step that it is cut out of. One
 * with more than MANY_VERTICES is written again until it has MAX_WRITTEN in all: an area
 * with 100000 corners on top of 1000 lines would make a file of 600 MB or more. */
#define MANY_VERTICES 1000
#define MAX_WRITTEN 100000

/* How many pairs of lines are looked at for all steps of a page: so many for any page, and
 * more for each step, up to a number that takes about two seconds. A point that is written
 * for a hole counts for some of them. After that the holes that are left are painted. A page
 * with 3000 lines under 3000 areas in color 0, each partly outside of the others, would take
 * minutes. */
#define EFFORT_OF_PAGE 5.e6
#define EFFORT_OF_STEP 1.e4
#define MAX_EFFORT 1.e8
#define EFFORT_TO_WRITE 10.

/* How far a step has to be inside of what covers it, unless both end at the same place. The
 * pixels at the edges of a picture that has a pixel to a unit show some of what is under them. */
#define PIXEL 1.

/* The nodes of the tree that are looked at for each step, on average, to find what covers the
 * steps. After that they stay. */
#define NODES_OF_STEP 200.

/* More than the distance from a step to the edge of the paper */
#define FAR 1000.

/* A point of a line or an outline */
typedef struct
{
  double x, y;
  int start;               /* it is the first one */
} giza_vertex_t;

/* Where the ink of a step can be */
typedef struct
{
  giza_vertex_t *vertices;
  int n;
  int size;                /* number of vertices that there is memory for */
  int closed;              /* the areas inside of outlines, and not lines */
  double radius;           /* ink is up to this far from the vertices and what joins them */
  int anywhere;            /* it can be anywhere in the box */
  giza_box_t box;          /* around all of it that is in the clip of the step */
} giza_shape_t;

typedef struct
{
  int step;
  int first, n;            /* its outline, in the vertices of all holes */
  giza_box_t box;
  int leaf;                /* its node of the tree */
  int uses;                /* number of steps that it has been cut out of */
  int painted;             /* it is filled, as cutting it out would take too much */
  /* for the step that is looked at: */
  int cut;                 /* the hole is cut out of it */
  int clip;                /* and the number of the clip that does it, or -1 */
} giza_hole_t;

/* The holes that later steps than the one that is looked at leave are found in a tree of
 * boxes. A node has the box around those of its two children, 2 n and 2 n + 1, and node 1
 * is the top. The last nleaves nodes are for one hole each, whose neighbors in the tree
 * are near it on the page. The box is empty if the hole does not apply. */
struct giza_holes
{
  const giza_drawing_t *drawing;
  int n;
  giza_hole_t *holes;      /* in the order of their steps */
  int next;                /* the next one that _giza_holes_pass comes to */
  giza_shape_t outlines;   /* of all of them; only the vertices are used */
  int nleaves;             /* a power of 2 */
  giza_box_t *tree;
  int *leaves;             /* the hole of each leaf */
  int *found, *near;       /* results of searches, with room for all holes */
  double effort;           /* the number of pairs of lines that have been looked at */
  giza_shape_t shape;      /* of the step that is looked at */
  cairo_font_face_t *face; /* what the font below was made from, or NULL */
  cairo_scaled_font_t *font;
};

/* How a step or a hole lies to another hole */
typedef enum { APART, TOUCHING, INSIDE } giza_relation_t;

/* Whether the holes take too long to go on */
static int
_giza_takes_too_long (const giza_holes_t *holes)
{
  return holes->effort > MIN (EFFORT_OF_PAGE + EFFORT_OF_STEP * holes->drawing->nsteps,
                              MAX_EFFORT);
}

/*************************************************************
 *
 *  Boxes
 *
 *************************************************************/

static const giza_box_t emptyBox = { DBL_MAX, DBL_MAX, -DBL_MAX, -DBL_MAX };

static void
_giza_extend_box (giza_box_t *box, const giza_box_t *other)
{
  box->x1 = MIN (box->x1, other->x1);
  box->y1 = MIN (box->y1, other->y1);
  box->x2 = MAX (box->x2, other->x2);
  box->y2 = MAX (box->y2, other->y2);
}

/* Whether two boxes have more in common than a strip of the given width */
static int
_giza_boxes_overlap (const giza_box_t *a, const giza_box_t *b, double width)
{
  return MIN (a->x2, b->x2) - MAX (a->x1, b->x1) >= width
    && MIN (a->y2, b->y2) - MAX (a->y1, b->y1) >= width;
}

/* Whether a box is in another, or outside of it by no more than SLACK */
static int
_giza_box_is_inside (const giza_box_t *box, const giza_box_t *other)
{
  return box->x1 >= other->x1 - SLACK && box->y1 >= other->y1 - SLACK
    && box->x2 <= other->x2 + SLACK && box->y2 <= other->y2 + SLACK;
}

/*************************************************************
 *
 *  Shapes
 *
 *************************************************************/

/* Adds a point. Without memory for it the shape can be anywhere. */
static void
_giza_add_vertex (giza_shape_t *shape, double x, double y, int start)
{
  giza_vertex_t *vertex;

  if (shape->n == shape->size)
    {
      const int size = shape->size > 0 ? 2 * shape->size : 64;
      giza_vertex_t *vertices = realloc (shape->vertices, (size_t) size * sizeof (*vertices));

      if (!vertices)
        {
          shape->anywhere = 1;
          return;
        }
      shape->vertices = vertices;
      shape->size = size;
    }

  vertex = &shape->vertices[shape->n++];
  vertex->x = x;
  vertex->y = y;
  vertex->start = start;
}

/**
 * The number of lines that are close enough to the curve from a point which has the given
 * points p. A line between two points of a curve, whose parameter differs by h, is not
 * further from it than h * h / 8 times its largest second derivative.
 */
int
_giza_lines_of_curve (double x0, double y0, const cairo_path_data_t *p)
{
  const double x1 = p[0].point.x, x2 = p[1].point.x, x3 = p[2].point.x;
  const double y1 = p[0].point.y, y2 = p[1].point.y, y3 = p[2].point.y;
  const double bend = 6. * MAX (hypot (x0 - 2. * x1 + x2, y0 - 2. * y1 + y2),
                                hypot (x1 - 2. * x2 + x3, y1 - 2. * y2 + y3));

  return MAX (1, (int) ceil (sqrt (bend / (8. * FLATNESS))));
}

/* Adds these lines for a curve from the last vertex */
static void
_giza_add_curve (giza_shape_t *shape, double x0, double y0, const cairo_path_data_t *p)
{
  const double x1 = p[0].point.x, x2 = p[1].point.x, x3 = p[2].point.x;
  const double y1 = p[0].point.y, y2 = p[1].point.y, y3 = p[2].point.y;
  const int n = _giza_lines_of_curve (x0, y0, p);
  int i;

  for (i = 1; i < n; i++)
    {
      const double t = (double) i / n, u = 1. - t;
      const double a = u * u * u, b = 3. * u * u * t, c = 3. * u * t * t, d = t * t * t;

      _giza_add_vertex (shape, a * x0 + b * x1 + c * x2 + d * x3,
                        a * y0 + b * y1 + c * y2 + d * y3, 0);
    }
  _giza_add_vertex (shape, x3, y3, 0);
}

/* Adds the lines of a path, and returns whether it has any curves. A move is added with
 * what follows it. */
static int
_giza_add_lines (giza_shape_t *shape, const cairo_path_t *path)
{
  double start_x = 0., start_y = 0., x = 0., y = 0.;
  int i, moved = 1, curved = 0;

  for (i = 0; i < path->num_data; i += path->data[i].header.length)
    {
      const cairo_path_data_t *data = &path->data[i];

      if (data->header.type == CAIRO_PATH_MOVE_TO)
        {
          start_x = x = data[1].point.x;
          start_y = y = data[1].point.y;
          moved = 1;
          continue;
        }

      if (moved)
        _giza_add_vertex (shape, x, y, 1);
      moved = 0;
      if (data->header.type == CAIRO_PATH_CURVE_TO)
        {
          _giza_add_curve (shape, x, y, &data[1]);
          curved = 1;
          x = data[3].point.x;
          y = data[3].point.y;
        }
      else if (data->header.type == CAIRO_PATH_LINE_TO)
        {
          x = data[1].point.x;
          y = data[1].point.y;
          _giza_add_vertex (shape, x, y, 0);
        }
      else
        {
          x = start_x;
          y = start_y;
          _giza_add_vertex (shape, x, y, 0);
          moved = 1;
        }
    }
  return curved;
}

/* Adds the outline of a rectangle in units that two matrices, one after the other, and a
 * distance turn into those of the device. The first matrix can be NULL. */
static void
_giza_add_rectangle (giza_shape_t *shape, const giza_box_t *box, const cairo_matrix_t *first,
                     const cairo_matrix_t *second, double dx, double dy)
{
  const double corners[4][2] = {
    { box->x1, box->y1 }, { box->x2, box->y1 }, { box->x2, box->y2 }, { box->x1, box->y2 }
  };
  int i;

  for (i = 0; i < 4; i++)
    {
      double x = corners[i][0], y = corners[i][1];

      if (first)
        cairo_matrix_transform_distance (first, &x, &y);
      cairo_matrix_transform_distance (second, &x, &y);
      _giza_add_vertex (shape, x + dx, y + dy, i == 0);
    }
}

/* The box around the vertices */
static giza_box_t
_giza_find_box (const giza_shape_t *shape)
{
  giza_box_t box = emptyBox;
  int i;

  for (i = 0; i < shape->n; i++)
    {
      const giza_vertex_t *vertex = &shape->vertices[i];
      const giza_box_t point = { vertex->x, vertex->y, vertex->x, vertex->y };

      _giza_extend_box (&box, &point);
    }
  return box;
}

/**
 * The furthest that a line reaches from its path
 */
double
_giza_pen_radius (const giza_step_pen_t *pen)
{
  const cairo_matrix_t *m = &pen->matrix;
  /* how much longer the matrix makes a line at most */
  const double a = m->xx * m->xx + m->yx * m->yx, b = m->xx * m->xy + m->yx * m->yy;
  const double c = m->xy * m->xy + m->yy * m->yy;
  const double scale = sqrt (0.5 * (a + c) + hypot (0.5 * (a - c), b));
  double corner = 1.;

  if (pen->join == CAIRO_LINE_JOIN_MITER)
    corner = MAX (corner, pen->miter_limit);
  if (pen->cap == CAIRO_LINE_CAP_SQUARE)
    corner = MAX (corner, M_SQRT2);
  return 0.5 * pen->line_width * scale * corner;
}

/* The font to measure text with, or NULL if there is none */
static cairo_scaled_font_t *
_giza_measuring_font (giza_holes_t *holes, const giza_step_font_t *font)
{
  const giza_font_t *known =
    _giza_cache_get_font_again (font->family, font->slant, font->weight, font->from_file);
  cairo_font_options_t *options;
  cairo_matrix_t size, unit;

  if (!known)
    return NULL;

  if (!holes->font || known->font != holes->face)
    {
      cairo_scaled_font_destroy (holes->font);
      cairo_matrix_init_scale (&size, FONT_SIZE, FONT_SIZE);
      cairo_matrix_init_identity (&unit);
      options = cairo_font_options_create ();
      cairo_font_options_set_hint_style (options, CAIRO_HINT_STYLE_NONE);
      cairo_font_options_set_hint_metrics (options, CAIRO_HINT_METRICS_OFF);
      holes->face = known->font;
      holes->font = cairo_scaled_font_create (known->font, &size, &unit, options);
      cairo_font_options_destroy (options);
    }
  return cairo_scaled_font_status (holes->font) == CAIRO_STATUS_SUCCESS ? holes->font : NULL;
}

/* Adds the box around each piece of some text, at the angle of the text */
static void
_giza_add_text_boxes (giza_holes_t *holes, giza_shape_t *shape, const giza_step_t *step)
{
  cairo_scaled_font_t *font = _giza_measuring_font (holes, step->font);
  int i;

  for (i = 0; font && i < step->npieces; i++)
    {
      const giza_step_piece_t *piece = &step->pieces[i];
      cairo_glyph_t *glyphs = NULL;
      cairo_text_extents_t extents;
      int nglyphs = 0;

      if (cairo_scaled_font_text_to_glyphs (font, 0., 0., step->text + piece->start,
                                            piece->length, &glyphs, &nglyphs, NULL, NULL, NULL)
          != CAIRO_STATUS_SUCCESS)
        {
          shape->anywhere = 1;
          return;
        }
      cairo_scaled_font_glyph_extents (font, glyphs, nglyphs, &extents);
      cairo_glyph_free (glyphs);
      if (extents.width > 0. && extents.height > 0.)
        {
          const giza_box_t box = {
            extents.x_bearing / FONT_SIZE - TEXT_MARGIN,
            extents.y_bearing / FONT_SIZE - TEXT_MARGIN,
            (extents.x_bearing + extents.width) / FONT_SIZE + TEXT_MARGIN,
            (extents.y_bearing + extents.height) / FONT_SIZE + TEXT_MARGIN
          };

          _giza_add_rectangle (shape, &box, &step->font->matrix, &step->pen->matrix,
                               piece->x, piece->y);
        }
    }
  if (!font || cairo_scaled_font_status (font) != CAIRO_STATUS_SUCCESS)
    shape->anywhere = 1;
}

/* Finds out where a step can have ink. It has none if the box of the shape is inside
 * out. */
static void
_giza_find_shape (giza_holes_t *holes, const giza_step_t *step)
{
  const giza_box_t *clip = &step->pen->clip;
  giza_shape_t *shape = &holes->shape;
  giza_box_t pixels = { 0., 0., 0., 0. };

  shape->n = 0;
  shape->closed = 1;
  shape->radius = 0.;
  shape->anywhere = 0;

  switch (step->kind)
    {
    case GIZA_STEP_LINE:
      if (!step->outline)
        {
          shape->closed = 0;
          shape->radius = _giza_pen_radius (step->pen);
        }
      if (_giza_add_lines (shape, &(step->outline ? step->outline : step->path)->cairo))
        shape->radius += FLATNESS;
      break;
    case GIZA_STEP_FILL:
      if (_giza_add_lines (shape, &step->path->cairo))
        shape->radius = FLATNESS;
      break;
    case GIZA_STEP_TEXT:
      _giza_add_text_boxes (holes, shape, step);
      break;
    case GIZA_STEP_IMAGE:
      /* other filters blend the pixels at the sides with what is beside them */
      shape->anywhere = step->image->extend != CAIRO_EXTEND_NONE
        || step->image->filter != CAIRO_FILTER_NEAREST;
      pixels.x2 = cairo_image_surface_get_width (step->image->pixels);
      pixels.y2 = cairo_image_surface_get_height (step->image->pixels);
      _giza_add_rectangle (shape, &pixels, NULL, &step->pen->matrix, step->pen->matrix.x0,
                           step->pen->matrix.y0);
      break;
    case GIZA_STEP_CLEAR:
      shape->anywhere = 1;
      break;
    }

  shape->box = *clip;
  if (!shape->anywhere)
    {
      const giza_box_t box = _giza_find_box (shape);

      shape->box.x1 = MAX (clip->x1, box.x1 - shape->radius);
      shape->box.y1 = MAX (clip->y1, box.y1 - shape->radius);
      shape->box.x2 = MIN (clip->x2, box.x2 + shape->radius);
      shape->box.y2 = MIN (clip->y2, box.y2 + shape->radius);
    }
}

/*************************************************************
 *
 *  Geometry
 *
 *************************************************************/

/* The box around the ink of a line from a to b that is up to radius away from it */
static giza_box_t
_giza_line_box (const giza_vertex_t *a, const giza_vertex_t *b, double radius)
{
  const giza_box_t box = {
    MIN (a->x, b->x) - radius, MIN (a->y, b->y) - radius, MAX (a->x, b->x) + radius,
    MAX (a->y, b->y) + radius
  };

  return box;
}

/* On which side of the line from a to b a point is: the sign tells, and it is 0 on it */
static double
_giza_side (const giza_vertex_t *a, const giza_vertex_t *b, const giza_vertex_t *point)
{
  return (b->x - a->x) * (point->y - a->y) - (b->y - a->y) * (point->x - a->x);
}

/* The square of the distance from a point to the line from a to b */
static double
_giza_distance2 (const giza_vertex_t *a, const giza_vertex_t *b, const giza_vertex_t *point)
{
  const double dx = b->x - a->x, dy = b->y - a->y, length2 = dx * dx + dy * dy;
  double x = a->x - point->x, y = a->y - point->y;

  if (length2 > 0.)
    {
      const double t = MIN (1., MAX (0., -(x * dx + y * dy) / length2));

      x += t * dx;
      y += t * dy;
    }
  return x * x + y * y;
}

/* Whether the lines from a to b and from c to d come within a distance of each other */
static int
_giza_lines_meet (const giza_vertex_t *a, const giza_vertex_t *b, const giza_vertex_t *c,
                  const giza_vertex_t *d, double distance)
{
  const double limit = MAX (distance, TOUCH) * MAX (distance, TOUCH);

  if (_giza_side (a, b, c) * _giza_side (a, b, d) < 0.
      && _giza_side (c, d, a) * _giza_side (c, d, b) < 0.)
    return 1;

  return _giza_distance2 (a, b, c) <= limit || _giza_distance2 (a, b, d) <= limit
    || _giza_distance2 (c, d, a) <= limit || _giza_distance2 (c, d, b) <= limit;
}

/* Whether a point is inside of some outlines by the winding rule: whether they go around it
 * more often in one direction than in the other. By the even-odd rule no more is inside. The
 * outline of a hole does not cross itself, so that both are the same. An area that has a hole
 * in a part of its middle that it does not fill only gets a clip that it does not need. */
static int
_giza_is_in_outlines (const giza_vertex_t *vertices, int n, const giza_vertex_t *point)
{
  int i, start = 0, winding = 0;

  for (i = 0; i < n; i++)
    {
      const giza_vertex_t *a = &vertices[i], *b;

      if (a->start)
        start = i;
      b = i + 1 == n || vertices[i + 1].start ? &vertices[start] : a + 1;
      if (a->y <= point->y && b->y > point->y)
        winding += _giza_side (a, b, point) > 0.;
      else if (a->y > point->y && b->y <= point->y)
        winding -= _giza_side (a, b, point) < 0.;
    }
  return winding != 0;
}

/* A vertex of a shape, which is brought closer to the middle of its box by up to SLACK in
 * each direction to see whether it is inside of a hole */
static giza_vertex_t
_giza_shrink (giza_vertex_t vertex, const giza_box_t *box)
{
  const double x = 0.5 * (box->x1 + box->x2), y = 0.5 * (box->y1 + box->y2);
  const double width = 0.5 * (box->x2 - box->x1), height = 0.5 * (box->y2 - box->y1);

  vertex.x = width > SLACK ? x + (vertex.x - x) * (1. - SLACK / width) : x;
  vertex.y = height > SLACK ? y + (vertex.y - y) * (1. - SLACK / height) : y;
  return vertex;
}

/* How a shape lies to a hole. If a box is given, which is that around the vertices, the
 * shape is shrunk. An outline which does not come near that of the hole is inside of the
 * hole if one of its vertices is. If it takes too long they are taken to touch. */
static giza_relation_t
_giza_relate (giza_holes_t *holes, const giza_shape_t *shape, const giza_hole_t *hole,
              const giza_box_t *shrink)
{
  const giza_vertex_t *outline = &holes->outlines.vertices[hole->first];
  const double radius = shape->radius;
  int i, j, start = 0, inside = 0, outside = 0;

  for (i = 0; i < shape->n; i++, holes->effort++)
    {
      const int last = i + 1 == shape->n || shape->vertices[i + 1].start;
      giza_vertex_t a = shape->vertices[i], b;
      giza_box_t box;

      if (a.start)
        start = i;
      b = shape->vertices[!last ? i + 1 : shape->closed ? start : i];
      if (shrink)
        {
          a = _giza_shrink (a, shrink);
          b = _giza_shrink (b, shrink);
        }
      if (_giza_takes_too_long (holes))
        return TOUCHING;
      if (a.start)
        holes->effort += hole->n;
      if (a.start && _giza_is_in_outlines (outline, hole->n, &a))
        inside = 1;
      else if (a.start)
        outside = 1;

      box = _giza_line_box (&a, &b, radius);
      if (!_giza_boxes_overlap (&box, &hole->box, 0.))
        continue;
      holes->effort += hole->n;
      for (j = 0; j < hole->n; j++)
        {
          const giza_vertex_t *c = &outline[j], *d = j + 1 < hole->n ? c + 1 : outline;
          const giza_box_t side = _giza_line_box (c, d, TOUCH);

          if (_giza_boxes_overlap (&box, &side, 0.) && _giza_lines_meet (&a, &b, c, d, radius))
            return TOUCHING;
        }
    }

  if (inside)
    return outside ? TOUCHING : INSIDE;
  /* the hole can be in the middle of the shape */
  return shape->closed && _giza_is_in_outlines (shape->vertices, shape->n, outline)
    ? TOUCHING : APART;
}

/* Whether all that is seen of a shape is inside of a hole */
static int
_giza_is_inside (giza_holes_t *holes, const giza_shape_t *shape, const giza_hole_t *hole)
{
  const giza_box_t *box = &shape->box;
  giza_vertex_t corners[4] = {
    { box->x1, box->y1, 1 }, { box->x2, box->y1, 0 }, { box->x2, box->y2, 0 },
    { box->x1, box->y2, 0 }
  };
  const giza_shape_t rectangle = { corners, 4, 4, 1, 0., 0, *box };
  giza_box_t around;

  if (!_giza_box_is_inside (box, &hole->box))
    return 0;
  if (_giza_relate (holes, &rectangle, hole, box) == INSIDE)
    return 1;
  if (shape->anywhere)
    return 0;
  around = _giza_find_box (shape);
  return _giza_relate (holes, shape, hole, &around) == INSIDE;
}

/* The same for a hole and another one */
static int
_giza_hole_is_inside (giza_holes_t *holes, const giza_hole_t *hole,
                      const giza_hole_t *other)
{
  const giza_shape_t shape = {
    &holes->outlines.vertices[hole->first], hole->n, hole->n, 1, 0., 0, hole->box
  };

  return _giza_is_inside (holes, &shape, other);
}

/*************************************************************
 *
 *  Outlines of holes
 *
 *************************************************************/

/* A side of an outline, and where it is along the direction in which they are sorted */
typedef struct
{
  double from, to;
  int first;               /* the vertex that it starts at */
} giza_side_t;

static int
_giza_compare_sides (const void *a, const void *b)
{
  const double from_a = ((const giza_side_t *) a)->from;
  const double from_b = ((const giza_side_t *) b)->from;

  return (from_a > from_b) - (from_a < from_b);
}

/* Whether an outline crosses or touches itself, or cannot be looked at for lack of
 * memory or time. Sides are compared if they are next to each other in x or y, whichever
 * leaves less to do. */
static int
_giza_crosses_itself (giza_holes_t *holes, const giza_vertex_t *vertices, int n)
{
  double width = 0., height = 0.;
  giza_box_t box = emptyBox;
  giza_side_t *sides;
  int i, j, crosses = 0, by_x;

  for (i = 0; i < n; i++)
    {
      const giza_vertex_t *a = &vertices[i], *b = &vertices[(i + 1) % n];
      const giza_vertex_t *c = &vertices[(i + 2) % n];
      const giza_box_t point = { a->x, a->y, a->x, a->y };

      _giza_extend_box (&box, &point);
      width += fabs (b->x - a->x);
      height += fabs (b->y - a->y);
      /* it goes back along the same line */
      if (_giza_side (a, b, c) == 0.
          && (b->x - a->x) * (c->x - b->x) + (b->y - a->y) * (c->y - b->y) < 0.)
        return 1;
    }

  sides = malloc ((size_t) n * sizeof (*sides));
  if (!sides)
    return 1;
  by_x = width * (box.y2 - box.y1) < height * (box.x2 - box.x1);
  for (i = 0; i < n; i++)
    {
      const giza_vertex_t *a = &vertices[i], *b = &vertices[(i + 1) % n];

      sides[i].from = by_x ? MIN (a->x, b->x) : MIN (a->y, b->y);
      sides[i].to = by_x ? MAX (a->x, b->x) : MAX (a->y, b->y);
      sides[i].first = i;
    }
  qsort (sides, (size_t) n, sizeof (*sides), _giza_compare_sides);

  for (i = 0; i < n && !crosses; i++)
    {
      for (j = i + 1; j < n && sides[j].from <= sides[i].to + TOUCH && !crosses; j++)
        {
          const int a = sides[i].first, b = sides[j].first;

          /* sides that follow each other share a vertex */
          if (a != (b + 1) % n && b != (a + 1) % n)
            crosses = _giza_lines_meet (&vertices[a], &vertices[(a + 1) % n], &vertices[b],
                                        &vertices[(b + 1) % n], 0.);
        }
      holes->effort += j - i;
      crosses |= _giza_takes_too_long (holes);
    }
  free (sides);
  return crosses;
}

/* Keeps the part of an outline that is on one side of a line, where x * a + y * b is not
 * more than limit. What is cut off is replaced by a line back and forth along the limit
 * if there are several parts, which has no area. */
static void
_giza_cut_outline (giza_shape_t *from, giza_shape_t *to, double a, double b, double limit)
{
  int i;

  to->n = 0;
  for (i = 0; i < from->n; i++)
    {
      const giza_vertex_t *p = &from->vertices[i], *q = &from->vertices[(i + 1) % from->n];
      const double beyond_p = p->x * a + p->y * b - limit;
      const double beyond_q = q->x * a + q->y * b - limit;

      if (beyond_p <= 0.)
        _giza_add_vertex (to, p->x, p->y, to->n == 0);
      if ((beyond_p < 0. && beyond_q > 0.) || (beyond_p > 0. && beyond_q < 0.))
        {
          const double t = beyond_p / (beyond_p - beyond_q);

          _giza_add_vertex (to, p->x + t * (q->x - p->x), p->y + t * (q->y - p->y), to->n == 0);
        }
    }
  to->anywhere |= from->anywhere;
}

/* Turns a path into the outline of the area that it has inside of a clip. The outline has
 * no vertices if the path is not that of one area with an outline that does not cross
 * itself, or if none of it is in the clip. It is anywhere if there was no memory. */
static void
_giza_find_outline (giza_holes_t *holes, const cairo_path_t *path, const giza_box_t *clip,
                    giza_shape_t *outline)
{
  giza_shape_t rest;
  giza_box_t box;
  int i, n = 0, parts = 0;

  outline->n = 0;
  _giza_add_lines (outline, path);
  if (outline->anywhere)
    return;

  /* each point is there once */
  for (i = 0; i < outline->n; i++)
    {
      const giza_vertex_t vertex = outline->vertices[i];

      parts += vertex.start;
      if (n == 0 || vertex.x != outline->vertices[n - 1].x
          || vertex.y != outline->vertices[n - 1].y)
        outline->vertices[n++] = vertex;
    }
  while (n > 1 && outline->vertices[n - 1].x == outline->vertices[0].x
         && outline->vertices[n - 1].y == outline->vertices[0].y)
    n--;
  outline->n = n;
  if (parts != 1 || n < 3 || _giza_crosses_itself (holes, outline->vertices, n))
    {
      outline->n = 0;
      return;
    }

  box = _giza_find_box (outline);
  if (box.x1 < clip->x1 || box.y1 < clip->y1 || box.x2 > clip->x2 || box.y2 > clip->y2)
    {
      memset (&rest, 0, sizeof (rest));
      _giza_cut_outline (outline, &rest, -1., 0., -clip->x1);
      _giza_cut_outline (&rest, outline, 1., 0., clip->x2);
      _giza_cut_outline (outline, &rest, 0., -1., -clip->y1);
      _giza_cut_outline (&rest, outline, 0., 1., clip->y2);
      free (rest.vertices);
      box = _giza_find_box (outline);
    }
  if (box.x1 >= box.x2 || box.y1 >= box.y2)
    outline->n = 0;
}

/*************************************************************
 *
 *  The tree
 *
 *************************************************************/

/* A place on the page as a number. Places whose numbers are close are close to each
 * other: the bits of x and y take turns. */
static uint32_t
_giza_place_number (const giza_box_t *box, const giza_box_t *all)
{
  const double width = MAX (all->x2 - all->x1, SLACK), height = MAX (all->y2 - all->y1, SLACK);
  const uint32_t x = (uint32_t) (65535. * (0.5 * (box->x1 + box->x2) - all->x1) / width);
  const uint32_t y = (uint32_t) (65535. * (0.5 * (box->y1 + box->y2) - all->y1) / height);
  uint32_t number = 0;
  int bit;

  for (bit = 0; bit < 16; bit++)
    number |= (x >> bit & 1u) << (2 * bit) | (y >> bit & 1u) << (2 * bit + 1);
  return number;
}

typedef struct
{
  uint32_t number;
  int hole;
} giza_place_t;

static int
_giza_compare_places (const void *a, const void *b)
{
  const giza_place_t *p = a, *q = b;

  if (p->number != q->number)
    return p->number < q->number ? -1 : 1;
  return (p->hole > q->hole) - (p->hole < q->hole);
}

/* Makes the tree, in which no hole applies yet. Returns 0 if there is no memory. */
static int
_giza_plant_tree (giza_holes_t *holes)
{
  giza_place_t *places = malloc ((size_t) holes->n * sizeof (*places));
  giza_box_t all = emptyBox;
  int i;

  for (holes->nleaves = 1; holes->nleaves < holes->n; holes->nleaves *= 2)
    ;
  holes->tree = malloc (2 * (size_t) holes->nleaves * sizeof (*holes->tree));
  holes->leaves = malloc ((size_t) holes->n * sizeof (*holes->leaves));
  if (!places || !holes->tree || !holes->leaves)
    {
      free (places);
      return 0;
    }

  for (i = 0; i < holes->n; i++)
    _giza_extend_box (&all, &holes->holes[i].box);
  for (i = 0; i < holes->n; i++)
    {
      places[i].number = _giza_place_number (&holes->holes[i].box, &all);
      places[i].hole = i;
    }
  qsort (places, (size_t) holes->n, sizeof (*places), _giza_compare_places);
  for (i = 0; i < holes->n; i++)
    {
      holes->leaves[i] = places[i].hole;
      holes->holes[places[i].hole].leaf = holes->nleaves + i;
    }
  for (i = 0; i < 2 * holes->nleaves; i++)
    holes->tree[i] = emptyBox;
  free (places);
  return 1;
}

/* Lets a hole apply or not */
static void
_giza_use_hole (giza_holes_t *holes, const giza_hole_t *hole, int use)
{
  giza_box_t *tree = holes->tree;
  int node = hole->leaf;

  tree[node] = use ? hole->box : emptyBox;
  while (node > 1)
    {
      node /= 2;
      tree[node] = tree[2 * node];
      _giza_extend_box (&tree[node], &tree[2 * node + 1]);
    }
}

/* Finds the holes that apply and whose boxes touch the given one, and returns their
 * number */
static int
_giza_search_holes (giza_holes_t *holes, const giza_box_t *box, int *found)
{
  /* on each level one node waits while the other one is looked at */
  int waiting[8 * sizeof (int)], nwaiting = 0, n = 0;

  waiting[nwaiting++] = 1;
  while (nwaiting > 0)
    {
      const int node = waiting[--nwaiting];

      if (!_giza_boxes_overlap (&holes->tree[node], box, 0.))
        continue;
      if (node >= holes->nleaves)
        found[n++] = holes->leaves[node - holes->nleaves];
      else
        {
          waiting[nwaiting++] = 2 * node + 1;
          waiting[nwaiting++] = 2 * node;
        }
    }
  holes->effort += n;
  return n;
}

/*************************************************************
 *
 *  The holes of a list
 *
 *************************************************************/

/* Whether what is drawn with a pen looks like paper, and is meant to */
static int
_giza_is_paper (const giza_step_pen_t *pen)
{
  return pen->colour_index == GIZA_BACKGROUND_COLOUR && pen->op == CAIRO_OPERATOR_OVER
    && pen->colour[0] == 1. && pen->colour[1] == 1. && pen->colour[2] == 1.
    && pen->colour[3] == 1.;
}

/**
 * Whether a step clears the page and leaves it without ink, if the list has holes
 */
int
_giza_is_blank_clear (const giza_step_t *step)
{
  return step->kind == GIZA_STEP_CLEAR && _giza_is_paper (step->pen);
}

/* Adds a hole without an outline, or returns NULL if there is no memory */
static giza_hole_t *
_giza_new_hole (giza_holes_t *holes, int step, int *size)
{
  giza_hole_t *hole;

  if (holes->n == *size)
    {
      *size = *size > 0 ? 2 * *size : 16;
      hole = realloc (holes->holes, (size_t) *size * sizeof (*hole));
      if (!hole)
        return NULL;
      holes->holes = hole;
    }
  hole = &holes->holes[holes->n++];
  memset (hole, 0, sizeof (*hole));
  hole->step = step;
  hole->clip = -1;
  return hole;
}

/* Adds the hole that a step leaves, if it does. Returns 0 if there is no memory. */
static int
_giza_add_hole (giza_holes_t *holes, int step, int *size)
{
  const giza_step_t *fill = &holes->drawing->steps[step];
  giza_shape_t *outline = &holes->shape;
  giza_hole_t *hole;
  int i;

  if (fill->kind != GIZA_STEP_FILL || !_giza_is_paper (fill->pen))
    return 1;
  outline->anywhere = 0;
  _giza_find_outline (holes, &fill->path->cairo, &fill->pen->clip, outline);
  if (outline->anywhere)
    return 0;
  if (outline->n == 0)
    return 1;

  hole = _giza_new_hole (holes, step, size);
  if (!hole)
    return 0;
  hole->first = holes->outlines.n;
  hole->n = outline->n;
  hole->box = _giza_find_box (outline);
  for (i = 0; i < outline->n; i++)
    _giza_add_vertex (&holes->outlines, outline->vertices[i].x, outline->vertices[i].y,
                      i == 0);
  return !holes->outlines.anywhere;
}

/* The holes of a list, of which none applies yet, or NULL if it has none or if there is no
 * memory for all of them */
static giza_holes_t *
_giza_find_holes (const giza_drawing_t *drawing)
{
  giza_holes_t *holes = calloc (1, sizeof (*holes));
  int i, size = 0, good = holes != NULL;

  if (!holes)
    return NULL;

  holes->drawing = drawing;
  for (i = 0; i < drawing->nsteps && good; i++)
    good = _giza_add_hole (holes, i, &size);
  if (good && holes->n > 0)
    {
      holes->found = malloc ((size_t) holes->n * sizeof (*holes->found));
      holes->near = malloc ((size_t) holes->n * sizeof (*holes->near));
      good = holes->found && holes->near && _giza_plant_tree (holes);
    }
  if (!good || holes->n == 0)
    {
      _giza_holes_destroy (holes);
      return NULL;
    }
  return holes;
}

/**
 * Frees some holes, which can be NULL
 */
void
_giza_holes_destroy (giza_holes_t *holes)
{
  if (!holes)
    return;

  cairo_scaled_font_destroy (holes->font);
  free (holes->shape.vertices);
  free (holes->outlines.vertices);
  free (holes->holes);
  free (holes->tree);
  free (holes->leaves);
  free (holes->found);
  free (holes->near);
  free (holes);
}

/* Chooses the holes that are cut out of the step whose shape has been found: those that
 * apply and that it touches, but not one that is inside of another, unless it takes too long
 * to find that out. Returns their number, and leaves them in holes->found. They are no longer
 * marked as cut out after _giza_forget_cuts. */
static int
_giza_choose_cuts (giza_holes_t *holes)
{
  const giza_shape_t *shape = &holes->shape;
  const int nfound = _giza_search_holes (holes, &shape->box, holes->found);
  int i, j, n = 0, ncuts = 0;

  for (i = 0; i < nfound; i++)
    {
      giza_hole_t *hole = &holes->holes[holes->found[i]];

      if (!hole->painted
          && (shape->anywhere || _giza_relate (holes, shape, hole, NULL) != APART))
        {
          hole->cut = 1;
          holes->found[n++] = holes->found[i];
        }
    }

  for (i = 0; i < n && !_giza_takes_too_long (holes); i++)
    {
      giza_hole_t *hole = &holes->holes[holes->found[i]];
      const int nnear = _giza_search_holes (holes, &hole->box, holes->near);

      for (j = 0; j < nnear && hole->cut; j++)
        {
          const giza_hole_t *other = &holes->holes[holes->near[j]];

          if (other != hole && other->cut && _giza_hole_is_inside (holes, hole, other))
            hole->cut = 0;
        }
      if (hole->cut)
        holes->found[ncuts++] = holes->found[i];
    }
  for (; i < n; i++)
    holes->found[ncuts++] = holes->found[i];
  return ncuts;
}

static void
_giza_forget_cuts (giza_holes_t *holes, int ncuts)
{
  int i;

  for (i = 0; i < ncuts; i++)
    {
      holes->holes[holes->found[i]].cut = 0;
      holes->holes[holes->found[i]].clip = -1;
    }
}

/*************************************************************
 *
 *  Drawing
 *
 *************************************************************/

/**
 * The holes to leave when the steps of a list are drawn, beginning with the first, or NULL
 * if they are painted: if there are none, or no memory for them
 */
giza_holes_t *
_giza_holes_create (const giza_drawing_t *drawing)
{
  giza_holes_t *holes = _giza_find_holes (drawing);
  int i;

  for (i = 0; holes && i < holes->n; i++)
    _giza_use_hole (holes, &holes->holes[i], 1);
  return holes;
}

/**
 * Goes on to the next step, and returns whether it is a hole and so is not drawn. It does
 * not apply to that step and to those after it. None is a hole any more once they have taken
 * too long.
 */
int
_giza_holes_pass (giza_holes_t *holes, int step)
{
  giza_hole_t *hole;

  while (holes->next < holes->n && holes->holes[holes->next].step < step)
    _giza_use_hole (holes, &holes->holes[holes->next++], 0);
  if (holes->next == holes->n || holes->holes[holes->next].step != step)
    return 0;

  hole = &holes->holes[holes->next++];
  _giza_use_hole (holes, hole, 0);
  return !hole->painted && !_giza_takes_too_long (holes);
}

/* Gives each of the holes that are cut out of a step the number of a clip, so that the
 * boxes of those in the same clip do not overlap, and returns how many clips there are.
 * A hole for which there is no clip left, or whose outline has been written too often, is
 * painted when its own step is drawn. If there is any new one of these the result is -1. */
static int
_giza_number_clips (giza_holes_t *holes, int ncuts)
{
  int i, j, nclips = 0, refused = 0;

  for (i = 0; i < ncuts; i++)
    {
      giza_hole_t *hole = &holes->holes[holes->found[i]];
      const int nnear = _giza_search_holes (holes, &hole->box, holes->near);
      unsigned int taken = 0;
      int clip = 0;

      for (j = 0; j < nnear; j++)
        {
          const giza_hole_t *other = &holes->holes[holes->near[j]];

          if (other->clip >= 0 && _giza_boxes_overlap (&hole->box, &other->box, SLACK))
            taken |= 1u << other->clip;
        }
      while (clip < MAX_CLIPS && taken >> clip & 1u)
        clip++;
      if (clip < MAX_CLIPS
          && (hole->n <= MANY_VERTICES || hole->uses <= MAX_WRITTEN / hole->n))
        {
          hole->clip = clip;
          nclips = MAX (nclips, clip + 1);
        }
      else
        {
          hole->painted = 1;
          refused = 1;
        }
    }
  return refused ? -1 : nclips;
}

/* Adds an outline to the path of a context */
static void
_giza_trace_hole (const giza_holes_t *holes, const giza_hole_t *hole, cairo_t *context)
{
  const giza_vertex_t *vertices = &holes->outlines.vertices[hole->first];
  int i;

  cairo_move_to (context, vertices[0].x, vertices[0].y);
  for (i = 1; i < hole->n; i++)
    cairo_line_to (context, vertices[i].x, vertices[i].y);
  cairo_close_path (context);
}

/**
 * Restricts drawing with a context to what is not in the holes that later steps leave in
 * the given one, which is that of the last call of _giza_holes_pass. The path is not kept.
 *
 * Each clip is what is between a large rectangle and the outlines of some holes by the
 * rule that a point is in an area if a line from it to the outside crosses an odd number
 * of outlines. So these must not overlap.
 *
 * Where a later hole is cut out of one that is painted, the paint does not hide the step.
 * So if a hole that was chosen has to be painted, the choice is made again without it, as
 * others may have been left out because they are inside of it.
 */
void
_giza_holes_clip (giza_holes_t *holes, int step, cairo_t *context)
{
  const cairo_fill_rule_t old_rule = cairo_get_fill_rule (context);
  int i, clip, ncuts, nclips;

  if (holes->next == holes->n || _giza_takes_too_long (holes))
    return;

  _giza_find_shape (holes, &holes->drawing->steps[step]);
  ncuts = _giza_choose_cuts (holes);
  while ((nclips = _giza_number_clips (holes, ncuts)) < 0)
    {
      _giza_forget_cuts (holes, ncuts);
      ncuts = _giza_choose_cuts (holes);
    }
  /* all holes are painted from here on, so this step needs none of them either */
  if (_giza_takes_too_long (holes))
    return;

  cairo_set_fill_rule (context, CAIRO_FILL_RULE_EVEN_ODD);
  for (clip = 0; clip < nclips; clip++)
    {
      giza_box_t box = holes->drawing->steps[step].pen->clip;

      cairo_new_path (context);
      for (i = 0; i < ncuts; i++)
        {
          giza_hole_t *hole = &holes->holes[holes->found[i]];

          if (hole->clip == clip)
            {
              _giza_extend_box (&box, &hole->box);
              _giza_trace_hole (holes, hole, context);
              hole->uses++;
              holes->effort += EFFORT_TO_WRITE * hole->n;
            }
        }
      cairo_rectangle (context, box.x1 - FAR, box.y1 - FAR, box.x2 - box.x1 + 2. * FAR,
                       box.y2 - box.y1 + 2. * FAR);
      cairo_clip (context);
    }
  cairo_set_fill_rule (context, old_rule);
  _giza_forget_cuts (holes, ncuts);
}

/*************************************************************
 *
 *  Removing steps
 *
 *************************************************************/

/* Whether a step covers all that is under it, but for the pixels at its edges */
static int
_giza_is_opaque (const giza_step_t *step)
{
  if (step->pen->op != CAIRO_OPERATOR_OVER)
    return 0;
  if (step->kind == GIZA_STEP_IMAGE)
    return _giza_image_is_opaque (step->image->pixels);
  return step->pen->colour[3] == 1.;
}

/* A number for some bytes, together with one for what was before them. That of different
 * bytes is different in all but a few cases. */
static uint64_t
_giza_hash (uint64_t hash, const void *data, size_t size)
{
  const unsigned char *bytes = data;

  while (size > 0)
    {
      const size_t n = MIN (size, sizeof (uint64_t));
      uint64_t word = 0;

      memcpy (&word, bytes, n);
      hash = (hash ^ word) * UINT64_C (0x9E3779B97F4A7C15);
      hash ^= hash >> 32;
      bytes += n;
      size -= n;
    }
  return hash;
}

static uint64_t
_giza_hash_path (uint64_t hash, const giza_step_path_t *path)
{
  const cairo_path_data_t *data = path->cairo.data;
  int i, j;

  for (i = 0; i < path->cairo.num_data; i += data[i].header.length)
    for (j = 1; j < data[i].header.length; j++)
      hash = _giza_hash (hash, &data[i + j].point, sizeof (data[i + j].point));
  return hash;
}

/* A number that is the same for two steps if they are the same */
static uint64_t
_giza_hash_step (const giza_step_t *step)
{
  uint64_t hash = _giza_hash (0, &step->kind, sizeof (step->kind));

  hash = _giza_hash (hash, step->pen->colour, sizeof (step->pen->colour));
  if (step->path)
    hash = _giza_hash_path (hash, step->path);
  if (step->npieces > 0)
    {
      hash = _giza_hash (hash, step->text, _giza_text_size (step));
      hash = _giza_hash (hash, &step->pieces[0].x, sizeof (step->pieces[0].x));
      hash = _giza_hash (hash, &step->pieces[0].y, sizeof (step->pieces[0].y));
    }
  if (step->image)
    {
      cairo_surface_t *pixels = step->image->pixels;
      const int width = cairo_image_surface_get_width (pixels);
      int y;

      for (y = 0; y < cairo_image_surface_get_height (pixels); y++)
        hash = _giza_hash (hash, cairo_image_surface_get_data (pixels)
                           + y * cairo_image_surface_get_stride (pixels), 4 * (size_t) width);
    }
  return hash;
}

typedef struct
{
  uint64_t hash;
  int step;
} giza_hashed_step_t;

static int
_giza_compare_hashes (const void *a, const void *b)
{
  const giza_hashed_step_t *p = a, *q = b;

  if (p->hash != q->hash)
    return p->hash < q->hash ? -1 : 1;
  return (p->step > q->step) - (p->step < q->step);
}

/* Marks the steps that are covered by a later one, which is the same and opaque. Without
 * memory to find them they stay. */
static void
_giza_mark_repeated (const giza_drawing_t *drawing, char *hidden)
{
  const giza_step_t *steps = drawing->steps;
  const int n = drawing->nsteps;
  giza_hashed_step_t *hashed = malloc ((size_t) n * sizeof (*hashed));
  int i, j;

  if (!hashed)
    return;

  for (i = 0; i < n; i++)
    {
      hashed[i].hash = _giza_hash_step (&steps[i]);
      hashed[i].step = i;
    }
  qsort (hashed, (size_t) n, sizeof (*hashed), _giza_compare_hashes);
  for (i = 0; i < n; i++)
    for (j = i + 1; j < n && hashed[j].hash == hashed[i].hash; j++)
      if (_giza_same_step (&steps[hashed[i].step], &steps[hashed[j].step]))
        {
          hidden[hashed[i].step] = (char) _giza_is_opaque (&steps[hashed[i].step]);
          break;
        }
  free (hashed);
}

/* Whether a step, whose shape has been found, is hidden by one of the holes that apply. An
 * area is hidden by one that was filled in the same way, for which its shape, which allows
 * for its curves, is too large. */
static int
_giza_is_hidden (giza_holes_t *holes, const giza_step_t *step)
{
  const giza_box_t *box = &holes->shape.box;
  int i, n;

  if (box->x1 > box->x2 || box->y1 > box->y2)
    return 1;

  n = _giza_search_holes (holes, box, holes->found);
  for (i = 0; i < n; i++)
    {
      const giza_hole_t *hole = &holes->holes[holes->found[i]];

      if (_giza_is_inside (holes, &holes->shape, hole)
          || (step->kind == GIZA_STEP_FILL
              && _giza_same_area (step, &holes->drawing->steps[hole->step])))
        return 1;
    }
  return 0;
}

/* Marks the steps that are not seen because of the holes. A clear that leaves the page
 * blank stays, as it says that the page was drawn on, and needs no holes. From the last
 * step to the first those holes apply that are after a step, except the ones that are in
 * a later one. A hole is marked until a step before it turns out to need it. If this takes
 * too long none is marked, as a step that was not looked at can need it. */
static void
_giza_mark_hidden (giza_holes_t *holes, char *hidden)
{
  const giza_drawing_t *drawing = holes->drawing;
  int i, j, last = holes->n - 1;

  for (i = drawing->nsteps - 1; i >= 0 && !_giza_takes_too_long (holes); i--)
    if (last >= 0 && holes->holes[last].step == i)
      {
        const giza_hole_t *hole = &holes->holes[last--];
        const int n = _giza_search_holes (holes, &hole->box, holes->found);
        int inside = 0;

        for (j = 0; j < n && !inside; j++)
          inside = _giza_hole_is_inside (holes, hole, &holes->holes[holes->found[j]]);
        if (!inside)
          _giza_use_hole (holes, hole, 1);
        hidden[i] = 1;
      }
    else if (!hidden[i] && !_giza_is_blank_clear (&drawing->steps[i]))
      {
        _giza_find_shape (holes, &drawing->steps[i]);
        hidden[i] = (char) _giza_is_hidden (holes, &drawing->steps[i]);
        if (!hidden[i])
          {
            const int ncuts = _giza_choose_cuts (holes);

            for (j = 0; j < ncuts; j++)
              hidden[holes->holes[holes->found[j]].step] = 0;
            _giza_forget_cuts (holes, ncuts);
          }
      }

  for (i = 0; i < holes->n && _giza_takes_too_long (holes); i++)
    hidden[holes->holes[i].step] = 0;
}

/* Removes the steps that are marked, and returns their number */
static int
_giza_remove_marked (giza_drawing_t *drawing, const char *hidden)
{
  int i, n = 0, removed;

  if (hidden[drawing->nsteps - 1])
    drawing->dash = GIZA_NO_DASH;
  for (i = 0; i < drawing->nsteps; i++)
    if (hidden[i])
      _giza_clear_step (&drawing->steps[i]);
    else
      drawing->steps[n++] = drawing->steps[i];
  removed = drawing->nsteps - n;
  drawing->nsteps = n;
  return removed;
}

/**
 * Removes the steps of a list with holes that cannot be seen, and returns their number.
 * The page looks the same without them, but if some holes take too much, others of them
 * can be the ones that are painted. The steps are
 *  - what is before a clear,
 *  - a step if all of its ink is inside of one later hole, or outside of its own clip,
 *  - a step if a later one is the same and opaque,
 *  - a hole that no step before it needs.
 * Without memory or time to find them they stay. A list without holes is not changed.
 */
int
_giza_drawing_prune (giza_drawing_t *drawing)
{
  giza_holes_t *holes;
  char *hidden;
  int i, removed;

  if (!drawing->holes || drawing->nsteps == 0)
    return 0;

  removed = _giza_drop_erased (drawing);
  hidden = calloc ((size_t) drawing->nsteps, sizeof (*hidden));
  if (!hidden)
    return removed;

  _giza_mark_repeated (drawing, hidden);
  holes = _giza_find_holes (drawing);
  if (holes)
    _giza_mark_hidden (holes, hidden);
  for (i = 0; holes && i < holes->n; i++)
    drawing->hole_removed |= hidden[holes->holes[i].step];
  _giza_holes_destroy (holes);

  removed += _giza_remove_marked (drawing, hidden);
  free (hidden);
  return removed;
}

/*************************************************************
 *
 *  Steps under later ones, in a list without holes
 *
 *************************************************************/

/* Whether a shape is a rectangle whose sides are those of the page */
static int
_giza_is_rectangle (const giza_shape_t *shape)
{
  const giza_vertex_t *v = shape->vertices;
  int i;

  if (shape->anywhere || shape->radius > 0. || shape->n < 4 || shape->n > 5
      || (shape->n == 5 && (v[4].x != v[0].x || v[4].y != v[0].y)))
    return 0;
  for (i = 1; i < shape->n; i++)
    if (v[i].start)
      return 0;
  return (v[0].x == v[1].x && v[1].y == v[2].y && v[2].x == v[3].x && v[3].y == v[0].y)
    || (v[0].y == v[1].y && v[1].x == v[2].x && v[2].y == v[3].y && v[3].x == v[0].x);
}

/* Whether nothing is seen of what is in the box of a step before it. The shape is that of the
 * step. */
static int
_giza_is_cover (const giza_step_t *step, const giza_shape_t *shape)
{
  if (step->kind == GIZA_STEP_FILL)
    return _giza_is_opaque (step) && _giza_is_rectangle (shape);
  if (step->kind != GIZA_STEP_IMAGE)
    return 0;
  /* an image that goes on beside its pixels fills the clip, and one whose pixels are blended
   * with what is beside them is transparent there */
  if (step->image->extend == CAIRO_EXTEND_NONE
      && (step->image->filter != CAIRO_FILTER_NEAREST || !_giza_is_rectangle (shape)))
    return 0;
  return _giza_is_opaque (step);
}

/* The steps of a list that cover others, of which none applies yet, or NULL if there are none
 * or if there is no memory. They are holes without an outline, but only with a box. */
static giza_holes_t *
_giza_find_covers (const giza_drawing_t *drawing)
{
  giza_holes_t *covers = calloc (1, sizeof (*covers));
  int i, size = 0, good = covers != NULL;

  if (good)
    covers->drawing = drawing;
  for (i = 0; i < drawing->nsteps && good; i++)
    {
      const giza_step_t *step = &drawing->steps[i];
      giza_hole_t *cover;

      if (step->kind != GIZA_STEP_FILL && step->kind != GIZA_STEP_IMAGE)
        continue;
      _giza_find_shape (covers, step);
      if (!_giza_is_cover (step, &covers->shape))
        continue;
      cover = _giza_new_hole (covers, i, &size);
      good = cover != NULL;
      if (cover)
        cover->box = covers->shape.box;
    }
  if (good && covers->n > 0 && _giza_plant_tree (covers))
    return covers;
  _giza_holes_destroy (covers);
  return NULL;
}

/* Whether a box is inside of a single one of the covers that apply. The box of a node has all
 * that is in those below it. */
static int
_giza_is_covered (giza_holes_t *covers, const giza_box_t *box)
{
  /* on each level one node waits while the other one is looked at */
  int waiting[8 * sizeof (int)], nwaiting = 0;

  waiting[nwaiting++] = 1;
  while (nwaiting > 0)
    {
      const int node = waiting[--nwaiting];

      covers->effort++;
      if (!_giza_box_is_inside (box, &covers->tree[node]))
        continue;
      if (node >= covers->nleaves)
        return 1;
      waiting[nwaiting++] = 2 * node + 1;
      waiting[nwaiting++] = 2 * node;
    }
  return 0;
}

/* The box that has to be covered so that nothing is seen of a step, whose shape has been found.
 * An area can end where the cover does, as if it is filled again: the pixels there show only a
 * part of what was under them, which nobody has drawn to be seen. */
static giza_box_t
_giza_box_to_cover (const giza_step_t *step, const giza_shape_t *shape)
{
  const double margin = step->kind == GIZA_STEP_FILL || step->kind == GIZA_STEP_IMAGE
    ? 0. : PIXEL;
  const giza_box_t box = {
    shape->box.x1 - margin, shape->box.y1 - margin, shape->box.x2 + margin,
    shape->box.y2 + margin
  };

  return box;
}

/**
 * Removes the steps of a list without holes that are under a later one, and returns their
 * number. That one stays. It is opaque, and an image or a rectangle that is filled, and all ink
 * of the step is under it: a line with its width, and text with the margin of its letters. Of
 * lines and text a pixel more has to be covered. The page looks the same without these steps,
 * but for a part of the color of the pixels at the edges of an area.
 *
 * Without memory or time to find them they stay. A list with holes is not changed.
 */
int
_giza_drawing_forget_covered (giza_drawing_t *drawing)
{
  giza_holes_t *covers = drawing->holes ? NULL : _giza_find_covers (drawing);
  char *hidden = covers ? calloc ((size_t) drawing->nsteps, sizeof (*hidden)) : NULL;
  const double most = NODES_OF_STEP * drawing->nsteps;
  int i, last, removed = 0;

  /* from the last step to the first those covers apply that are after a step, except the ones
   * that are themselves covered */
  for (i = drawing->nsteps - 1, last = hidden ? covers->n - 1 : -1;
       hidden && i >= 0 && covers->effort < most; i--)
    {
      const giza_step_t *step = &drawing->steps[i];

      if (step->kind != GIZA_STEP_CLEAR)
        {
          giza_box_t box;

          _giza_find_shape (covers, step);
          box = _giza_box_to_cover (step, &covers->shape);
          hidden[i] = (char) _giza_is_covered (covers, &box);
        }
      if (last >= 0 && covers->holes[last].step == i)
        {
          if (!hidden[i])
            _giza_use_hole (covers, &covers->holes[last], 1);
          last--;
        }
    }
  if (hidden)
    removed = _giza_remove_marked (drawing, hidden);
  free (hidden);
  _giza_holes_destroy (covers);
  return removed;
}
