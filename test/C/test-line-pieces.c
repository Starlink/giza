/* giza - a scientific plotting library built on cairo
 *
 * Lines that are drawn piece by piece on PGPLOT's pages: the dashes go on from one
 * piece to the next, until the line style is set again, and in a list of steps the
 * pieces are one line.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"

#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>
#include <time.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-line-pieces.dir"

/* The points of the curves, and the corners of a histogram with as many bins */
#define NPOINTS 1000
#define NCORNERS (2 * NPOINTS)

#define MAX_GAPS 200

/* The most pieces of a line that become one step */
#define MAX_JOINED 1000

/* Seconds that a line of NPIECES pieces can take */
#define NPIECES 200000
#define TIME_LIMIT 5.

/* The gaps that are seen along a line. Distances are measured along the part of it
 * that is in the viewport, in the units of the device. */
typedef struct
{
  int n;
  double start[MAX_GAPS], end[MAX_GAPS];
  double length;     /* of the line */
  double tolerance;  /* of the places */
} gaps_t;

typedef void (*draw_t) (int n, const float *x, const float *y);

static float curve_x[NPOINTS], curve_y[NPOINTS];

/* Open a device with a window from 0 to 1 in the middle of the page. The dashes and
 * gaps have the same length, and the line is wide enough to cover the middle of a pixel
 * of a PNG file wherever it is. */
static void
open_device (const char *device)
{
  CHECK (cpgopen (device) > 0);
  if (!Dev[id].page.raster)
    cpgpap (4.f, 0.75f);
  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
  cpgswin (0.f, 1.f, 0.f, 1.f);
  cpgsls (2);
  cpgslw (4);
}

/* The length of a dash or gap, as in grsls.f and grlin1.f */
static double
dash_length (void)
{
  return 10. * Dev[id].height / 1000. * sqrt (Dev[id].lw);
}

static void
draw_whole (int n, const float *x, const float *y)
{
  cpgline (n, x, y);
}

static void
draw_pieces (int n, const float *x, const float *y)
{
  int i;

  cpgmove (x[0], y[0]);
  for (i = 1; i < n; i++)
    cpgdraw (x[i], y[i]);
}

/* What is on the current page, on a clear image with as many pixels as cairo has
 * units on the page, so that nothing is scaled. The caller frees it. */
static cairo_surface_t *
make_image (double *scale)
{
  cairo_surface_t *image;
  cairo_t *context;
  double y_scale;

  *scale = 1.;
  if (Dev[id].page.raster)
    {
      cairo_surface_flush (Dev[id].surface);
      return cairo_surface_reference (Dev[id].surface);
    }

  cairo_surface_get_device_scale (Dev[id].surface, scale, &y_scale);
  image = cairo_image_surface_create (CAIRO_FORMAT_ARGB32,
                                      (int) ceil (*scale * Dev[id].width),
                                      (int) ceil (*scale * Dev[id].height));
  context = cairo_create (image);
  cairo_scale (context, *scale, *scale);
  if (Dev[id].drawing)
    _giza_drawing_replay (Dev[id].drawing, context);
  else
    {
      cairo_set_source_surface (context, Dev[id].surface, 0., 0.);
      cairo_paint (context);
    }
  CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
  cairo_destroy (context);
  cairo_surface_flush (image);
  return image;
}

/* Whether a line is at a point. After PGERAS the page is white, and the lines are black
 * or red. */
static int
is_drawn (cairo_surface_t *image, double x, double y)
{
  const int column = (int) floor (x), row = (int) floor (y);
  const unsigned char *data = cairo_image_surface_get_data (image);
  uint32_t pixel, corner;

  if (column < 0 || column >= cairo_image_surface_get_width (image) || row < 0
      || row >= cairo_image_surface_get_height (image))
    return 0;
  memcpy (&corner, data, sizeof (corner));
  memcpy (&pixel, data + row * cairo_image_surface_get_stride (image) + 4 * column,
          sizeof (pixel));
  return corner >> 24 == 0 ? pixel >> 24 > 127 : (pixel >> 8 & 255) < 128;
}

