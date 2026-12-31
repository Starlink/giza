/* giza - a scientific plotting library built on cairo
 *
 * The picture of a window: that it does not matter in how many parts its steps come, or at
 * what size they were painted first.
 */
#include "check.h"
#include "every-step.h"
#include "giza-private.h"
#include "giza-window-sheet.h"
#include "giza-drawing-file-private.h"

#include <math.h>
#include <stdint.h>
#include <time.h>

#define UNITS_PER_INCH 1000.
#define WIDTH 780
#define HEIGHT 512
#define BACKGROUND UINT32_C (0xff336699)

/* The pieces of a line that is painted part by part, and of one for which that saves much time */
#define LONG_LINE 5000
#define LONGER_LINE 20000

static const double background[3] = { 0.2, 0.4, 0.6 };
static const int sizes[3][2] = { { WIDTH, HEIGHT }, { 1560, 1024 }, { 1000, 400 } };

/* A line through samples of noise */
static void
draw_noise (int n)
{
  float *x = malloc (n * sizeof (*x)), *y = malloc (n * sizeof (*y));
  unsigned int noise = 1;
  int i;

  CHECK (x && y);
  for (i = 0; x && y && i < n; i++)
    {
      noise = noise * 1103515245u + 12345u;
      x[i] = (float) i / n;
      y[i] = (float) (noise >> 16 & 0x7fff) / 32768.f;
    }
  if (x && y)
    cpgline (n, x, y);
  free (x);
  free (y);
}

/* The steps of the current page as the bytes that a program sends */
static unsigned char *
encode_page (size_t *length)
{
  giza_saved_page_t page;
  const giza_saved_file_t file = { 1, &page };
  unsigned char *list = NULL;

  page.width = Dev[id].page.width;
  page.height = Dev[id].page.height;
  page.drawing = Dev[id].drawing;
  CHECK (_giza_saved_encode (&file, &list, length) == 0);
  return list;
}

/* A page of 780 by 512 units with steps of every kind, as the bytes that a program sends */
static unsigned char *
make_list (size_t *length)
{
  const giza_drawing_t *drawing;
  unsigned char *list;
  int i, kinds[GIZA_STEP_CLEAR + 1] = { 0 };

  CHECK (cpgopen ("test-window-sheet.pdf/PDF") > 0);
  cpgpap (WIDTH / 1000.f, (float) HEIGHT / WIDTH);
  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
  cpgswin (0.f, 1.f, 0.f, 1.f);
  draw_page ();
  cpgsci (4);
  draw_noise (LONG_LINE);
  CHECK (Dev[id].width == WIDTH && Dev[id].height == HEIGHT);
  drawing = Dev[id].drawing;
  for (i = 0; i < drawing->nsteps; i++)
    kinds[drawing->steps[i].kind]++;
  for (i = 0; i <= GIZA_STEP_CLEAR; i++)
    CHECK (kinds[i] > 0);
  list = encode_page (length);
  cpgclos ();
  return list;
}

/* The same steps again, for each of those who own them */
static giza_drawing_t *
copy_steps (const unsigned char *list, size_t length)
{
  giza_saved_file_t file;
  giza_drawing_t *steps;

  CHECK (_giza_saved_decode (list, length, &file) == 0);
  steps = file.pages[0].drawing;
  file.pages[0].drawing = NULL;
  _giza_saved_free (&file);
  return steps;
}

/* Adds the steps in some number of parts, or one by one for 0 */
static void
add_in_parts (giza_sheet_t *sheet, giza_drawing_t *steps, int nparts)
{
  const int n = nparts > 0 ? nparts : steps->nsteps;
  int i, next = 0;

  CHECK (steps->nsteps > 3);
  for (i = 0; i < n; i++)
    {
      giza_drawing_t *part = _giza_drawing_create (0);

      for (; next < steps->nsteps * (i + 1) / n; next++)
        CHECK (_giza_drawing_add (part, steps->steps[next]));
      CHECK (_giza_sheet_add (sheet, part) == 0);
    }
  steps->nsteps = 0;
  _giza_drawing_destroy (steps);
}

