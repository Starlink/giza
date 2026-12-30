/* giza - a scientific plotting library built on cairo
 *
 * Holes in the pages of PDF and SVG files in PGPLOT's page style. Filling an area in
 * color 0, that of the paper, shows what the page is placed on. What can no longer be
 * seen is removed from the list of steps.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"

#include <cairo/cairo-svg.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <stdint.h>
#include <sys/stat.h>
#include <time.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-drawing-holes.dir"

#define UNITS_PER_INCH 1000.
#define PIXELS_PER_INCH 100.

/* The size of the array for images, each way */
#define NPIXELS 8

/* A plot with labels: grid lines, boxes with a word in each, and markers */
#define NLINES 100
#define NLABELS 300
#define NMARKERS 100000
#define TIME_LIMIT 5.

/* More than this readers of SVG files may refuse */
#define MAX_NESTING 20

/* The corners of an area that takes more of a file than all else */
#define NCORNERS 50000

/* The corners of one that is cut out of some lines but not of NLINES, and how many boxes
 * on each other are more than a step has clips */
#define NLONG 5000
#define NPILE 14

/* How often a panel is drawn again */
#define NROUNDS 50

/* Boxes that each are partly outside of all others */
#define NSTAIRS 1500

/* An SVG page is painted in parts of 1000 marks. Some of these are hidden by the holes. */
#define NMARKS 3500

static const float tr[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };

/* Open a device with a window from 0 to 1 in the middle of the page */
static void
open_device (const char *device)
{
  CHECK (cpgopen (device) > 0);
  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
  cpgswin (0.f, 1.f, 0.f, 1.f);
}

static void
draw_line (float x1, float y1, float x2, float y2)
{
  const float x[2] = { x1, x2 }, y[2] = { y1, y2 };

  cpgline (2, x, y);
}

/* Fill a rectangle in a color, which stays the current one */
static void
fill_box (int colour, float x1, float x2, float y1, float y2)
{
  cpgsci (colour);
  cpgrect (x1, x2, y1, y2);
}

/* Fill a rectangle at an angle in degrees around its middle. The sizes are fractions of
 * the height of the window. */
static void
fill_rotated_box (int colour, float x, float y, float width, float height, float angle)
{
  static const float across[4] = { -0.5f, 0.5f, 0.5f, -0.5f };
  static const float up[4] = { -0.5f, -0.5f, 0.5f, 0.5f };
  const float aspect = (float) Dev[id].height / (float) Dev[id].width;
  const float c = cosf (angle * (float) M_PI / 180.f);
  const float s = sinf (angle * (float) M_PI / 180.f);
  float px[4], py[4];
  int i;

  for (i = 0; i < 4; i++)
    {
      px[i] = x + aspect * (across[i] * width * c - up[i] * height * s);
      py[i] = y + across[i] * width * s + up[i] * height * c;
    }
  cpgsci (colour);
  cpgpoly (4, px, py);
}

/* An image that fills the window from 0 to 1 */
static void
draw_image (void)
{
  float data[NPIXELS * NPIXELS];
  int i;

  for (i = 0; i < NPIXELS * NPIXELS; i++)
    data[i] = (float) (i % 7);
  cpgswin (0.5f, NPIXELS + 0.5f, 0.5f, NPIXELS + 0.5f);
  cpggray (data, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, 8.f, -2.f, tr);
  cpgswin (0.f, 1.f, 0.f, 1.f);
}

static int
length (void)
{
  return _giza_drawing_length (Dev[id].drawing);
}

static cairo_surface_t *
new_image (void)
{
  const double scale = PIXELS_PER_INCH / UNITS_PER_INCH;

  return cairo_image_surface_create (CAIRO_FORMAT_ARGB32, (int) ceil (scale * Dev[id].width),
                                     (int) ceil (scale * Dev[id].height));
}

/* Draw the steps of the current device on an image, which is clear or white */
static cairo_surface_t *
replay (int white)
{
  cairo_surface_t *image = new_image ();
  cairo_t *context = cairo_create (image);

  if (white)
    {
      cairo_set_source_rgb (context, 1., 1., 1.);
      cairo_paint (context);
    }
  cairo_scale (context, PIXELS_PER_INCH / UNITS_PER_INCH, PIXELS_PER_INCH / UNITS_PER_INCH);
  _giza_drawing_replay (Dev[id].drawing, context);
  CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
  cairo_destroy (context);
  cairo_surface_flush (image);
  return image;
}

static uint32_t
get_pixel (cairo_surface_t *image, int x, int y)
{
  uint32_t pixel;

  memcpy (&pixel, cairo_image_surface_get_data (image)
          + y * cairo_image_surface_get_stride (image) + 4 * x, sizeof (pixel));
  return pixel;
}

/* The pixel at a point of the window */
static uint32_t
pixel_at (cairo_surface_t *image, double x, double y)
{
  cairo_matrix_transform_point (&Dev[id].Win.userCoords, &x, &y);
  return get_pixel (image, (int) (x * PIXELS_PER_INCH / UNITS_PER_INCH),
                    (int) (y * PIXELS_PER_INCH / UNITS_PER_INCH));
}

static int
alpha_at (cairo_surface_t *image, double x, double y)
{
  return (int) (pixel_at (image, x, y) >> 24);
}

/* An image that is drawn on where the areas are that have been filled in color 0, and
 * around the limits that they had */