/* Walk along a line on the current page and find the gaps in it, whose places are known
 * to a pixel and the given tolerance */
static gaps_t
find_gaps (int n, const float *x, const float *y, double tolerance)
{
  double scale, distance = 0.;
  cairo_surface_t *image = make_image (&scale);
  int i, j, drawn = 1;
  gaps_t gaps;

  memset (&gaps, 0, sizeof (gaps));
  gaps.tolerance = 1.3 / scale + tolerance;
  for (i = 1; i < n; i++)
    {
      double x1 = x[i - 1], y1 = y[i - 1], x2 = x[i], y2 = y[i], length;
      int nparts;

      cairo_matrix_transform_point (&Dev[id].Win.userCoords, &x1, &y1);
      cairo_matrix_transform_point (&Dev[id].Win.userCoords, &x2, &y2);
      length = hypot (x2 - x1, y2 - y1);
      nparts = (int) ceil (4. * scale * length);
      for (j = 0; j < nparts; j++)
        {
          const double t = (j + 0.5) / nparts;
          const double height = y[i - 1] + t * (y[i] - y[i - 1]);
          /* a pixel on the edge of the viewport is not drawn as the others are */
          const double margin = 1.5 / (scale * 0.8 * Dev[id].height);
          int now;

          if (height < 0. || height > 1.)
            continue;
          now = height < margin || height > 1. - margin ? drawn
            : is_drawn (image, scale * (x1 + t * (x2 - x1)), scale * (y1 + t * (y2 - y1)));
          if (now != drawn && gaps.n < MAX_GAPS)
            {
              if (now)
                gaps.end[gaps.n++] = distance;
              else
                gaps.start[gaps.n] = distance;
            }
          drawn = now;
          distance += length / nparts;
        }
    }
  if (!drawn && gaps.n < MAX_GAPS)
    gaps.end[gaps.n++] = distance;
  gaps.length = distance;
  cairo_surface_destroy (image);
  return gaps;
}

/* Whether the gaps of a line are where they have to be if it starts at a place in
 * the pattern. Dashes have round ends, which reach into the gaps. */
static int
gaps_are_right (const gaps_t *gaps, double place)
{
  const double dash = dash_length (), end = 0.5 * _giza_line_thickness (Dev[id].lw);
  double start;
  int i = 0;

  for (start = dash - place; start < gaps->length; start += 2. * dash)
    {
      const double first = MAX (0., start + end);
      const double last = MIN (gaps->length, start + dash - end);

      if (i < gaps->n && fabs (gaps->start[i] - first) < gaps->tolerance
          && fabs (gaps->end[i] - last) < gaps->tolerance)
        i++;
      /* what is left of a gap at the end of a line can be too short to be seen */
      else if (last - first > 2. * gaps->tolerance)
        return 0;
    }
  return i == gaps->n;
}

/* Report gaps in the wrong places, and carry on */
static void
compare_gaps (const char *device, const char *what, int n, const float *x, const float *y,
              double place, double tolerance)
{
  const gaps_t gaps = find_gaps (n, x, y, tolerance);

  if (!gaps_are_right (&gaps, place))
    {
      fprintf (stderr, "%s, %s: %d gaps in a line of %.0f units, the first from %.1f to"
               " %.1f, where a dash has %.1f and the line starts at %.1f\n", device, what,
               gaps.n, gaps.length, gaps.n ? gaps.start[0] : 0., gaps.n ? gaps.end[0] : 0.,
               dash_length (), place);
      failures++;
    }
}

static void
check_gaps (const char *device, const char *what, int n, const float *x, const float *y,
            double place)
{
  compare_gaps (device, what, n, x, y, place, 0.);
}

/* The round end of a dash covers more of a line that goes up in steps than of a straight
 * one, as it is further along the steps to the same point */
static void
check_gaps_of_steps (const char *device, const char *what, int n, const float *x,
                     const float *y, double place)
{
  compare_gaps (device, what, n, x, y, place,
                0.5 * (M_SQRT2 - 1.) * _giza_line_thickness (Dev[id].lw));
}