static uint32_t
pixel (cairo_surface_t *picture, int x, int y)
{
  uint32_t value;

  cairo_surface_flush (picture);
  memcpy (&value, cairo_image_surface_get_data (picture)
          + y * cairo_image_surface_get_stride (picture) + 4 * x, 4);
  return value;
}

static int
same_pictures (cairo_surface_t *a, cairo_surface_t *b)
{
  const int width = cairo_image_surface_get_width (a);
  const int height = cairo_image_surface_get_height (a);
  int y;

  cairo_surface_flush (a);
  cairo_surface_flush (b);
  if (width != cairo_image_surface_get_width (b) || height != cairo_image_surface_get_height (b))
    return 0;
  for (y = 0; y < height; y++)
    if (memcmp (cairo_image_surface_get_data (a) + y * cairo_image_surface_get_stride (a),
                cairo_image_surface_get_data (b) + y * cairo_image_surface_get_stride (b),
                4 * (size_t) width) != 0)
      return 0;
  return 1;
}

/* The same steps as they are drawn on the image of a PNG page, over the background */
static cairo_surface_t *
draw_on_image (const giza_drawing_t *steps, int width, int height, double scale)
{
  cairo_surface_t *image = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, width, height);
  cairo_t *context = cairo_create (image);
  giza_drawing_t list = *steps;

  list.holes = 0;
  cairo_set_source_rgb (context, background[0], background[1], background[2]);
  cairo_paint (context);
  cairo_scale (context, scale, scale);
  _giza_drawing_replay (&list, context);
  CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
  cairo_destroy (context);
  return image;
}

static giza_sheet_t *
make_sheet (const int size[2])
{
  giza_sheet_t *sheet = _giza_sheet_create (WIDTH, HEIGHT, UNITS_PER_INCH, background);

  CHECK (sheet != NULL);
  CHECK (_giza_sheet_resize (sheet, size[0], size[1]) == 0);
  CHECK (cairo_image_surface_get_width (_giza_sheet_picture (sheet)) == size[0]);
  CHECK (cairo_image_surface_get_height (_giza_sheet_picture (sheet)) == size[1]);
  return sheet;
}

/* The corners of a picture whose shape is not that of the page */
static void
check_margin (cairo_surface_t *picture)
{
  const int right = cairo_image_surface_get_width (picture) - 1;
  const int bottom = cairo_image_surface_get_height (picture) - 1;

  CHECK (pixel (picture, 0, 0) == BACKGROUND);
  CHECK (pixel (picture, right, 0) == BACKGROUND);
  CHECK (pixel (picture, 0, bottom) == BACKGROUND);
  CHECK (pixel (picture, right, bottom) == BACKGROUND);
  /* the page itself is erased in white */
  CHECK (pixel (picture, right / 2, 1) == UINT32_C (0xffffffff));
}