static cairo_surface_t *
draw_edges (void)
{
  const giza_drawing_t *drawing = Dev[id].drawing;
  cairo_surface_t *image = new_image ();
  cairo_t *context = cairo_create (image);
  int i;

  cairo_scale (context, PIXELS_PER_INCH / UNITS_PER_INCH, PIXELS_PER_INCH / UNITS_PER_INCH);
  cairo_set_line_width (context, 4. * UNITS_PER_INCH / PIXELS_PER_INCH);
  for (i = 0; i < drawing->nsteps; i++)
    {
      const giza_step_t *step = &drawing->steps[i];
      const giza_box_t *clip = &step->pen->clip;

      if (step->kind != GIZA_STEP_FILL || step->pen->colour_index != 0)
        continue;
      cairo_append_path (context, &step->path->cairo);
      cairo_rectangle (context, clip->x1, clip->y1, clip->x2 - clip->x1,
                       clip->y2 - clip->y1);
      cairo_stroke (context);
    }
  cairo_destroy (context);
  cairo_surface_flush (image);
  return image;
}

/* The number of pixels that differ by more than 1 and are not on an edge */
static int
count_differences (cairo_surface_t *a, cairo_surface_t *b, cairo_surface_t *edges)
{
  const int width = cairo_image_surface_get_width (a);
  const int height = cairo_image_surface_get_height (a);
  int x, y, shift, differences = 0;

  for (y = 0; y < height; y++)
    for (x = 0; x < width; x++)
      {
        const uint32_t p = get_pixel (a, x, y), q = get_pixel (b, x, y);
        int largest = 0;

        if (p == q || get_pixel (edges, x, y) != 0)
          continue;
        for (shift = 0; shift < 32; shift += 8)
          largest = MAX (largest, abs ((int) (p >> shift & 255) - (int) (q >> shift & 255)));
        differences += largest > 1;
      }
  return differences;
}

/* On white paper the page looks as if color 0 were painted, also without what cannot be
 * seen. This is all that can be said if holes are painted because they take too much. */
static void
check_page_on_white (void)
{
  cairo_surface_t *edges = draw_edges (), *painted, *image;
  int pruned;

  Dev[id].drawing->holes = 0;
  painted = replay (1);
  Dev[id].drawing->holes = 1;
  for (pruned = 0; pruned < 2; pruned++)
    {
      if (pruned)
        _giza_drawing_prune (Dev[id].drawing);
      image = replay (1);
      CHECK (count_differences (painted, image, edges) == 0);
      cairo_surface_destroy (image);
    }
  cairo_surface_destroy (edges);
  cairo_surface_destroy (painted);
}

/* On white paper the page looks as if color 0 were painted, but for a number of pixels.
 * Removing what cannot be seen does not change it, and there is nothing left to remove
 * after that. Returns how many steps were removed. */
static int
check_page_except (int npixels)
{
  cairo_surface_t *edges = draw_edges ();
  cairo_surface_t *with_holes = replay (1), *whole = replay (0), *painted, *pruned;
  const int before = length ();
  int removed;

  Dev[id].drawing->holes = 0;
  painted = replay (1);
  Dev[id].drawing->holes = 1;
  CHECK (count_differences (painted, with_holes, edges) <= npixels);

  removed = _giza_drawing_prune (Dev[id].drawing);
  CHECK (length () == before - removed);
  pruned = replay (0);
  CHECK (count_differences (whole, pruned, edges) == 0);
  CHECK (_giza_drawing_prune (Dev[id].drawing) == 0);
  CHECK (_giza_drawing_has_ink (Dev[id].drawing));

  cairo_surface_destroy (edges);
  cairo_surface_destroy (with_holes);
  cairo_surface_destroy (whole);
  cairo_surface_destroy (painted);
  cairo_surface_destroy (pruned);
  return removed;
}

static int
check_page (void)
{
  return check_page_except (0);
}

/* A box in color 0 leaves a hole in the line before it, and none in the one after it */
static void
check_line (const char *device)
{
  cairo_surface_t *image;

  open_device (device);
  cpgslw (20);
  draw_line (0.f, 0.5f, 1.f, 0.5f);
  fill_box (0, 0.4f, 0.6f, 0.4f, 0.6f);
  cpgsci (2);
  draw_line (0.55f, 0.f, 0.55f, 1.f);
  CHECK (length () == 3);

  image = replay (0);
  CHECK (alpha_at (image, 0.35, 0.5) == 255);
  CHECK (alpha_at (image, 0.45, 0.5) == 0);
  CHECK (alpha_at (image, 0.65, 0.5) == 255);
  CHECK (pixel_at (image, 0.55, 0.5) == 0xffff0000);
  cairo_surface_destroy (image);
  CHECK (check_page () == 0);

  /* lines that only pass by the box do not need it */
  cpgeras ();
  cpgsci (1);
  draw_line (0.f, 0.5f, 0.5f, 1.f);
  fill_box (0, 0.4f, 0.6f, 0.4f, 0.6f);
  CHECK (check_page () == 1);
  CHECK (length () == 2);
  cpgclos ();
}

