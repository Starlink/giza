/* giza - a scientific plotting library built on cairo
 *
 * The list of steps that a page of a PDF, SVG or PostScript file is kept as in PGPLOT's
 * page style: what is in it, and that drawing it again gives the same page.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-colour-private.h"
#include "giza-drawing-private.h"
#include "giza-transforms-private.h"

#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <setjmp.h>
#include <stdint.h>
#include <sys/stat.h>
#include <time.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-drawing-steps.dir"

/* PGPLOT's units of a page, and the pixels of its PNG files, in an inch */
#define UNITS_PER_INCH 1000.
#define PIXELS_PER_INCH 85.

/* A page that fits on the paper of every device: its width in inches, and its height
 * as a fraction of that */
#define PAGE_WIDTH 7.f
#define PAGE_ASPECT 0.8f

/* The size of the array for images, each way */
#define NPIXELS 4

/* Seconds that a plot of NPOINTS markers can take */
#define NPOINTS 100000
#define TIME_LIMIT 5.

/* The limits of what is drawn on an image, which is nothing if right < left */
typedef struct
{
  int left, right, top, bottom;
} limits_t;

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

static const giza_step_t *
last_step (void)
{
  const giza_drawing_t *drawing = Dev[id].drawing;

  return &drawing->steps[drawing->nsteps - 1];
}