/* How far a line is in the pattern at its end, if it starts with a dash */
static double
place_after (int n, const float *x, const float *y)
{
  double length = 0.;
  int i;

  for (i = 1; i < n; i++)
    {
      double dx = x[i] - x[i - 1], dy = y[i] - y[i - 1];

      cairo_matrix_transform_distance (&Dev[id].Win.userCoords, &dx, &dy);
      length += hypot (dx, dy);
    }
  return fmod (length, 2. * dash_length ());
}

/* A point near the middle of the curve which is well inside a dash, so that it can be
 * seen whether the pattern goes on there or starts again */
static int
middle_of_curve (void)
{
  int i;

  for (i = NPOINTS / 2; i < NPOINTS; i++)
    if (fabs (place_after (i + 1, curve_x, curve_y) - 0.5 * dash_length ())
        < 0.1 * dash_length ())
      break;
  return i;
}

/* A curve has the same gaps if it is drawn in one piece or in many */
static void
check_curve (const char *device)
{
  static const draw_t ways[] = { draw_whole, draw_pieces };
  static const int widths[] = { 4, 9 };
  size_t i, j;

  for (i = 0; i < sizeof (ways) / sizeof (ways[0]); i++)
    for (j = 0; j < sizeof (widths) / sizeof (widths[0]); j++)
      {
        open_device (device);
        cpgslw (widths[j]);
        ways[i] (NPOINTS, curve_x, curve_y);
        check_gaps (device, i ? "PGDRAW" : "PGLINE", NPOINTS, curve_x, curve_y, 0.);
        cpgclos ();
      }
}

/* The same for the tops of the bins of a histogram */
static void
check_histogram (const char *device)
{
  float x[NCORNERS], y[NCORNERS], start[NPOINTS];
  int i;

  for (i = 0; i < NPOINTS; i++)
    {
      start[i] = 0.05f + 0.9f * (float) i / NPOINTS;
      x[2 * i] = start[i];
      x[2 * i + 1] = 0.05f + 0.9f * (float) (i + 1) / NPOINTS;
      y[2 * i] = y[2 * i + 1] = curve_y[i];
    }

  open_device (device);
  cpgbin (NPOINTS, start, curve_y, 0);
  check_gaps_of_steps (device, "PGBIN", NCORNERS, x, y, 0.);
  cpgclos ();

  open_device (device);
  draw_pieces (NCORNERS, x, y);
  check_gaps_of_steps (device, "steps with PGDRAW", NCORNERS, x, y, 0.);
  cpgclos ();
}

/* What can be done between two lines. None of it touches the curve. */

static const float map[4] = { 1.f, 2.f, 3.f, 4.f }, level = 2.5f, too_high = 9.f;
static const float place_of_map[6] = { 0.3f, 0.1f, 0.f, -0.02f, 0.f, 0.04f };
static const float corner_x[3] = { 0.4f, 0.6f, 0.5f }, corner_y[3] = { 0.02f, 0.02f, 0.1f };

static void
callback (int *visible, float *x, float *y, float *z)
{
  (void) visible;
  (void) x;
  (void) y;
  (void) z;
}