/* Areas with curved sides leave holes too, and so do circles drawn as markers */
static void
check_circle (const char *device)
{
  const float x = 0.2f, y = 0.5f;
  cairo_surface_t *image;

  open_device (device);
  fill_box (2, 0.f, 1.f, 0.f, 1.f);
  cpgsci (0);
  cpgcirc (0.5f, 0.5f, 0.2f);
  cpgsch (5.f);
  cpgpt (1, &x, &y, 17);
  image = replay (0);
  CHECK (alpha_at (image, 0.5, 0.5) == 0 && alpha_at (image, 0.5, 0.68) == 0);
  CHECK (alpha_at (image, 0.65, 0.65) == 255);
  CHECK (alpha_at (image, 0.2, 0.5) == 0);
  cairo_surface_destroy (image);
  CHECK (check_page () == 0);

  /* a circle is erased by the same circle in color 0 */
  cpgeras ();
  cpgsci (2);
  cpgcirc (0.5f, 0.5f, 0.2f);
  cpgsci (0);
  cpgcirc (0.5f, 0.5f, 0.2f);
  CHECK (check_page () == 2);
  cpgclos ();
}

/* Holes on top of each other are all left out, whatever their number is */
static void
check_overlaps (const char *device)
{
  static const float boxes[][4] = {
    { 0.1f, 0.5f, 0.1f, 0.5f },   /* the next one is in this */
    { 0.2f, 0.3f, 0.2f, 0.3f },
    { 0.6f, 0.7f, 0.6f, 0.7f },   /* this is in the next one */
    { 0.55f, 0.75f, 0.55f, 0.75f },
    { 0.4f, 0.6f, 0.4f, 0.6f },   /* this and the first one overlap */
    { 0.45f, 0.65f, 0.3f, 0.45f },
    { 0.8f, 0.9f, 0.1f, 0.9f },   /* these form a cross */
    { 0.7f, 1.f, 0.2f, 0.3f },
    { 0.1f, 0.2f, 0.8f, 0.9f },   /* and these share a side */
    { 0.2f, 0.3f, 0.8f, 0.9f }
  };
  const int nboxes = sizeof (boxes) / sizeof (boxes[0]);
  cairo_surface_t *image;
  int i, j, k, wrong = 0;

  open_device (device);
  fill_box (2, 0.f, 1.f, 0.f, 1.f);
  for (i = 0; i < nboxes; i++)
    fill_box (0, boxes[i][0], boxes[i][1], boxes[i][2], boxes[i][3]);
  image = replay (0);
  for (j = 0; j < 100; j++)
    for (i = 0; i < 100; i++)
      {
        /* no side of a box is here */
        const float x = 0.01f * (float) i + 0.005f, y = 0.01f * (float) j + 0.005f;
        int inside = 0;

        for (k = 0; k < nboxes; k++)
          inside |= x > boxes[k][0] && x < boxes[k][1] && y > boxes[k][2] && y < boxes[k][3];
        wrong += alpha_at (image, x, y) != (inside ? 0 : 255);
      }
  cairo_surface_destroy (image);
  CHECK (wrong == 0);
  CHECK (check_page () >= 1);
  cpgclos ();
}

/* The number of times that a word is in a file, which can have bytes that are zero */
static int
count_in_file (const char *name, const char *word)
{
  const size_t word_length = strlen (word);
  FILE *file = fopen (name, "rb");
  char *bytes = NULL;
  size_t size = 0, i;
  int n = 0;

  CHECK (file != NULL);
  if (!file)
    return -1;
  if (fseek (file, 0, SEEK_END) == 0)
    size = (size_t) ftell (file);
  rewind (file);
  bytes = malloc (size);
  if (bytes && fread (bytes, 1, size, file) == size)
    for (i = 0; i + word_length <= size; i++)
      n += memcmp (bytes + i, word, word_length) == 0;
  free (bytes);
  fclose (file);
  return n;
}

/* How deep the elements of an SVG file are in each other */
static int
find_nesting (const char *name)
{
  char *text = slurp (name), *tag;
  int depth = 0, deepest = 0;

  CHECK (text != NULL);
  for (tag = text; tag && (tag = strchr (tag, '<')) != NULL; tag++)
    {
      const char *end = strchr (tag, '>');

      if (tag[1] == '/')
        depth--;
      else if (tag[1] != '?' && tag[1] != '!' && end && end[-1] != '/')
        depth++;
      deepest = MAX (deepest, depth);
    }
  CHECK (depth == 0);
  free (text);
  return deepest;
}

static void
draw_labels (void)
{
  int i;

  for (i = 0; i < NLABELS; i++)
    {
      const float x = 0.03f + 0.94f * (float) (i % 20) / 19.f;
      const float y = 0.03f + 0.94f * (float) (i / 20) / 14.f;
      const float angle = (float) (i * 37 % 180);

      fill_rotated_box (0, x, y, 0.1f, 0.03f, angle);
      cpgsci (1);
      cpgsch (0.6f);
      cpgptxt (x, y, angle, 0.5f, "word");
    }
}

/* A plot with an image and many labels on it is still an image, lines and text */
static void
check_labels (const char *device, const char *name)
{
  const clock_t start = clock ();
  int i;

  open_device (device);
  draw_image ();
  cpgsci (3);
  for (i = 0; i < NLINES / 2; i++)
    {
      const float place = ((float) i + 0.5f) / (NLINES / 2);

      draw_line (0.f, place, 1.f, place);
      draw_line (place, 0.f, place, 1.f);
    }
  draw_labels ();
  CHECK (length () == 1 + NLINES + 2 * NLABELS);
  cpgclos ();
  CHECK ((double) (clock () - start) / CLOCKS_PER_SEC < TIME_LIMIT);

  if (strstr (name, ".pdf"))
    {
      CHECK (count_in_file (name, "/Subtype /Image") == 1);
      CHECK (count_in_file (name, "/FontFile") >= 1);
    }
  else
    {
      CHECK (count_in_file (name, "<image") == 1);
      CHECK (find_nesting (name) <= MAX_NESTING);
    }

  /* the same page, looked at more closely. On an image cairo itself loses a few pixels at
   * the edge of a text if there is any clip that is not a rectangle. */
  open_device (device);
  draw_image ();
  draw_line (0.f, 0.f, 1.f, 1.f);
  draw_labels ();
  check_page_except (NLABELS / 10);
  cpgclos ();
}