/* Whether the pieces of the text of a step make up a string */
static int
has_text (const giza_step_t *step, const char *text)
{
  int i;

  for (i = 0; i < step->npieces; i++)
    {
      const char *piece = step->text + step->pieces[i].start;
      const size_t length = strlen (piece);

      if (length != (size_t) step->pieces[i].length || strncmp (text, piece, length) != 0)
        return 0;
      text += length;
    }
  return step->npieces > 0 && *text == '\0';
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

/* Draw the steps of the current device on a clear image */
static cairo_surface_t *
replay (double pixels_per_inch)
{
  const double scale = pixels_per_inch / UNITS_PER_INCH;
  cairo_surface_t *image =
    cairo_image_surface_create (CAIRO_FORMAT_ARGB32, (int) ceil (scale * Dev[id].width),
                                (int) ceil (scale * Dev[id].height));
  cairo_t *context = cairo_create (image);

  cairo_scale (context, scale, scale);
  _giza_drawing_replay (Dev[id].drawing, context);
  CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
  cairo_destroy (context);
  cairo_surface_flush (image);
  return image;
}

static uint32_t
get_pixel (cairo_surface_t *image, int x, int y)
{
  const unsigned char *row = cairo_image_surface_get_data (image)
    + y * cairo_image_surface_get_stride (image);
  uint32_t pixel;

  memcpy (&pixel, row + 4 * x, sizeof (pixel));
  return pixel;
}

/* The pixel of a replayed page at a point of the window */
static uint32_t
pixel_at (cairo_surface_t *image, double pixels_per_inch, double x, double y)
{
  cairo_matrix_transform_point (&Dev[id].Win.userCoords, &x, &y);
  return get_pixel (image, (int) (x * pixels_per_inch / UNITS_PER_INCH),
                    (int) (y * pixels_per_inch / UNITS_PER_INCH));
}

static limits_t
find_limits (cairo_surface_t *image)
{
  const int width = cairo_image_surface_get_width (image);
  const int height = cairo_image_surface_get_height (image);
  limits_t limits = { width, -1, height, -1 };
  int x, y;

  for (y = 0; y < height; y++)
    for (x = 0; x < width; x++)
      if (get_pixel (image, x, y) != 0)
        {
          limits.left = MIN (limits.left, x);
          limits.right = MAX (limits.right, x);
          limits.top = MIN (limits.top, y);
          limits.bottom = MAX (limits.bottom, y);
        }
  return limits;
}

/* Each call of PGPLOT that draws one thing adds one step */
static void
check_kinds (const char *device)
{
  float data[NPIXELS * NPIXELS];
  const giza_step_t *step;
  int i;

  for (i = 0; i < NPIXELS * NPIXELS; i++)
    data[i] = (float) i;

  open_device (device);
  new_steps ();

  draw_line (0.1f, 0.1f, 0.9f, 0.9f);
  CHECK (new_steps () == 1);
  CHECK (last_step ()->kind == GIZA_STEP_LINE);

  cpgrect (0.2f, 0.4f, 0.2f, 0.4f);
  CHECK (new_steps () == 1);
  CHECK (last_step ()->kind == GIZA_STEP_FILL);

  cpgptxt (0.5f, 0.5f, 0.f, 0.f, "word");
  CHECK (new_steps () == 1);
  step = last_step ();
  CHECK (step->kind == GIZA_STEP_TEXT);
  CHECK (has_text (step, "word"));
  CHECK (step->font && strcmp (step->font->family, Dev[id].Font->family) == 0);

  cpgswin (0.5f, NPIXELS + 0.5f, 0.5f, NPIXELS + 0.5f);
  cpggray (data, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, 16.f, 0.f, tr);
  CHECK (new_steps () == 1);
  CHECK (last_step ()->kind == GIZA_STEP_IMAGE);

  /* a pen that only moves draws nothing */
  cpgmove (1.f, 1.f);
  CHECK (new_steps () == 0);

  /* nothing is kept of what is erased */
  cpgeras ();
  CHECK (_giza_drawing_length (Dev[id].drawing) == 1);
  step = last_step ();
  CHECK (step->kind == GIZA_STEP_CLEAR);
  CHECK (step->pen->colour_index == 0);
  CHECK (step->pen->colour[0] == 1. && step->pen->colour[3] == 1.);
  cpgclos ();
}

/* An image keeps the number of the color of each pixel, and its own copy of
 * the pixels */
static void
check_image (const char *device)
{
  float data[NPIXELS * NPIXELS];
  int numbers[NPIXELS * NPIXELS];
  const giza_step_image_t *image;
  int i, low, high;

  for (i = 0; i < NPIXELS * NPIXELS; i++)
    {
      data[i] = (float) i;
      numbers[i] = i % 5 + 1;
    }

  open_device (device);
  cpgswin (0.5f, NPIXELS + 0.5f, 0.5f, NPIXELS + 0.5f);
  cpgqcir (&low, &high);
  cpgimag (data, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, 0.f, NPIXELS * NPIXELS - 1, tr);
  image = last_step ()->image;
  CHECK (image && image->indices && image->pixels);
  if (image && image->indices)
    {
      CHECK (image->indices[0] == low && image->indices[NPIXELS * NPIXELS - 1] == high);
      for (i = 0; i < NPIXELS * NPIXELS; i++)
        {
          const uint32_t pixel = get_pixel (image->pixels, i % NPIXELS, i / NPIXELS);
          const double *colour = _giza_colours ()->index[image->indices[i]];

          CHECK (pixel >> 24 == 255);
          CHECK (((pixel >> 16) & 255) == (uint32_t) (colour[0] * 255.));
          CHECK (((pixel >> 8) & 255) == (uint32_t) (colour[1] * 255.));
          CHECK ((pixel & 255) == (uint32_t) (colour[2] * 255.));
        }
    }

  cpgpixl (numbers, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, 1.f, 2.f, 1.f, 2.f);
  image = last_step ()->image;
  CHECK (image && image->indices);
  for (i = 0; image && image->indices && i < NPIXELS * NPIXELS; i++)
    CHECK (image->indices[i] == numbers[i]);

  /* a number that no color has is that of color 1 */
  numbers[0] = -1;
  numbers[1] = GIZA_COLOUR_INDEX_LAST + 1;
  numbers[2] = 65536;
  numbers[3] = 1;
  cpgpixl (numbers, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, 1.f, 2.f, 1.f, 2.f);
  image = last_step ()->image;
  CHECK (image && image->indices);
  for (i = 0; image && image->indices && i < 4; i++)
    {
      CHECK (image->indices[i] == 1);
      CHECK (get_pixel (image->pixels, i, 0) == get_pixel (image->pixels, 3, 0));
    }
  cpgclos ();
}

/* How far a string takes the current point, in the units of the device */
static double
measure_advance (const char *text)
{
  double x, y;

  giza_qtextlen (GIZA_UNITS_DEVICE, text, &x, &y);
  return x;
}

/* The current point is after the text that has been drawn, at any angle */
static void
check_advance (const char *device)
{
  const double angles[] = { 0., 0.5, -2. };
  const double length = (open_device (device), cpgsch (4.f), measure_advance ("Word"));
  size_t i;

  CHECK (length > 0.);
  for (i = 0; i < sizeof (angles) / sizeof (angles[0]); i++)
    {
      const double start_x = 0.5 * Dev[id].width, start_y = 0.5 * Dev[id].height;
      cairo_matrix_t matrix;
      double x, y;

      cairo_save (Dev[id].context);
      cairo_identity_matrix (Dev[id].context);
      cairo_get_font_matrix (Dev[id].context, &matrix);
      cairo_matrix_rotate (&matrix, angles[i]);
      cairo_set_font_matrix (Dev[id].context, &matrix);
      cairo_move_to (Dev[id].context, start_x, start_y);
      _giza_ink_text ("Word");
      cairo_get_current_point (Dev[id].context, &x, &y);
      /* cairo has the metrics of rotated text in whole pixels on an image */
      CHECK (fabs (x - start_x - length * cos (angles[i])) < 2.);
      CHECK (fabs (y - start_y - length * sin (angles[i])) < 2.);
      cairo_new_path (Dev[id].context);
      cairo_restore (Dev[id].context);
    }
  cpgclos ();
}

/* The limits of a string on a PNG file, whose page is transparent until then */
static limits_t
find_text_on_image (const char *text)
{
  limits_t limits;

  open_device ("p.png/PNG");
  cpgpap (PAGE_WIDTH, PAGE_ASPECT);
  cpgsch (8.f);
  cpgptxt (0.2f, 0.4f, 0.f, 0.f, text);
  cairo_surface_flush (Dev[id].surface);
  limits = find_limits (Dev[id].surface);
  cpgclos ();
  return limits;
}

/* The parts of a string follow one another as they do on a PNG file */
static void
check_script (const char *device)
{
  const char *const text = "A\\u2\\dB";
  const char *const parts[] = { "A", "2", "B" };
  const limits_t expected = find_text_on_image (text);
  cairo_surface_t *image;
  limits_t limits;
  int i, first;

  open_device (device);
  cpgpap (PAGE_WIDTH, PAGE_ASPECT);
  cpgsch (8.f);
  first = _giza_drawing_length (Dev[id].drawing);
  cpgptxt (0.2f, 0.4f, 0.f, 0.f, text);
  CHECK (_giza_drawing_length (Dev[id].drawing) == first + 3);
  if (_giza_drawing_length (Dev[id].drawing) == first + 3)
    {
      const giza_step_t *const steps = &Dev[id].drawing->steps[first];
      const giza_step_piece_t *const a = steps[0].pieces, *const two = steps[1].pieces;
      const giza_step_piece_t *const b = steps[2].pieces;

      for (i = 0; i < 3; i++)
        CHECK (steps[i].kind == GIZA_STEP_TEXT && has_text (&steps[i], parts[i]));
      CHECK (fabs (two->x - a->x - measure_advance ("A")) < 0.01);
      CHECK (fabs (b->x - a->x - measure_advance ("A\\u2\\d")) < 0.01);
      CHECK (two->y < a->y);
      CHECK (fabs (b->y - a->y) < 0.01);
      CHECK (steps[1].font->matrix.xx < steps[0].font->matrix.xx);
    }

  /* a PNG file has the space of each character in whole pixels */
  image = replay (PIXELS_PER_INCH);
  limits = find_limits (image);
  CHECK (abs (limits.left - expected.left) <= 2);
  CHECK (abs (limits.right - expected.right) <= 2);
  CHECK (abs (limits.top - expected.top) <= 2);
  CHECK (abs (limits.bottom - expected.bottom) <= 2);
  cairo_surface_destroy (image);
  cpgclos ();
}

/* A page is output only if something on it is in the clip */
static void
check_outside (const char *device, const char *name)
{
  char second[64];

  snprintf (second, sizeof (second), "%.*s_2%s", (int) strcspn (name, "."), name,
            strchr (name, '.'));
  remove (name);
  remove (second);

  open_device (device);
  CHECK (!_giza_drawing_has_ink (Dev[id].drawing));
  draw_line (1.1f, 0.1f, 1.1f, 0.9f);
  cpgrect (-0.1f, -0.05f, 0.2f, 0.4f);
  cpgptxt (0.5f, 0.5f, 0.f, 0.f, " ");
  CHECK (_giza_drawing_length (Dev[id].drawing) > 0);
  CHECK (!_giza_drawing_has_ink (Dev[id].drawing));

  cpgpage ();
  CHECK (Dev[id].pages == 0);
  CHECK (_giza_drawing_length (Dev[id].drawing) == 0);
  draw_line (0.9f, 0.1f, 1.1f, 0.9f);
  CHECK (_giza_drawing_has_ink (Dev[id].drawing));
  cpgpage ();
  CHECK (Dev[id].pages == 1);
  cpgclos ();
  CHECK (access (name, F_OK) == 0 && access (second, F_OK) != 0);

  /* without a clip it is the edge of the page that counts */
  open_device (device);
  cpgsclp (0);
  draw_line (1.1f, 0.1f, 1.1f, 0.9f);
  CHECK (_giza_drawing_has_ink (Dev[id].drawing));
  cpgeras ();
  cpgpage ();
  draw_line (2.f, 0.1f, 2.f, 0.9f);
  CHECK (!_giza_drawing_has_ink (Dev[id].drawing));
  cpgclos ();
  CHECK (access (second, F_OK) != 0);
}

/* What has been erased is not in the file. What is drawn is compressed in a PDF file,
 * so only an SVG file can be searched for its color. */
static void
check_erased (const char *device, const char *name)
{
  int i;

  for (i = 0; i < 2; i++)
    {
      char *text;

      open_device (device);
      cpgsci (2);
      draw_line (0.1f, 0.1f, 0.9f, 0.9f);
      if (i == 1)
        cpgeras ();
      CHECK (_giza_drawing_has_ink (Dev[id].drawing));
      cpgsci (4);
      draw_line (0.1f, 0.9f, 0.9f, 0.1f);
      cpgclos ();

      text = slurp (name);
      CHECK (text != NULL);
      if (strstr (name, ".svg"))
        {
          /* there are no blanks in the files of Cairo before 1.17.6 */
          CHECK (count (text, "rgb(100%, 0%, 0%)") + count (text, "rgb(100%,0%,0%)") == (i == 0));
          CHECK (count (text, "rgb(0%, 0%, 100%)") + count (text, "rgb(0%,0%,100%)") == 1);
        }
      free (text);
    }

  /* also if nothing else is on the page */
  open_device (device);
  cpgeras ();
  CHECK (_giza_drawing_has_ink (Dev[id].drawing));
  cpgclos ();
}

/* Text, markers and images are not clipped as lines are. What is drawn after
 * them is clipped as it was before. */
static void
check_clip (const char *device)
{
  const float x = 1.f, y = 1.f, data[4] = { 0.f, 1.f, 2.f, 3.f };
  giza_box_t clip;

  open_device (device);
  draw_line (0.f, 0.f, 1.f, 1.f);
  clip = last_step ()->pen->clip;
  CHECK (fabs (clip.x1 - 0.1 * Dev[id].width) < 0.01);
  CHECK (fabs (clip.x2 - 0.9 * Dev[id].width) < 0.01);
  CHECK (fabs (clip.y1 - 0.1 * Dev[id].height) < 0.01);
  CHECK (fabs (clip.y2 - 0.9 * Dev[id].height) < 0.01);

  cpgptxt (0.5f, 0.5f, 0.f, 0.f, "word");
  CHECK (fabs (last_step ()->pen->clip.x1) < 0.01);
  CHECK (fabs (last_step ()->pen->clip.x2 - Dev[id].width) < 0.01);
  draw_line (0.f, 0.f, 1.f, 1.f);
  CHECK (memcmp (&last_step ()->pen->clip, &clip, sizeof (clip)) == 0);

  cpgpt (1, &x, &y, 4);
  CHECK (last_step ()->pen->clip.x2 >= Dev[id].width);
  draw_line (0.f, 0.f, 1.f, 1.f);
  CHECK (memcmp (&last_step ()->pen->clip, &clip, sizeof (clip)) == 0);

  cpggray (data, 2, 2, 1, 2, 1, 2, 3.f, 0.f, tr);
  CHECK (fabs (last_step ()->pen->clip.x2 - clip.x2) < 0.01);
  cpgeras ();
  CHECK (last_step ()->pen->clip.x2 >= Dev[id].width);
  draw_line (0.f, 0.f, 1.f, 1.f);
  CHECK (memcmp (&last_step ()->pen->clip, &clip, sizeof (clip)) == 0);
  cpgclos ();
}

/* The lines of a hatched circle end at its edge, and there are none outside */
static void
check_hatching (const char *device)
{
  const double pixels_per_inch = 100.;
  double x = 0.5, y = 0.5, edge_x = 0.7, edge_y = 0.5, radius;
  cairo_surface_t *image;
  int column, row, inside = 0, near_edge = 0, outside = 0, blank = 0;

  open_device (device);
  cpgwnad (0.f, 1.f, 0.f, 1.f);
  cpgsfs (3);
  new_steps ();
  cpgcirc (0.5f, 0.5f, 0.2f);
  CHECK (new_steps () == 1);
  CHECK (last_step ()->kind == GIZA_STEP_LINE && last_step ()->outline);

  cairo_matrix_transform_point (&Dev[id].Win.userCoords, &x, &y);
  cairo_matrix_transform_point (&Dev[id].Win.userCoords, &edge_x, &edge_y);
  x *= pixels_per_inch / UNITS_PER_INCH;
  y *= pixels_per_inch / UNITS_PER_INCH;
  radius = (edge_x * pixels_per_inch / UNITS_PER_INCH) - x;

  image = replay (pixels_per_inch);
  for (row = 0; row < cairo_image_surface_get_height (image); row++)
    for (column = 0; column < cairo_image_surface_get_width (image); column++)
      {
        const double distance = hypot (column + 0.5 - x, row + 0.5 - y);
        const int drawn = get_pixel (image, column, row) != 0;

        if (distance > radius + 1.)
          outside += drawn;
        else if (distance < radius - 1.)
          {
            inside += drawn;
            blank += !drawn;
            near_edge += drawn && distance > 0.95 * radius;
          }
      }
  cairo_surface_destroy (image);
  CHECK (outside == 0);
  CHECK (inside > 0 && blank > 0 && near_edge > 0);
  cpgclos ();
}

/* A circle with a negative radius is that with the positive one, in each fill style */
static void
check_negative_radius (const char *device)
{
  int style, column, row, i;

  for (style = 1; style <= 4; style++)
    {
      cairo_surface_t *images[2];
      int drawn = 0, different = 0;

      for (i = 0; i < 2; i++)
        {
          open_device (device);
          cpgwnad (0.f, 1.f, 0.f, 1.f);
          cpgsfs (style);
          cpgcirc (0.5f, 0.5f, i == 0 ? 0.2f : -0.2f);
          images[i] = replay (100.);
          cpgclos ();
        }
      for (row = 0; row < cairo_image_surface_get_height (images[0]); row++)
        for (column = 0; column < cairo_image_surface_get_width (images[0]); column++)
          {
            drawn += get_pixel (images[0], column, row) != 0;
            different += get_pixel (images[0], column, row) != get_pixel (images[1], column, row);
          }
      CHECK (drawn > 0 && different == 0);
      cairo_surface_destroy (images[0]);
      cairo_surface_destroy (images[1]);
    }
}

/* A step keeps the color that it was drawn in, and the style of its line */
static void
check_pens (const char *device)
{
  const double pixels_per_inch = 100.;
  const giza_step_t *steps;
  cairo_surface_t *image;

  open_device (device);
  cpgslw (20);
  cpgsci (2);
  cpgscr (2, 1.f, 0.f, 0.f);
  draw_line (0.f, 0.25f, 1.f, 0.25f);
  draw_line (0.f, 0.3f, 1.f, 0.3f);
  cpgscr (2, 0.f, 0.f, 1.f);
  draw_line (0.f, 0.75f, 1.f, 0.75f);
  cpgsls (2);
  cpgslw (3);
  draw_line (0.f, 0.5f, 1.f, 0.5f);

  steps = Dev[id].drawing->steps;
  CHECK (_giza_drawing_length (Dev[id].drawing) == 4);
  CHECK (steps[0].pen == steps[1].pen);
  CHECK (steps[0].pen->colour_index == 2 && steps[2].pen->colour_index == 2);
  CHECK (steps[0].pen->colour[0] == 1. && steps[0].pen->colour[2] == 0.);
  CHECK (steps[2].pen->colour[0] == 0. && steps[2].pen->colour[2] == 1.);
  CHECK (steps[2].pen->ndashes == 0 && steps[3].pen->ndashes == 2);
  CHECK (steps[3].pen->line_width < steps[2].pen->line_width);

  image = replay (pixels_per_inch);
  CHECK (pixel_at (image, pixels_per_inch, 0.5, 0.25) == 0xffff0000);
  CHECK (pixel_at (image, pixels_per_inch, 0.5, 0.75) == 0xff0000ff);
  cairo_surface_destroy (image);
  cpgclos ();
}

/* Close a device from whose plot something is missing. There is one message, and the
 * program can ask for the reason. */
static void
close_with_error (const char *name, cairo_status_t reason)
{
  char expected[256], error[256];
  int length = sizeof (error);
  char *text;

  catch_messages ();
  cpgclos ();
  text = caught_messages ();
  CHECK (count (text, name) == 1);
  free (text);

  snprintf (expected, sizeof (expected), "%s: %s", name, cairo_status_to_string (reason));
  cpgqinf ("WRITE ERROR", error, &length);
  CHECK (strcmp (error, expected) == 0);
}

/* An image that cannot be kept is missing from the plot, and nothing else is */
static void
check_missing (const char *device, const char *name)
{
  /* the largest image that cairo can have is 32767 pixels wide */
  const int width = 40000;
  float *data = calloc ((size_t) width, sizeof (*data));

  CHECK (data != NULL);
  if (!data)
    return;

  data[0] = 1.f;
  open_device (device);
  cpgswin (0.5f, (float) width + 0.5f, 0.5f, 1.5f);
  cpggray (data, width, 1, 1, width, 1, 1, 1.f, 0.f, tr);
  CHECK (_giza_drawing_length (Dev[id].drawing) == 0);
  draw_line (1.f, 0.5f, (float) width, 1.5f);
  CHECK (_giza_drawing_length (Dev[id].drawing) == 1);
  close_with_error (name, CAIRO_STATUS_INVALID_SIZE);
  free (data);
}

/* A line with more dashes than a pen has room for is missing, and is not a solid one */
static void
check_many_dashes (const char *device, const char *name)
{
  const double dashes[GIZA_MAX_DASHES + 1] = { 1., 2., 3., 4., 5., 6., 7., 8., 9. };
  int n;

  open_device (device);
  _giza_set_trans (GIZA_TRANS_IDEN);
  for (n = GIZA_MAX_DASHES; n <= GIZA_MAX_DASHES + 1; n++)
    {
      cairo_set_dash (Dev[id].context, dashes, n, 0.);
      cairo_move_to (Dev[id].context, 0., 0.);
      cairo_line_to (Dev[id].context, 1., 1.);
      _giza_ink_stroke (0);
      CHECK (_giza_drawing_length (Dev[id].drawing) == 1);
      CHECK (last_step ()->pen->ndashes == GIZA_MAX_DASHES);
    }
  close_with_error (name, CAIRO_STATUS_INVALID_DASH);
}

/* After an error of the context nothing more can be drawn on the page. This one comes
 * from the matrix of an image, and there can be something on the page before it. */
static void
check_bad_context (const char *device, const char *name)
{
  const float data[4] = { 0.f, 1.f, 2.f, 3.f }, no_place[6] = { 0.f };
  int before;

  for (before = 0; before < 2; before++)
    {
      open_device (device);
      if (before)
        draw_line (0.f, 0.f, 1.f, 1.f);
      cpggray (data, 2, 2, 1, 2, 1, 2, 3.f, 0.f, no_place);
      draw_line (0.f, 1.f, 1.f, 0.f);
      CHECK (_giza_drawing_length (Dev[id].drawing) == before);
      close_with_error (name, CAIRO_STATUS_INVALID_MATRIX);
    }
}

/* Many markers do not take long. They are close to each other, as cairo itself is slow
 * if an SVG page has them all over it. */
static void
check_time (const char *device)
{
  float *x = malloc (NPOINTS * sizeof (*x));
  float *y = malloc (NPOINTS * sizeof (*y));
  const clock_t start = clock ();
  int i;

  CHECK (x && y);
  if (x && y)
    {
      for (i = 0; i < NPOINTS; i++)
        {
          x[i] = 0.4f + (float) (i % 400) / 3000.f;
          y[i] = 0.4f + (float) (i / 400) / 2000.f;
        }
      open_device (device);
      cpgpt (NPOINTS, x, y, 1);
      CHECK (_giza_drawing_length (Dev[id].drawing) == NPOINTS);
      cpgclos ();
      CHECK ((double) (clock () - start) / CLOCKS_PER_SEC < TIME_LIMIT);
    }
  free (x);
  free (y);
}

/* Which files have a list, and which of them leave holes. A file with Giza's own page has
 * none. */
static void
check_others (void)
{
  static const struct
  {
    const char *device;
    int listed, holes;
  } devices[] = {
    { "p.pdf/PDF", 1, 1 }, { "p.pdf/VPDF", 1, 1 }, { "p.svg/SVG", 1, 1 },
    { "p.svg/VSVG", 1, 1 }, { "p.ps/PS", 1, 0 }, { "p.ps/VPS", 1, 0 },
    { "p.ps/CPS", 1, 0 }, { "p.ps/VCPS", 1, 0 }, { "p.png/PNG", 0, 0 },
    { "p.png/TPNG", 0, 0 }
  };
  size_t i;

  for (i = 0; i < sizeof (devices) / sizeof (devices[0]); i++)
    {
      open_device (devices[i].device);
      CHECK ((Dev[id].drawing != NULL) == devices[i].listed);
      CHECK (Dev[id].page.holes == devices[i].holes);
      cpgclos ();
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  open_device ("p.pdf/PDF");
  CHECK (Dev[id].drawing == NULL);
  cpgclos ();
  open_device ("p.svg/SVG");
  CHECK (Dev[id].drawing == NULL);
  cpgclos ();
  open_device ("p.ps/PS");
  CHECK (Dev[id].drawing == NULL);
  cpgclos ();
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
}

static jmp_buf way_out;

static void
jump_out (void *closure)
{
  (void) closure;
  longjmp (way_out, 1);
}

/* A jump out of closing a device, here while its context is destroyed, leaves no pointer to what is
 * not there any more */
static void
check_jump (const char *device)
{
  static const cairo_user_data_key_t key;

  open_device (device);
  CHECK (cairo_set_user_data (Dev[id].context, &key, &way_out, jump_out) == CAIRO_STATUS_SUCCESS);
  if (setjmp (way_out) == 0)
    {
      cpgclos ();
      CHECK (0);
    }
  CHECK (!Dev[id].deviceOpen && Dev[id].context == NULL);
}

int
main (void)
{
  static const struct
  {
    const char *device, *name;
  } devices[] = {
    { "p.pdf/PDF", "p.pdf" },
    { "p.pdf/VPDF", "p.pdf" },
    { "p.svg/SVG", "p.svg" },
    { "p.svg/VSVG", "p.svg" },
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

      check_kinds (device);
      check_image (device);
      check_advance (device);
      check_script (device);
      check_outside (device, devices[i].name);
      check_erased (device, devices[i].name);
      check_clip (device);
      check_hatching (device);
      check_negative_radius (device);
      check_jump (device);
      check_pens (device);
      check_missing (device, devices[i].name);
      check_many_dashes (device, devices[i].name);
      check_bad_context (device, devices[i].name);
      check_time (device);
    }
  check_advance ("p.png/PNG");
  check_advance ("p.ps/PS");
  check_others ();
  return failures > 0;
}