/* Any number of parts gives the same picture, which is also that after a change of the size */
static void
check_parts (const unsigned char *list, size_t length)
{
  static const int nparts[3] = { 1, 3, 0 };
  giza_sheet_t *sheets[3];
  int i, j;

  for (i = 0; i < 3; i++)
    {
      const int *other = sizes[(i + 1) % 3];
      const double scale = MIN ((double) sizes[i][0] / WIDTH, (double) sizes[i][1] / HEIGHT);

      for (j = 0; j < 3; j++)
        {
          sheets[j] = make_sheet (sizes[i]);
          add_in_parts (sheets[j], copy_steps (list, length), nparts[j]);
        }
      for (j = 1; j < 3; j++)
        CHECK (same_pictures (_giza_sheet_picture (sheets[0]), _giza_sheet_picture (sheets[j])));

      if (scale == 1. || scale == 2.)
        {
          giza_drawing_t *steps = copy_steps (list, length);
          cairo_surface_t *image = draw_on_image (steps, sizes[i][0], sizes[i][1], scale);

          CHECK (same_pictures (image, _giza_sheet_picture (sheets[0])));
          cairo_surface_destroy (image);
          _giza_drawing_destroy (steps);
        }
      else
        check_margin (_giza_sheet_picture (sheets[0]));

      CHECK (_giza_sheet_resize (sheets[1], other[0], other[1]) == 0);
      CHECK (!same_pictures (_giza_sheet_picture (sheets[0]), _giza_sheet_picture (sheets[1])));
      CHECK (_giza_sheet_resize (sheets[1], sizes[i][0], sizes[i][1]) == 0);
      CHECK (same_pictures (_giza_sheet_picture (sheets[0]), _giza_sheet_picture (sheets[1])));
      for (j = 0; j < 3; j++)
        _giza_sheet_destroy (sheets[j]);
    }
}

/* Seconds that the processor has worked */
static double
work_seconds (void)
{
  return (double) clock () / CLOCKS_PER_SEC;
}

/* The steps of a page that has only a line with many pieces */
static unsigned char *
make_noise (int n, size_t *length)
{
  unsigned char *list;

  CHECK (cpgopen ("test-window-sheet.pdf/PDF") > 0);
  cpgpap (WIDTH / 1000.f, (float) HEIGHT / WIDTH);
  cpgsvp (0.f, 1.f, 0.f, 1.f);
  cpgswin (0.f, 1.f, 0.f, 1.f);
  draw_noise (n);
  list = encode_page (length);
  cpgclos ();
  return list;
}

/* A line with very many pieces takes much less time than cairo needs for it, and has the same
 * pixels */
static void
check_long_line (void)
{
  giza_sheet_t *sheet = make_sheet (sizes[0]);
  cairo_surface_t *image;
  giza_drawing_t *steps;
  unsigned char *list;
  size_t length = 0;
  double start, for_image, for_sheet;

  list = make_noise (LONGER_LINE, &length);
  if (!list)
    return;
  steps = copy_steps (list, length);

  start = work_seconds ();
  image = draw_on_image (steps, WIDTH, HEIGHT, 1.);
  for_image = work_seconds () - start;
  start = work_seconds ();
  CHECK (_giza_sheet_add (sheet, steps) == 0);
  for_sheet = work_seconds () - start;

  fprintf (stderr, "%d pieces: %.2f s, and %.2f s at once\n", LONGER_LINE, for_sheet, for_image);
  CHECK (for_sheet < 0.7 * for_image);
  CHECK (same_pictures (image, _giza_sheet_picture (sheet)));
  cairo_surface_destroy (image);
  _giza_sheet_destroy (sheet);
  free (list);
}

/* The same line inside of two rectangles. The pixels at their sides depend on how cairo strokes
 * all of the line at once. */
static void
check_line_in_outline (void)
{
  static const double corners[8][2] = {
    { 31.3, 40.1 }, { 444.6, 40.1 }, { 444.6, 398.7 }, { 31.3, 398.7 },
    { 449.9, 43.8 }, { 750.1, 43.8 }, { 750.1, 501.4 }, { 449.9, 501.4 }
  };
  giza_sheet_t *sheet = make_sheet (sizes[0]);
  cairo_surface_t *image;
  giza_drawing_t *steps;
  giza_step_path_t *outline = calloc (1, sizeof (*outline));
  cairo_path_data_t *data = calloc (16, sizeof (*data));
  unsigned char *list;
  size_t length = 0;
  int i;

  list = make_noise (LONG_LINE, &length);
  if (!list)
    return;
  steps = copy_steps (list, length);
  for (i = 0; i < 8; i++)
    {
      data[2 * i].header.type = i % 4 == 0 ? CAIRO_PATH_MOVE_TO : CAIRO_PATH_LINE_TO;
      data[2 * i].header.length = 2;
      data[2 * i + 1].point.x = corners[i][0];
      data[2 * i + 1].point.y = corners[i][1];
    }
  outline->references = 1;
  outline->cairo.data = data;
  outline->cairo.num_data = outline->size = 16;
  outline->last = 14;
  steps->steps[steps->nsteps - 1].outline = outline;

  image = draw_on_image (steps, WIDTH, HEIGHT, 1.);
  CHECK (_giza_sheet_add (sheet, steps) == 0);
  CHECK (same_pictures (image, _giza_sheet_picture (sheet)));
  cairo_surface_destroy (image);
  _giza_sheet_destroy (sheet);
  free (list);
}