/* Many holes that all overlap are not all in each other in the file */
static void
check_pile (const char *device, const char *name)
{
  int i;

  open_device (device);
  draw_image ();
  for (i = 0; i < 2 * MAX_NESTING; i++)
    fill_box (0, 0.1f + 0.01f * (float) i, 0.5f + 0.01f * (float) i,
              0.1f + 0.01f * (float) i, 0.5f + 0.01f * (float) i);
  CHECK (check_page () == 0);
  cpgclos ();
  if (strstr (name, ".svg"))
    CHECK (find_nesting (name) <= MAX_NESTING);
}

/* An area with very many corners is not written again for each line under it */
static void
check_long_outline (const char *device, const char *name)
{
  float *x = malloc (NCORNERS * sizeof (*x)), *y = malloc (NCORNERS * sizeof (*y));
  struct stat file;
  int i;

  CHECK (x && y);
  if (x && y)
    {
      for (i = 0; i < NCORNERS; i++)
        {
          const float angle = (float) (2. * M_PI * i / NCORNERS);
          const float radius = 0.4f + 0.05f * sinf (30.f * angle);

          x[i] = 0.5f + radius * cosf (angle);
          y[i] = 0.5f + radius * sinf (angle);
        }
      open_device (device);
      for (i = 0; i < NLINES; i++)
        draw_line (0.f, (float) i / NLINES, 1.f, (float) i / NLINES);
      cpgsci (0);
      cpgpoly (NCORNERS, x, y);
      check_page ();
      cpgclos ();
      CHECK (stat (name, &file) == 0 && file.st_size < 100 * NCORNERS);
    }
  free (x);
  free (y);
}

/* A hole that takes too much is painted, and what it hides stays hidden where a later one
 * is cut out of the paint */
static void
check_hole_in_paint (const char *device)
{
  float x[NLONG], y[NLONG];
  int i;

  /* its outline would be written too often */
  for (i = 0; i < NLONG; i++)
    {
      const float angle = (float) (2. * M_PI * i / NLONG);

      x[i] = 0.5f + 0.45f * cosf (angle);
      y[i] = 0.5f + 0.45f * sinf (angle);
    }
  open_device (device);
  cpgslw (10);
  cpgsci (2);
  for (i = 0; i < NLINES; i++)
    draw_line (0.f, (float) i / NLINES, 1.f, (float) i / NLINES);
  cpgsci (0);
  cpgpoly (NLONG, x, y);
  fill_box (4, 0.3f, 0.7f, 0.3f, 0.7f);
  fill_box (0, 0.4f, 0.6f, 0.1f, 0.9f);
  check_page_on_white ();
  cpgclos ();

  /* more boxes on each other than there are clips, and in what is drawn on them a small
   * box in the corner of each that is in no other */
  open_device (device);
  draw_image ();
  for (i = 0; i < NPILE; i++)
    fill_box (0, 0.1f + 0.03f * (float) i, 0.5f + 0.03f * (float) i,
              0.1f + 0.03f * (float) i, 0.5f + 0.03f * (float) i);
  fill_box (2, 0.f, 1.f, 0.f, 1.f);
  for (i = 0; i < NPILE; i++)
    fill_box (0, 0.105f + 0.03f * (float) i, 0.125f + 0.03f * (float) i,
              0.105f + 0.03f * (float) i, 0.125f + 0.03f * (float) i);
  check_page_on_white ();
  cpgclos ();
}

/* A panel that is erased and drawn again does not keep what was there. Its frame sticks
 * out of the hole by half the width of the line, and is drawn once all the same. */
static void
check_rounds (const char *device)
{
  int i, repeat, after[2][2];

  for (repeat = 0; repeat < 2; repeat++)
    {
      open_device (device);
      cpgsci (3);
      cpgmtxt ("T", 1.f, 0.5f, 0.5f, "beside the panel");
      for (i = 1; i <= NROUNDS; i++)
        {
          fill_box (0, 0.f, 1.f, 0.f, 1.f);
          draw_image ();
          cpgsci (1);
          cpgbox ("BC", 0.f, 0, "BC", 0.f, 0);
          draw_line (0.f, 0.f, 1.f, (float) i / NROUNDS);
          cpgmtxt ("B", 2.f, 0.5f, 0.5f, "label");
          cpgptxt (0.5f, 0.5f, 30.f, 0.5f, "text in the panel");

          /* pruned after each round, or only when it is looked at */
          if (repeat == 0 || i == 2 || i == NROUNDS)
            _giza_drawing_prune (Dev[id].drawing);
          if (i == 2)
            after[repeat][0] = length ();
          if (i == NROUNDS)
            after[repeat][1] = length ();
        }
      cpgclos ();
    }
  /* two texts beside the panel, the frame, and an image, a line and a text in it */
  CHECK (after[0][0] == 6);
  CHECK (after[0][1] == after[0][0]);
  CHECK (after[1][0] == after[0][0] && after[1][1] == after[0][0]);
}