static void do_move (void) { cpgmove (0.1f, 0.9f); }
static void do_colour (void) { cpgsci (2); }
static void do_page (void) { cpgpage (); }
static void
do_paper (void)
{
  cpgpap ((float) Dev[id].page.width, (float) (Dev[id].page.height / Dev[id].page.width));
  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
}
static void do_height (void) { cpgsch (2.f); }
static void do_save (void) { cpgsave (); }
static void do_same_style (void) { cpgsls (2); }
static void do_other_style (void) { cpgsls (1); cpgsls (2); }
static void do_restore (void) { cpgsave (); cpgsls (4); cpgunsa (); }
static void do_text (void) { cpgptxt (0.5f, 0.05f, 0.f, 0.5f, "text"); }
static void do_blank_text (void) { cpgptxt (0.5f, 0.05f, 0.f, 0.5f, "  "); }
static void do_label (void) { cpgmtxt ("T", 1.f, 0.5f, 0.5f, "text"); }
static void do_symbol (void) { cpgpt1 (0.5f, 0.05f, 4); }
static void do_symbols (void) { cpgpt (3, corner_x, corner_y, 17); }
static void do_letter (void) { cpgpt1 (0.5f, 0.05f, 65); }
static void do_solid_symbol (void) { cpgpt1 (0.5f, 0.05f, -4); }
static void do_dot (void) { cpgpt1 (0.5f, 0.05f, -1); }
static void do_polygon (void) { cpgpoly (3, corner_x, corner_y); }
static void do_circle (void) { cpgcirc (0.5f, 0.05f, 0.03f); }
static void do_rectangle (void) { cpgrect (0.4f, 0.6f, 0.02f, 0.1f); }
static void do_erase (void) { cpgeras (); }
static void do_image (void) { cpgimag (map, 2, 2, 1, 2, 1, 2, 0.f, 9.f, place_of_map); }
static void do_gray (void) { cpggray (map, 2, 2, 1, 2, 1, 2, 9.f, 0.f, place_of_map); }
static void do_filled_contour (void) { cpgconf (map, 2, 2, 1, 2, 1, 2, 2.f, 3.f, place_of_map); }
/* the level is outside the map, as the lines would move the place in the pattern */
static void do_contour (void) { cpgcont (map, 2, 2, 1, 2, 1, 2, &too_high, 1, place_of_map); }
static void do_same_contour (void) { cpgcont (map, 2, 2, 1, 2, 1, 2, &too_high, -1, place_of_map); }
static void do_fast_contour (void) { cpgcons (map, 2, 2, 1, 2, 1, 2, &too_high, 1, place_of_map); }
static void do_labels (void) { cpgconl (map, 2, 2, 1, 2, 1, 2, too_high, place_of_map, "a", 20, 10); }
static void do_own_contour (void) { cpgconx (map, 2, 2, 1, 2, 1, 2, &level, 1, callback); }

typedef enum
{
  GOES_ON,
  STARTS_AGAIN,
  STARTS_AGAIN_ON_PNG  /* as pndriv.c has no polygons and markers */
} result_t;

static const struct
{
  const char *name;
  void (*act) (void);
  result_t result;
} actions[] = {
  { "a move of the pen", do_move, GOES_ON },
  { "a change of color", do_colour, GOES_ON },
  { "a new page", do_page, GOES_ON },
  { "a new size", do_paper, GOES_ON },
  { "a change of character height", do_height, GOES_ON },
  { "PGSAVE", do_save, GOES_ON },
  { "blank text", do_blank_text, GOES_ON },
  { "a dot", do_dot, GOES_ON },
  { "a filled rectangle", do_rectangle, GOES_ON },
  { "PGERAS", do_erase, GOES_ON },
  { "PGIMAG", do_image, GOES_ON },
  { "PGCONS", do_fast_contour, GOES_ON },
  { "the same style", do_same_style, STARTS_AGAIN },
  { "another style", do_other_style, STARTS_AGAIN },
  { "PGUNSA", do_restore, STARTS_AGAIN },
  { "PGPTXT", do_text, STARTS_AGAIN },
  { "PGMTXT", do_label, STARTS_AGAIN },
  { "a letter as a marker", do_letter, STARTS_AGAIN },
  { "a filled polygon as a marker", do_solid_symbol, STARTS_AGAIN },
  { "PGGRAY", do_gray, STARTS_AGAIN },
  { "PGCONT", do_contour, STARTS_AGAIN },
  { "PGCONT in the same style", do_same_contour, STARTS_AGAIN },
  { "PGCONL", do_labels, STARTS_AGAIN },
  { "PGCONX", do_own_contour, STARTS_AGAIN },
  { "a symbol", do_symbol, STARTS_AGAIN_ON_PNG },
  { "symbols", do_symbols, STARTS_AGAIN_ON_PNG },
  { "a filled polygon", do_polygon, STARTS_AGAIN_ON_PNG },
  { "a filled circle", do_circle, STARTS_AGAIN_ON_PNG },
  { "PGCONF", do_filled_contour, STARTS_AGAIN_ON_PNG },
};