/* Steps that are added do not make those before them darker, as painting them twice would: a
 * pixel at the edge of a line has only a part of its color. Here nothing erases the page. */
static void
check_only_new (const unsigned char *list, size_t length)
{
  giza_sheet_t *sheets[2];
  int i;

  for (i = 0; i < 2; i++)
    {
      giza_drawing_t *steps = copy_steps (list, length);

      CHECK (steps->nsteps > 1);
      _giza_clear_step (&steps->steps[0]);
      steps->nsteps--;
      memmove (steps->steps, steps->steps + 1, (size_t) steps->nsteps * sizeof (*steps->steps));
      sheets[i] = make_sheet (sizes[0]);
      add_in_parts (sheets[i], steps, i);
    }
  CHECK (pixel (_giza_sheet_picture (sheets[0]), 1, 1) == BACKGROUND);
  CHECK (same_pictures (_giza_sheet_picture (sheets[0]), _giza_sheet_picture (sheets[1])));
  for (i = 0; i < 2; i++)
    _giza_sheet_destroy (sheets[i]);
}

static int
is_blank (cairo_surface_t *picture)
{
  int x, y;

  for (y = 0; y < cairo_image_surface_get_height (picture); y++)
    for (x = 0; x < cairo_image_surface_get_width (picture); x++)
      if (pixel (picture, x, y) != BACKGROUND)
        return 0;
  return 1;
}

/* Adds the step that erases the page */
static void
add_first_step (giza_sheet_t *sheet, const unsigned char *list, size_t length)
{
  giza_drawing_t *steps = copy_steps (list, length);

  CHECK (steps->steps[0].kind == GIZA_STEP_CLEAR);
  while (steps->nsteps > 1)
    _giza_clear_step (&steps->steps[--steps->nsteps]);
  CHECK (_giza_sheet_add (sheet, steps) == 0);
}

/* After it is cleared a sheet is as good as a new one, and has a page of another size */
static void
check_clear (const unsigned char *list, size_t length)
{
  giza_sheet_t *sheet = make_sheet (sizes[2]), *other;

  CHECK (is_blank (_giza_sheet_picture (sheet)) && !_giza_sheet_has_plot (sheet));
  /* the first step gives the page a color */
  add_first_step (sheet, list, length);
  CHECK (!is_blank (_giza_sheet_picture (sheet)) && !_giza_sheet_has_plot (sheet));
  add_in_parts (sheet, copy_steps (list, length), 1);
  CHECK (!is_blank (_giza_sheet_picture (sheet)) && _giza_sheet_has_plot (sheet));
  add_first_step (sheet, list, length);
  CHECK (!_giza_sheet_has_plot (sheet));
  add_in_parts (sheet, copy_steps (list, length), 1);
  _giza_sheet_clear (sheet, WIDTH / 2, HEIGHT);
  CHECK (is_blank (_giza_sheet_picture (sheet)) && !_giza_sheet_has_plot (sheet));
  CHECK (_giza_sheet_resize (sheet, WIDTH / 2, HEIGHT) == 0);
  CHECK (is_blank (_giza_sheet_picture (sheet)));
  add_in_parts (sheet, copy_steps (list, length), 1);

  other = _giza_sheet_create (WIDTH / 2, HEIGHT, UNITS_PER_INCH, background);
  add_in_parts (other, copy_steps (list, length), 1);
  CHECK (same_pictures (_giza_sheet_picture (sheet), _giza_sheet_picture (other)));
  _giza_sheet_destroy (sheet);
  _giza_sheet_destroy (other);
}