/* Fills in color 0 that are not a hole, and lines and text in color 0, are painted */
static void
check_painted (const char *device)
{
  static const float star_x[5] = { 0.3f, 0.5f, 0.7f, 0.2f, 0.8f };
  static const float star_y[5] = { 0.1f, 0.9f, 0.1f, 0.6f, 0.6f };
  /* two triangles that meet in a corner of one and on a side of the other */
  static const float touching_x[6] = { 0.2f, 0.8f, 0.8f, 0.5f, 0.6f, 0.4f };
  static const float touching_y[6] = { 0.2f, 0.2f, 0.4f, 0.2f, 0.8f, 0.8f };
  int i;

  for (i = 0; i < 8; i++)
    {
      cairo_surface_t *image;
      double x = 0.5, y = 0.5;
      uint32_t expected = 0xffffffff;

      open_device (device);
      cpgslw (20);
      fill_box (2, 0.f, 1.f, 0.f, 1.f);
      cpgsci (0);
      switch (i)
        {
        case 0:
          cpgpoly (5, star_x, star_y);
          /* in a point of the star, whose middle is empty */
          y = 0.75;
          break;
        case 1:
          cpgscr (0, 0.f, 0.f, 1.f);
          cpgrect (0.4f, 0.6f, 0.4f, 0.6f);
          expected = 0xff0000ff;
          break;
        case 2:
          cpgsfs (2);
          cpgrect (0.5f, 0.6f, 0.4f, 0.6f);
          break;
        case 3:
          cpgsfs (3);
          cpgshs (90.f, 1.f, 0.f);
          cpgrect (0.4f, 0.6f, 0.4f, 0.6f);
          break;
        case 4:
          draw_line (0.4f, 0.5f, 0.6f, 0.5f);
          break;
        case 5:
          cpgsch (20.f);
          cpgptxt (0.5f, 0.3f, 0.f, 0.5f, "I");
          break;
        case 6:
          cpgpoly (6, touching_x, touching_y);
          break;
        default:
          /* color 0 is that of the paper again */
          cpgscr (0, 0.f, 0.f, 1.f);
          cpgscr (0, 1.f, 1.f, 1.f);
          cpgrect (0.4f, 0.6f, 0.4f, 0.6f);
          expected = 0;
          break;
        }
      image = replay (0);
      CHECK (pixel_at (image, x, y) == expected);
      cairo_surface_destroy (image);
      CHECK (check_page () == 0);
      CHECK (length () == 2);
      cpgclos ();
    }
}

/* Nothing is left of what was there before the page was cleared. It is transparent if
 * color 0 is that of the paper, and has a hole in it otherwise. */
static void
check_cleared (const char *device, const char *name)
{
  cairo_surface_t *image;

  remove (name);
  open_device (device);
  fill_box (2, 0.f, 1.f, 0.f, 1.f);
  cpgptxt (0.5f, 0.5f, 0.f, 0.f, "word");
  cpgeras ();
  CHECK (length () == 1);
  CHECK (Dev[id].drawing->steps[0].kind == GIZA_STEP_CLEAR);
  image = replay (0);
  CHECK (alpha_at (image, 0.5, 0.5) == 0 && get_pixel (image, 0, 0) == 0);
  cairo_surface_destroy (image);
  CHECK (check_page () == 0);
  cpgclos ();
  CHECK (access (name, F_OK) == 0);

  open_device (device);
  cpgscr (0, 0.f, 0.f, 1.f);
  cpgeras ();
  cpgscr (0, 1.f, 1.f, 1.f);
  fill_box (0, 0.4f, 0.6f, 0.4f, 0.6f);
  image = replay (0);
  CHECK (get_pixel (image, 1, 1) == 0xff0000ff);
  CHECK (alpha_at (image, 0.5, 0.5) == 0);
  cairo_surface_destroy (image);
  CHECK (check_page () == 0);
  cpgclos ();
}

/* Only the part of a box that is in the viewport is a hole */
static void
check_viewport (const char *device)
{
  static const float x[4] = { 0.8f, 1.2f, 1.2f, 0.8f }, y[4] = { 0.5f, 0.1f, 0.9f, 0.7f };
  cairo_surface_t *image;

  open_device (device);
  cpgsclp (0);
  fill_box (2, -0.1f, 1.1f, -0.1f, 1.1f);
  cpgsclp (1);
  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
  fill_box (0, -0.05f, 0.2f, 0.4f, 0.6f);
  cpgpoly (4, x, y);
  image = replay (0);
  CHECK (alpha_at (image, 0.1, 0.5) == 0);
  CHECK (alpha_at (image, -0.03, 0.5) == 255);
  CHECK (alpha_at (image, 0.95, 0.5) == 0);
  CHECK (alpha_at (image, 1.03, 0.5) == 255);
  cairo_surface_destroy (image);
  CHECK (check_page () == 0);

  /* a line that goes beyond the viewport is hidden if all of the viewport is erased */
  cpgeras ();
  cpgsci (1);
  draw_line (-0.5f, 0.2f, 1.5f, 0.7f);
  fill_box (0, 0.f, 1.f, 0.f, 1.f);
  CHECK (check_page () == 2);

  /* what is outside of it was not seen, and a box there is no hole */
  cpgeras ();
  fill_box (2, 1.2f, 1.4f, 0.f, 1.f);
  fill_box (0, 1.2f, 1.4f, 0.f, 1.f);
  cpgsci (1);
  cpgslw (20);
  draw_line (0.f, 0.f, 1.f, 1.f);
  image = replay (0);
  CHECK (alpha_at (image, 0.5, 0.5) == 255);
  cairo_surface_destroy (image);
  check_page ();
  cpgclos ();
}