/* Something is done between the two halves of the curve */
static void
check_actions (const char *device)
{
  size_t i;

  for (i = 0; i < sizeof (actions) / sizeof (actions[0]); i++)
    {
      int middle;
      double place;

      open_device (device);
      middle = middle_of_curve ();
      CHECK (middle < NPOINTS);
      place = place_after (middle + 1, curve_x, curve_y);
      if (actions[i].result == STARTS_AGAIN
          || (actions[i].result == STARTS_AGAIN_ON_PNG && Dev[id].page.raster))
        place = 0.;

      draw_pieces (middle + 1, curve_x, curve_y);
      actions[i].act ();
      draw_pieces (NPOINTS - middle, curve_x + middle, curve_y + middle);
      check_gaps (device, actions[i].name, NPOINTS - middle, curve_x + middle,
                  curve_y + middle, place);
      cpgclos ();
    }
}

/* In a thinner line the dashes are shorter. If the place is beyond the end of one, the
 * next ones start where they do in grlin1.f. */
static void
check_width (const char *device)
{
  /* the width of the second line and how far it is in the pattern if the first, of
   * width 9, ends at 0.8 of a dash, which has 3 times the length that it has in width 1 */
  static const struct
  {
    int width;
    double place;
  } lines[] = { { 9, 0.8 }, { 16, 0.6 }, { 4, 1.2 }, { 1, 0.4 } };
  size_t i;

  for (i = 0; i < sizeof (lines) / sizeof (lines[0]); i++)
    {
      float x[2] = { 0.1f, 0.f }, y[2] = { 0.2f, 0.2f };
      double dx = 1., dy = 0.;

      open_device (device);
      cpgslw (9);
      cairo_matrix_transform_distance (&Dev[id].Win.userCoords, &dx, &dy);
      x[1] = x[0] + (float) (2.8 * dash_length () / dx);
      cpgline (2, x, y);

      cpgslw (lines[i].width);
      x[0] = 0.1f;
      x[1] = 0.8f;
      y[0] = y[1] = 0.6f;
      cpgline (2, x, y);
      check_gaps (device, "after a change of width", 2, x, y, lines[i].place * dash_length ());
      cpgclos ();
    }
}

/* A line that leaves the viewport goes on where it left when it comes back */
static void
check_edge (const char *device)
{
  static const float corner[] = { 0.3f, 1.4f, 0.4f, -0.7f, 0.8f, 1.3f, 0.2f };
  float x[NPOINTS], y[NPOINTS];
  int i;

  for (i = 0; i < NPOINTS; i++)
    {
      const float t = 6.f * (float) i / NPOINTS;
      const int j = (int) t;

      x[i] = 0.1f + 0.8f * (float) i / NPOINTS;
      y[i] = corner[j] + (t - (float) j) * (corner[j + 1] - corner[j]);
    }

  open_device (device);
  draw_whole (NPOINTS, x, y);
  check_gaps (device, "PGLINE over the edge", NPOINTS, x, y, 0.);
  cpgclos ();
  open_device (device);
  draw_pieces (NPOINTS, x, y);
  check_gaps (device, "PGDRAW over the edge", NPOINTS, x, y, 0.);
  cpgclos ();
}

/* The dashes of a frame start in the corner that it is drawn from. Cairo writes a
 * rectangle to PostScript and PDF files with the corner that it chooses, so the last
 * side is a line of its own. */
static void
check_frame (const char *device)
{
  static const float x[5] = { 0.1f, 0.1f, 0.8f, 0.8f, 0.1f };
  static const float y[5] = { 0.8f, 0.2f, 0.2f, 0.8f, 0.8f };

  open_device (device);
  draw_whole (5, x, y);
  check_gaps (device, "a frame", 5, x, y, 0.);
  if (Dev[id].drawing)
    CHECK (_giza_drawing_length (Dev[id].drawing) == 2);
  cpgclos ();
}