static int
is_near (double a, double b)
{
  return fabs (a - b) < 1e-9;
}

/* Places on the page and on the picture */
static void
check_places (void)
{
  /* the last two have a margin on the left, and one at the top */
  static const int places[3][2] = { { WIDTH, HEIGHT }, { 1000, 400 }, { 400, 1000 } };
  int i;
  double x, y;

  for (i = 0; i < 3; i++)
    {
      giza_sheet_t *sheet = make_sheet (places[i]);

      x = 123.25;
      y = 77.5;
      _giza_sheet_to_page (sheet, &x, &y);
      CHECK (i == 0 ? x == 123.25 && y == 77.5 : !is_near (x, 123.25) && !is_near (y, 77.5));
      _giza_sheet_to_picture (sheet, &x, &y);
      CHECK (is_near (x, 123.25) && is_near (y, 77.5));

      /* the page is in the middle of the picture, but for less than a pixel */
      x = WIDTH / 2.;
      y = HEIGHT / 2.;
      _giza_sheet_to_picture (sheet, &x, &y);
      CHECK (fabs (x - places[i][0] / 2.) < 1. && fabs (y - places[i][1] / 2.) < 1.);
      _giza_sheet_destroy (sheet);
    }

  _giza_sheet_destroy (NULL);
}

/* The pixels that a page covers are those that differ from the margins. There can be two to a unit,
 * as on a Retina screen, which the dummy driver of SDL does not have, so that no other test has
 * that. */
static void
check_covered (void)
{
  static const struct
  {
    int picture[2], covered[2];
  } cases[] = {
    { { WIDTH, HEIGHT }, { WIDTH, HEIGHT } },
    { { 2 * WIDTH, 2 * HEIGHT }, { 2 * WIDTH, 2 * HEIGHT } },
    { { 2 * WIDTH + 400, 2 * HEIGHT }, { 2 * WIDTH, 2 * HEIGHT } },
    { { 1560, 900 }, { 1372, 900 } },
    { { 390, 512 }, { 390, 256 } },
    { { 1, 1 }, { 1, 1 } }
  };
  size_t i;

  for (i = 0; i < sizeof (cases) / sizeof (cases[0]); i++)
    {
      const int *size = cases[i].picture;
      giza_sheet_t *sheet = _giza_sheet_create (WIDTH, HEIGHT, UNITS_PER_INCH, background);
      cairo_surface_t *picture = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, size[0], size[1]);
      cairo_t *context;
      int width, height, x, y, n = 0;

      _giza_cover_picture (WIDTH, HEIGHT, size[0], size[1], &width, &height);
      CHECK (width == cases[i].covered[0] && height == cases[i].covered[1]);

      CHECK (_giza_sheet_resize (sheet, size[0], size[1]) == 0);
      context = _giza_sheet_context (sheet, picture);
      cairo_set_source_rgb (context, 1., 1., 1.);
      cairo_paint (context);
      cairo_destroy (context);
      for (y = 0; y < size[1]; y++)
        for (x = 0; x < size[0]; x++)
          n += pixel (picture, x, y) != 0;
      CHECK (n == width * height);
      cairo_surface_destroy (picture);
      _giza_sheet_destroy (sheet);
    }
}

int
main (void)
{
  size_t length = 0;
  unsigned char *list;

  giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT);
  list = make_list (&length);

  if (list)
    {
      check_parts (list, length);
      check_only_new (list, length);
      check_clear (list, length);
    }
  check_long_line ();
  check_line_in_outline ();
  check_places ();
  check_covered ();
  free (list);
  return failures;
}