/* A step is only removed if all of its ink is in one hole, also when both are at an
 * angle */
static void
check_containment (const char *device)
{
  static const struct
  {
    float width, height, angle;
    int removed;       /* the text and the box, or nothing */
  } boxes[] = {
    { 0.5f, 0.1f, 30.f, 2 },
    { 0.5f, 0.1f, 50.f, 0 },
    { 0.3f, 0.1f, 30.f, 0 },
    { 0.5f, 0.03f, 30.f, 0 },
    { 0.9f, 0.9f, 75.f, 2 }
  };
  /* a frame around the middle, open at the bottom */
  static const float x[8] = { 0.2f, 0.8f, 0.8f, 0.6f, 0.6f, 0.4f, 0.4f, 0.2f };
  static const float y[8] = { 0.9f, 0.9f, 0.1f, 0.1f, 0.7f, 0.7f, 0.1f, 0.1f };
  size_t i;

  for (i = 0; i < sizeof (boxes) / sizeof (boxes[0]); i++)
    {
      open_device (device);
      cpgsch (2.f);
      cpgptxt (0.5f, 0.5f, 30.f, 0.5f, "some words");
      fill_rotated_box (0, 0.49f, 0.51f, boxes[i].width, boxes[i].height, boxes[i].angle);
      CHECK (check_page () == boxes[i].removed);
      cpgclos ();
    }

  /* the width of a line counts */
  open_device (device);
  cpgslw (20);
  draw_line (0.2f, 0.5f, 0.8f, 0.5f);
  fill_box (0, 0.1f, 0.9f, 0.4f, 0.501f);
  CHECK (check_page () == 0);
  fill_box (0, 0.1f, 0.9f, 0.4f, 0.6f);
  CHECK (check_page () == 3);

  /* both ends are in the hole, and the middle is not */
  cpgsci (1);
  draw_line (0.3f, 0.3f, 0.7f, 0.3f);
  cpgsci (0);
  cpgpoly (8, x, y);
  CHECK (check_page () == 0);
  cpgclos ();

  /* what two holes hide together has to stay */
  open_device (device);
  draw_line (0.2f, 0.5f, 0.8f, 0.5f);
  fill_box (0, 0.1f, 0.5f, 0.4f, 0.6f);
  fill_box (0, 0.4f, 0.9f, 0.4f, 0.6f);
  CHECK (check_page () == 0);
  cpgclos ();
}

/* The dashes go on from the last line, also if that has been removed */
static void
check_dashes (const char *device)
{
  cairo_surface_t *images[2], *edges = NULL;
  int prune;

  for (prune = 0; prune < 2; prune++)
    {
      open_device (device);
      cpgslw (5);
      cpgsls (2);
      draw_line (0.f, 0.9f, 0.2f, 0.9f);
      draw_line (0.5f, 0.3f, 0.613f, 0.3f);
      fill_box (0, 0.4f, 0.7f, 0.2f, 0.4f);
      if (prune)
        CHECK (_giza_drawing_prune (Dev[id].drawing) == 2);
      cpgsci (1);
      draw_line (0.2f, 0.9f, 1.f, 0.9f);
      images[prune] = replay (1);
      if (!prune)
        edges = draw_edges ();
      cpgclos ();
    }
  CHECK (count_differences (images[0], images[1], edges) == 0);
  cairo_surface_destroy (images[0]);
  cairo_surface_destroy (images[1]);
  cairo_surface_destroy (edges);
}

/* A step that is drawn again is removed only if it is the same in all that is seen */
static void
check_repeated (const char *device)
{
  open_device (device);
  draw_line (0.1f, 0.1f, 0.9f, 0.9f);
  cpgsci (2);
  draw_line (0.1f, 0.1f, 0.9f, 0.9f);
  cpgslw (3);
  draw_line (0.1f, 0.1f, 0.9f, 0.9f);
  cpgsls (2);
  draw_line (0.1f, 0.1f, 0.9f, 0.9f);
  cpgsls (1);
  cpgptxt (0.1f, 0.1f, 0.f, 0.f, "one");
  cpgptxt (0.1f, 0.1f, 0.f, 0.f, "two");
  cpgsfs (3);
  cpgrect (0.2f, 0.3f, 0.2f, 0.3f);
  cpgrect (0.2f, 0.3f, 0.2f, 0.31f);
  CHECK (_giza_drawing_prune (Dev[id].drawing) == 0);
  CHECK (length () == 8);

  cpgptxt (0.1f, 0.1f, 0.f, 0.f, "one");
  cpgrect (0.2f, 0.3f, 0.2f, 0.3f);
  draw_image ();
  draw_image ();
  CHECK (_giza_drawing_prune (Dev[id].drawing) == 3);
  CHECK (Dev[id].drawing->steps[4].kind == GIZA_STEP_TEXT);
  CHECK (memcmp (Dev[id].drawing->steps[4].text, "t\0w\0o", 6) == 0);

  /* two layers of a transparent color are darker than one */
  giza_set_colour_representation_alpha (3, 0., 1., 0., 0.5);
  fill_box (3, 0.6f, 0.8f, 0.2f, 0.4f);
  cpgsfs (1);
  cpgrect (0.6f, 0.8f, 0.2f, 0.4f);
  cpgrect (0.6f, 0.8f, 0.2f, 0.4f);
  CHECK (_giza_drawing_prune (Dev[id].drawing) == 0);
  cpgclos ();
}