/* Each device has a place of its own in the pattern */
static void
check_two_devices (const char *first, const char *second)
{
  int ids[2], i, j;

  open_device (first);
  cpgqid (&ids[0]);
  open_device (second);
  cpgqid (&ids[1]);

  for (i = 0; i < 2; i++)
    {
      cpgslct (ids[i]);
      cpgmove (curve_x[0], curve_y[0]);
    }
  for (j = 1; j < NPOINTS; j++)
    for (i = 0; i < 2; i++)
      {
        cpgslct (ids[i]);
        cpgdraw (curve_x[j], curve_y[j]);
      }
  for (i = 0; i < 2; i++)
    {
      cpgslct (ids[i]);
      check_gaps (i ? second : first, "in turn with another device", NPOINTS, curve_x,
                  curve_y, 0.);
      cpgclos ();
    }
}

/* The steps that have been added since this was last called */
static int
new_steps (void)
{
  static int last;
  const int length = _giza_drawing_length (Dev[id].drawing);
  const int added = length - last;

  last = length;
  return added;
}

static const giza_step_t *
last_step (void)
{
  return &Dev[id].drawing->steps[Dev[id].drawing->nsteps - 1];
}

typedef struct
{
  double x, y;
} point_t;

/* The first and the last point of a line */
static point_t
start_of_step (const giza_step_t *step)
{
  const cairo_path_data_t *data = &step->path->cairo.data[1];
  const point_t point = { data->point.x, data->point.y };

  return point;
}

static point_t
end_of_step (const giza_step_t *step)
{
  const cairo_path_data_t *data = &step->path->cairo.data[step->path->cairo.num_data - 1];
  const point_t point = { data->point.x, data->point.y };

  return point;
}

/* Pieces that follow each other are one step until something changes */
static void
check_steps (const char *device)
{
  static const float x[3] = { 0.2f, 0.8f, 0.5f }, y[3] = { 0.2f, 0.2f, 0.8f };
  float side = 0.5f;
  int style, i;

  open_device (device);
  if (!Dev[id].drawing)
    {
      fprintf (stderr, "%s has no list\n", device);
      failures++;
      cpgclos ();
      return;
    }

  new_steps ();
  for (style = 1; style <= 5; style++)
    {
      cpgsls (style);
      draw_pieces (NPOINTS, curve_x, curve_y);
      CHECK (new_steps () == 1);
      CHECK (last_step ()->path->references == 1);
    }

  /* a dashed line goes on after changes that have no effect, but not after PGSLS */
  cpgsls (2);
  cpgmove (0.1f, 0.1f);
  cpgdraw (0.2f, 0.1f);
  cpgslw (9);
  cpgslw (4);
  cpgdraw (0.3f, 0.1f);
  cpgmove (0.3f, 0.1f);
  cpgdraw (0.4f, 0.1f);
  CHECK (new_steps () == 1);
  cpgsls (2);
  cpgdraw (0.5f, 0.1f);
  CHECK (new_steps () == 1);

  cpgsls (1);
  cpgdraw (0.6f, 0.1f);
  CHECK (new_steps () == 1);
  cpgsci (2);
  cpgdraw (0.7f, 0.1f);
  CHECK (new_steps () == 1);
  cpgslw (2);
  cpgdraw (0.7f, 0.2f);
  CHECK (new_steps () == 1);
  /* the same point in a viewport that ends lower */
  cpgsvp (0.1f, 0.9f, 0.1f, 0.5f);
  cpgswin (0.f, 1.f, 0.f, 0.5f);
  cpgmove (0.7f, 0.2f);
  cpgdraw (0.6f, 0.3f);
  CHECK (new_steps () == 1);
  CHECK (end_of_step (&last_step ()[-1]).x == start_of_step (last_step ()).x);
  CHECK (end_of_step (&last_step ()[-1]).y == start_of_step (last_step ()).y);
  cpgmove (0.1f, 0.2f);
  cpgdraw (0.2f, 0.3f);
  CHECK (new_steps () == 1);
  cpgptxt (0.5f, 0.5f, 0.f, 0.f, "text");
  CHECK (new_steps () == 1);
  cpgmove (0.2f, 0.3f);
  cpgdraw (0.3f, 0.3f);
  CHECK (new_steps () == 1);
  cpgdraw (0.4f, 0.3f);
  CHECK (new_steps () == 0);

  /* two steps that are the same line in two colors share it. Only the second goes on. */
  cpgline (2, x, y);
  cpgsci (3);
  cpgline (2, x, y);
  CHECK (new_steps () == 2);
  CHECK (last_step ()->path == last_step ()[-1].path);
  cpgmove (0.8f, 0.2f);
  cpgdraw (0.8f, 0.4f);
  CHECK (new_steps () == 0);
  CHECK (last_step ()->path != last_step ()[-1].path);
  CHECK (last_step ()->path->cairo.num_data == 6);
  CHECK (last_step ()[-1].path->cairo.num_data == 4);

  /* a closed line has no end, and does not close a line that it starts from */
  cpgsfs (2);
  cpgpoly (3, x, y);
  cpgmove (x[2], y[2]);
  cpgdraw (0.1f, 0.8f);
  CHECK (new_steps () == 2);
  cpgline (2, x + 1, y + 1);
  cpgpoly (3, x, y);
  CHECK (new_steps () == 2);

  /* where transparent lines cross, the color is stronger */
  giza_set_colour_representation_alpha (4, 0., 0., 1., 0.5);
  cpgsci (4);
  cpgmove (0.1f, 0.1f);
  for (i = 0; i < 10; i++)
    {
      side = -side;
      cpgdraw (0.5f + side * (float) i / 10.f, 0.5f);
    }
  CHECK (new_steps () == 10);
  cpgclos ();

  /* hatching */
  open_device (device);
  new_steps ();
  cpgsfs (3);
  cpgrect (0.2f, 0.4f, 0.2f, 0.4f);
  cpgrect (0.2f, 0.4f, 0.2f, 0.4f);
  CHECK (new_steps () == 2);
  cpgclos ();
}