/* A page on which nothing is left still counts as drawn on */
static void
check_empty (const char *device, const char *name)
{
  remove (name);
  open_device (device);
  draw_line (0.4f, 0.5f, 0.6f, 0.5f);
  fill_box (0, 0.1f, 0.9f, 0.1f, 0.9f);
  CHECK (check_page () == 2);
  CHECK (length () == 0);
  cpgclos ();
  CHECK (access (name, F_OK) == 0);
}

/* It takes seconds and not minutes to find the holes that many steps are in */
static void
check_time (const char *device)
{
  float *x = malloc (NMARKERS * sizeof (*x));
  float *y = malloc (NMARKERS * sizeof (*y));
  const clock_t start = clock ();
  int i;

  CHECK (x && y);
  if (x && y)
    {
      for (i = 0; i < NMARKERS; i++)
        {
          x[i] = 0.4f + (float) (i % 400) / 3000.f;
          y[i] = 0.4f + (float) (i / 400) / 2000.f;
        }
      open_device (device);
      cpgpt (NMARKERS, x, y, 1);
      draw_labels ();
      CHECK (length () == NMARKERS + 2 * NLABELS);
      cpgclos ();
      CHECK ((double) (clock () - start) / CLOCKS_PER_SEC < TIME_LIMIT);
    }
  free (x);
  free (y);
}

/* Nor does it if all of the holes are in each other's way: those that take too long are
 * painted, and then nothing that they do not hide is missing */
static void
check_stairs (const char *device)
{
  const clock_t start = clock ();
  int i;

  open_device (device);
  for (i = 0; i < NSTAIRS; i++)
    {
      const float at = 0.5f * (float) i / NSTAIRS;

      cpgsci (1 + i % 7);
      draw_line (0.f, at, 1.f, 1.f - at);
      fill_box (0, at, at + 0.4f, at, at + 0.4f);
    }
  check_page_on_white ();
  cpgclos ();
  CHECK ((double) (clock () - start) / CLOCKS_PER_SEC < 4. * TIME_LIMIT);
}

/* Markers all over the page, and among them areas and lines that can be seen through, an
 * image, and text. The holes are in the marks of the parts before them too. */
static void
draw_marks (void)
{
  unsigned int place = 1;
  int i;

  giza_set_colour_representation_alpha (14, 0.9, 0.2, 0.1, 0.4);
  giza_set_colour_representation_alpha (15, 0.1, 0.3, 0.9, 0.6);
  for (i = 0; i < NMARKS; i++)
    {
      float x, y;

      place = place * 69069u + 1u;
      x = (float) (place >> 16) / 65536.f;
      place = place * 69069u + 1u;
      y = (float) (place >> 16) / 65536.f;

      if (i % 90 == 0)
        fill_box (14 + i % 4 / 2, x, x + 0.15f, y, y + 0.1f);
      if (i % 700 == 300)
        {
          cpgsvp (0.2f + 0.0001f * (float) i, 0.4f + 0.0001f * (float) i, 0.3f, 0.6f);
          draw_image ();
          cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
        }
      if (i == 1500)
        fill_rotated_box (0, 0.3f, 0.7f, 0.5f, 0.3f, 20.f);
      if (i == 2300)
        fill_rotated_box (0, 0.6f, 0.4f, 0.4f, 0.6f, -35.f);

      cpgsci (1 + i % 15);
      cpgslw (1 + i % 7);
      if (i % 50 == 0)
        cpgptxt (x, y, (float) (i % 360), 0.5f, "Part \\fr\\ga\\u2");
      else if (i % 11 == 0)
        draw_line (x, y, y, x);
      else
        cpgpt1 (x, y, i % 31);
    }
}

static int
compare_strings (const void *a, const void *b)
{
  return strcmp (*(const char *const *) a, *(const char *const *) b);
}

/* The paths in an SVG file, sorted, of which there are npaths. The text of the file is
 * changed. */
static char **
get_paths (char *svg, int npaths)
{
  char **paths = calloc ((size_t) npaths + 1, sizeof (*paths));
  char *at = svg;
  int i;

  for (i = 0; paths && i < npaths && (at = strstr (at, " d=\"")) != NULL; i++)
    {
      paths[i] = at + 4;
      at = strchr (paths[i], '"');
      *at++ = '\0';
    }
  if (!paths || i < npaths)
    {
      free (paths);
      return NULL;
    }
  qsort (paths, (size_t) npaths, sizeof (*paths), compare_strings);
  return paths;
}

/* Whether two SVG files have the same paths, in any order, as those that others refer to
 * come before them. The text of the files is changed. */
static int
have_same_paths (char *a, char *b)
{
  const int npaths = count (a, "<path ");
  char **first, **second;
  int i, same = 0;

  if (npaths != count (b, "<path "))
    return 0;
  first = get_paths (a, npaths);
  second = get_paths (b, npaths);
  if (first && second)
    for (i = 0, same = 1; i < npaths && same; i++)
      same = strcmp (first[i], second[i]) == 0;
  free (first);
  free (second);
  return same;
}

/* The largest difference between two images in any of their bytes */
static int
largest_difference (cairo_surface_t *a, cairo_surface_t *b)
{
  const int size =
    cairo_image_surface_get_stride (a) * cairo_image_surface_get_height (a);
  const unsigned char *p = cairo_image_surface_get_data (a);
  const unsigned char *q = cairo_image_surface_get_data (b);
  int i, largest = 0;

  for (i = 0; i < size; i++)
    largest = MAX (largest, abs (p[i] - q[i]));
  return largest;
}

/* Draw the steps of the current device on a clear image in parts of some number of marks */
static cairo_surface_t *
replay_parts (int most)
{
  const double scale = PIXELS_PER_INCH / UNITS_PER_INCH;
  cairo_surface_t *image = new_image ();
  giza_replay_t replay;

  _giza_replay_start (&replay, Dev[id].drawing);
  do
    {
      cairo_t *context = cairo_create (image);

      cairo_scale (context, scale, scale);
      _giza_replay_part (&replay, context, most);
      CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
      cairo_destroy (context);
    }
  while (replay.next < length ());
  _giza_replay_end (&replay);
  cairo_surface_flush (image);
  return image;
}

/* A white image that a page can be painted on as on a file */
static cairo_surface_t *
new_paper (void)
{
  const double scale = PIXELS_PER_INCH / 72.;
  cairo_surface_t *image = new_image ();
  cairo_t *context = cairo_create (image);

  cairo_set_source_rgb (context, 1., 1., 1.);
  cairo_paint (context);
  cairo_destroy (context);
  cairo_surface_set_device_scale (image, scale, scale);
  return image;
}

/* An SVG page with many marks is painted in parts. It is the same as one that is painted
 * from a single recording, and its file has no more in it that could be drawn. */
static void
check_parts (void)
{
  const giza_page_t *page;
  cairo_surface_t *recording, *file, *whole, *parts;
  char *svg, *whole_svg;
  double width, height;
  cairo_t *context;

  open_device ("parts.svg/SVG");
  page = &Dev[id].page;
  draw_marks ();
  _giza_drawing_prune (Dev[id].drawing);
  CHECK (length () > 3000);

  whole = replay (0);
  parts = replay_parts (1000);
  CHECK (largest_difference (whole, parts) == 0);
  cairo_surface_destroy (whole);
  cairo_surface_destroy (parts);

  recording = _giza_page_begin (page);
  context = cairo_create (recording);
  _giza_drawing_replay (Dev[id].drawing, context);
  cairo_destroy (context);

  /* cairo makes an image of each recording to paint it on another one, so that pixels which
   * are partly covered are rounded once more. That is not so in a file. */
  whole = new_paper ();
  _giza_page_paint (page, recording, whole);
  parts = new_paper ();
  CHECK (_giza_page_paint_parts (page, Dev[id].drawing, parts) == CAIRO_STATUS_SUCCESS);
  cairo_surface_flush (whole);
  cairo_surface_flush (parts);
  CHECK (largest_difference (whole, parts) <= 4);
  cairo_surface_destroy (whole);
  cairo_surface_destroy (parts);

  _giza_page_file_size (page, &width, &height);
  file = cairo_svg_surface_create ("whole.svg", width, height);
#if CAIRO_VERSION >= CAIRO_VERSION_ENCODE(1, 16, 0)
  cairo_svg_surface_set_document_unit (file, CAIRO_SVG_UNIT_PT);
#endif
  _giza_page_paint (page, recording, file);
  cairo_surface_destroy (file);
  cairo_surface_finish (recording);
  cairo_surface_destroy (recording);
  cpgclos ();

  svg = slurp ("parts.svg");
  whole_svg = slurp ("whole.svg");
  CHECK (svg && count (svg, "<image ") == count (whole_svg, "<image "));
  CHECK (svg && whole_svg && have_same_paths (svg, whole_svg));
  free (svg);
  free (whole_svg);
}

/* PostScript has no holes. What is erased is removed there too. */
static void
check_postscript (void)
{
  cairo_surface_t *image;

  open_device ("p.ps/CPS");
  fill_box (2, 0.f, 1.f, 0.f, 1.f);
  fill_box (0, 0.4f, 0.6f, 0.4f, 0.6f);
  fill_box (0, 0.4f, 0.6f, 0.4f, 0.6f);
  CHECK (_giza_drawing_prune (Dev[id].drawing) == 0);
  CHECK (length () == 3);
  image = replay (0);
  CHECK (pixel_at (image, 0.5, 0.5) == 0xffffffff);
  cairo_surface_destroy (image);

  cpgeras ();
  CHECK (length () == 1);
  image = replay (0);
  CHECK (get_pixel (image, 0, 0) == 0xffffffff);
  cairo_surface_destroy (image);
  cpgclos ();
}

int
main (void)
{
  static const struct
  {
    const char *device, *name;
  } devices[] = {
    { "p.pdf/PDF", "p.pdf" },
    { "p.svg/SVG", "p.svg" },
  };
  size_t i;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  for (i = 0; i < sizeof (devices) / sizeof (devices[0]); i++)
    {
      const char *device = devices[i].device;
      const char *name = devices[i].name;

      check_line (device);
      check_circle (device);
      check_overlaps (device);
      check_labels (device, name);
      check_pile (device, name);
      check_long_outline (device, name);
      check_hole_in_paint (device);
      check_rounds (device);
      check_painted (device);
      check_cleared (device, name);
      check_viewport (device);
      check_containment (device);
      check_dashes (device);
      check_repeated (device);
      check_empty (device, name);
      check_time (device);
      check_stairs (device);
    }
  check_postscript ();
  check_parts ();
  return failures > 0;
}