/* A frame that is drawn piece by piece has the last side for itself, as in check_frame */
static void
check_frame_in_pieces (const char *device)
{
  static const float x[5] = { 0.1f, 0.1f, 0.8f, 0.8f, 0.1f };
  static const float y[5] = { 0.8f, 0.2f, 0.2f, 0.8f, 0.8f };

  open_device (device);
  draw_pieces (5, x, y);
  check_gaps (device, "a frame with PGDRAW", 5, x, y, 0.);
  CHECK (_giza_drawing_length (Dev[id].drawing) == 2);
  cpgclos ();
}

/* A line of many pieces does not take long */
static void
check_time (const char *device)
{
  const clock_t start = clock ();
  int i;

  open_device (device);
  cpgsls (1);
  cpgmove (0.f, 0.5f);
  for (i = 1; i <= NPIECES; i++)
    cpgdraw ((float) i / NPIECES, 0.5f + 0.4f * sinf (0.05f * (float) i));
  CHECK (_giza_drawing_length (Dev[id].drawing) == NPIECES / MAX_JOINED);
  cpgclos ();
  CHECK ((double) (clock () - start) / CLOCKS_PER_SEC < TIME_LIMIT);
}

int
main (void)
{
  static const char *const devices[] = {
    "p.png/PNG", "p.pdf/PDF", "p.svg/SVG", "p.ps/PS", "p.ps/VCPS"
  };
  size_t i;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  for (i = 0; i < NPOINTS; i++)
    {
      curve_x[i] = 0.05f + 0.9f * (float) i / NPOINTS;
      curve_y[i] = 0.5f + 0.3f * sinf (6.f * curve_x[i]);
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  for (i = 0; i < sizeof (devices) / sizeof (devices[0]); i++)
    {
      check_curve (devices[i]);
      check_histogram (devices[i]);
      check_actions (devices[i]);
      check_width (devices[i]);
      check_edge (devices[i]);
      check_frame (devices[i]);
      if (i > 0)
        {
          check_steps (devices[i]);
          check_frame_in_pieces (devices[i]);
        }
    }
  check_two_devices ("p.png/PNG", "p.pdf/PDF");
  check_two_devices ("p.pdf/PDF", "q.pdf/PDF");
  check_time ("p.pdf/PDF");
  return failures > 0;
}
