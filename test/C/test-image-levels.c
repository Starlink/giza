/* giza - a scientific plotting library built on cairo
 *
 * The colors that PGGRAY, PGIMAG and PGWEDG give to values on PGPLOT's pages, where the
 * first level can be the larger one. The rules are those of grgray.f, grimg1.f and
 * pgwedg.f. Giza's own style has other ones, which are checked too.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-drivers-private.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <stdint.h>
#include <sys/stat.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-image-levels.dir"

#define UNITS_PER_INCH 1000.
#define PIXELS_PER_INCH 100.

/* The size of PGPLOT's page in inches */
#define WIDTH 10.f
#define HEIGHT 8.f

/* The images have one cell for each of the 100 samples of a color bar, whose values go from
 * one level to the other, and some at each end that are beyond the levels */
#define NSAMPLES 100
#define NBEYOND 10
#define NCELLS (NSAMPLES + 2 * NBEYOND)
#define LOW 2.f
#define HIGH 5.f

/* The viewport of the images */
#define LEFT 0.1f
#define RIGHT 0.7f
#define BOTTOM 0.3f
#define TOP 0.9f

#define SFAC 65000.

typedef struct
{
  float red, green, blue;
} rgb_t;

typedef struct
{
  const char *name;
  rgb_t background, foreground;
} paper_t;

static const paper_t papers[] = {
  { "white", { 1.f, 1.f, 1.f }, { 0.f, 0.f, 0.f } },
  { "black", { 0.f, 0.f, 0.f }, { 1.f, 1.f, 1.f } },
  { "colored", { 0.9f, 0.6f, 0.2f }, { 0.1f, 0.3f, 0.7f } }
};

static const char *const devices[] = { "p.ps/CPS", "p.pdf/PDF", "p.svg/SVG", "p.png/PNG" };

/* The ends of the color table for PGIMAG */
static const rgb_t table_start = { 0.1f, 0.8f, 0.5f }, table_end = { 0.9f, 0.2f, 0.3f };

static const rgb_t black = { 0.f, 0.f, 0.f }, white = { 1.f, 1.f, 1.f };

#define COUNT(array) (sizeof (array) / sizeof (array[0]))

/*************************************************************
 *
 *  Drawing
 *
 *************************************************************/

/* The value of a cell, of which the first is 0. That of a sample is the same as in
 * pgwedg.f. */
static float
value_of (int cell)
{
  return LOW + (HIGH - LOW) * (float) (cell - NBEYOND) / (NSAMPLES - 1);
}

static void
open_page (const char *device, const paper_t *paper)
{
  CHECK (cpgopen (device) > 0);
  if (Dev[id].page.units_per_inch > 0.)
    cpgpap (WIDTH, HEIGHT / WIDTH);
  cpgscr (0, paper->background.red, paper->background.green, paper->background.blue);
  cpgscr (1, paper->foreground.red, paper->foreground.green, paper->foreground.blue);
}

static void
set_table (void)
{
  const float place[2] = { 0.f, 1.f };
  const float red[2] = { table_start.red, table_end.red };
  const float green[2] = { table_start.green, table_end.green };
  const float blue[2] = { table_start.blue, table_end.blue };

  cpgctab (place, red, green, blue, 2, 1.f, 0.5f);
}

/* An image that is in the lower half of the viewport and has values in single precision, or
 * is in the upper half and has the same ones in double precision */
static void
draw_image (int is_gray, int is_double, float first, float second)
{
  const float transform[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };
  const double affine[6] = { 1., 0., 0., 1., 0.5, 1.5 };
  float values[NCELLS];
  double doubles[NCELLS];
  int i;

  for (i = 0; i < NCELLS; i++)
    doubles[i] = values[i] = value_of (i);
  cpgsvp (LEFT, RIGHT, BOTTOM, TOP);
  cpgswin (0.5f, NCELLS + 0.5f, 0.5f, 2.5f);
  if (is_double && is_gray)
    giza_render_gray_shade (NCELLS, 1, doubles, 0, NCELLS - 1, 0, 0, first, second,
                            GIZA_EXTEND_NONE, GIZA_FILTER_NEAREST, affine);
  else if (is_double)
    giza_render (NCELLS, 1, doubles, 0, NCELLS - 1, 0, 0, first, second, GIZA_EXTEND_NONE,
                 GIZA_FILTER_NEAREST, affine);
  else if (is_gray)
    cpggray (values, NCELLS, 1, 1, NCELLS, 1, 1, first, second, transform);
  else
    cpgimag (values, NCELLS, 1, 1, NCELLS, 1, 1, first, second, transform);
}

/* Both images, a gray or colored bar beside them and one below, and the height of a
 * character in both directions */
static void
draw_page (int is_gray, float first, float second, float *xch, float *ych)
{
  draw_image (is_gray, 0, first, second);
  draw_image (is_gray, 1, first, second);
  cpgqcs (0, xch, ych);
  cpgwedg (is_gray ? "RG" : "RI", 1.f, 4.f, first, second, " ");
  cpgwedg (is_gray ? "BG" : "BI", 1.f, 4.f, first, second, " ");
}

/* Draw the steps of a page on a white image */
static cairo_surface_t *
replay (const giza_drawing_t *drawing)
{
  const double scale = PIXELS_PER_INCH / UNITS_PER_INCH;
  cairo_surface_t *image =
    cairo_image_surface_create (CAIRO_FORMAT_ARGB32, (int) (WIDTH * PIXELS_PER_INCH),
                                (int) (HEIGHT * PIXELS_PER_INCH));
  cairo_t *context = cairo_create (image);

  cairo_set_source_rgb (context, 1., 1., 1.);
  cairo_paint (context);
  cairo_scale (context, scale, scale);
  _giza_drawing_replay (drawing, context);
  CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
  cairo_destroy (context);
  cairo_surface_flush (image);
  return image;
}

/* Whether two pages have the same pixels */
static int
is_same_page (cairo_surface_t *a, cairo_surface_t *b)
{
  return memcmp (cairo_image_surface_get_data (a), cairo_image_surface_get_data (b),
                 (size_t) cairo_image_surface_get_stride (a)
                 * (size_t) cairo_image_surface_get_height (a)) == 0;
}

/* Compare the page that a PDF or SVG file has in its list with an image. There are only
 * fonts while a device is open. */
static void
check_list (const char *name, int type, cairo_surface_t *page)
{
  char *text = slurp (name);
  giza_saved_file_t saved;
  struct stat info;
  cairo_surface_t *again;

  CHECK (text != NULL && stat (name, &info) == 0);
  CHECK (_giza_saved_get (type, (unsigned char *) text, (size_t) info.st_size, &saved) == 0);
  CHECK (saved.npages == 1);
  CHECK (cpgopen ("unused.pdf/PDF") > 0);
  if (saved.npages == 1)
    {
      again = replay (saved.pages[0].drawing);
      CHECK (is_same_page (page, again));
      cairo_surface_destroy (again);
    }
  cpgclos ();
  _giza_saved_free (&saved);
  free (text);
}

/* Close a device, and return its page as an image. That of a PNG file is the file. The
 * others have a list of what is drawn, which PDF and SVG files have in them. */
static cairo_surface_t *
close_page (const char *device)
{
  const int type = Dev[id].type;
  cairo_surface_t *page = NULL;
  char name[20];

  snprintf (name, sizeof (name), "%.*s", (int) strcspn (device, "/"), device);
  if (Dev[id].drawing)
    page = replay (Dev[id].drawing);
  cpgclos ();

  if (!page)
    page = cairo_image_surface_create_from_png (name);
  CHECK (cairo_surface_status (page) == CAIRO_STATUS_SUCCESS);
  if (type == GIZA_DEVICE_PDF || type == GIZA_DEVICE_SVG)
    check_list (name, type, page);
  return page;
}

/*************************************************************
 *
 *  Colors
 *
 *************************************************************/

/* The color of the pixel at a place of the page, in fractions of it from the lower left */
static uint32_t
pixel (cairo_surface_t *page, double x, double y)
{
  const int column = (int) (x * cairo_image_surface_get_width (page));
  const int row = (int) ((1. - y) * cairo_image_surface_get_height (page));
  uint32_t value;

  memcpy (&value, cairo_image_surface_get_data (page)
          + row * cairo_image_surface_get_stride (page) + 4 * column, sizeof (value));
  return value & 0xffffff;
}

/* The color of a cell of the lower or the upper image */
static uint32_t
cell_colour (cairo_surface_t *page, int cell, int is_upper)
{
  return pixel (page, LEFT + (RIGHT - LEFT) * (cell + 0.5) / NCELLS,
                BOTTOM + (TOP - BOTTOM) * (is_upper ? 0.75 : 0.25));
}

/* The color of the bar on some side at a cell. The bar begins one character from the
 * viewport and is 1.6 of them wide, and its first and last samples are half outside of it. */
static uint32_t
bar_colour (cairo_surface_t *page, char side, int cell, float xch, float ych)
{
  const double along = 0.003 + 0.994 * (cell - NBEYOND) / (NSAMPLES - 1);

  return side == 'B' ? pixel (page, LEFT + (RIGHT - LEFT) * along, BOTTOM - 1.8 * ych)
    : pixel (page, RIGHT + 1.8 * xch, BOTTOM + (TOP - BOTTOM) * along);
}

/* Whether a pixel has the color at a place between two others, which is a fraction. The
 * colors are in steps of 1/255 there and in the pixel. */
static int
is_colour (uint32_t value, rgb_t start, rgb_t end, double place, double tolerance)
{
  const double red = start.red + place * (end.red - start.red);
  const double green = start.green + place * (end.green - start.green);
  const double blue = start.blue + place * (end.blue - start.blue);

  return fabs ((double) (value >> 16) - 255. * red) <= tolerance
    && fabs ((double) (value >> 8 & 255) - 255. * green) <= tolerance
    && fabs ((double) (value & 255) - 255. * blue) <= tolerance;
}

/* The place of a value between the levels by grimg1.f, which is 0 at the first level and 1
 * at the second */
static double
place_of (int transfer, double value, double first, double second)
{
  const double inside = fmin (fmax (value, fmin (first, second)), fmax (first, second));
  const double place = fabs ((inside - first) / (second - first));

  return transfer == 1 ? log (1. + SFAC * place) / log (1. + SFAC)
    : transfer == 2 ? sqrt (place) : place;
}

static int
is_set_to (int ci, rgb_t colour)
{
  float red, green, blue;

  cpgqcr (ci, &red, &green, &blue);
  return fabsf (red - colour.red) < 1e-6f && fabsf (green - colour.green) < 1e-6f
    && fabsf (blue - colour.blue) < 1e-6f;
}

/* How many colors of a range are not those of a ramp between two others */
static int
count_not_in_ramp (int low, int high, rgb_t start, rgb_t end)
{
  int i, n = 0;

  for (i = low; i <= high; i++)
    {
      const float place = high > low ? (float) (i - low) / (float) (high - low) : 0.f;
      const rgb_t colour = {
        start.red + place * (end.red - start.red),
        start.green + place * (end.green - start.green),
        start.blue + place * (end.blue - start.blue)
      };

      n += !is_set_to (i, colour);
    }
  return n;
}

/*************************************************************
 *
 *  Tests
 *
 *************************************************************/

/* An image and its bars on two sides, on a page of PGPLOT. The colors are put in *row. */
static void
check_page (const char *device, const paper_t *paper, int is_gray, int transfer, float first,
            float second, uint32_t *row)
{
  const rgb_t start = is_gray ? paper->foreground : table_start;
  const rgb_t end = is_gray ? paper->background : table_end;
  cairo_surface_t *page;
  int low, high, i, wrong = 0, doubles = 0, beside = 0, below = 0;
  float xch, ych;

  open_page (device, paper);
  cpgsitf (transfer);
  cpgqcir (&low, &high);
  if (!is_gray)
    set_table ();
  draw_page (is_gray, first, second, &xch, &ych);
  CHECK (is_set_to (low, start) && is_set_to (high, end));
  CHECK (is_set_to (0, paper->background) && is_set_to (1, paper->foreground));
  page = close_page (device);

  for (i = 0; i < NCELLS; i++)
    {
      row[i] = cell_colour (page, i, 0);
      wrong += !is_colour (row[i], start, end,
                           place_of (transfer, value_of (i), first, second), 2.);
      doubles += cell_colour (page, i, 1) != row[i];
      if (i < NBEYOND || i >= NCELLS - NBEYOND)
        continue;
      beside += bar_colour (page, 'R', i, xch, ych) != row[i];
      below += bar_colour (page, 'B', i, xch, ych) != row[i];
    }
  if (wrong || doubles || beside || below)
    {
      fprintf (stderr, "%s, %s page, %s, transfer function %d, levels %g and %g: %d of %d "
               "cells have the wrong color, %d differ in double precision, and %d and %d "
               "samples of the bars differ from the image\n", device, paper->name,
               is_gray ? "PGGRAY" : "PGIMAG", transfer, first, second, wrong, NCELLS, doubles,
               beside, below);
      failures++;
    }

  /* the values at the levels, and beyond them */
  CHECK (is_colour (row[first < second ? NBEYOND : NCELLS - NBEYOND - 1], start, end, 0., 1.));
  CHECK (is_colour (row[first < second ? NCELLS - NBEYOND - 1 : NBEYOND], start, end, 1., 1.));
  CHECK (row[0] == row[NBEYOND] && row[NCELLS - 1] == row[NCELLS - NBEYOND - 1]);
  cairo_surface_destroy (page);
}

/* With exchanged levels a value has the color that its mirror image had before */
static void
check_levels (const char *device, const paper_t *paper, int is_gray, int transfer)
{
  uint32_t rising[NCELLS], falling[NCELLS];
  int i, different = 0;

  check_page (device, paper, is_gray, transfer, LOW, HIGH, rising);
  check_page (device, paper, is_gray, transfer, HIGH, LOW, falling);
  for (i = 0; i < NCELLS; i++)
    different += falling[i] != rising[NCELLS - 1 - i];
  CHECK (different == 0);
}

/* PGGRAY makes a ramp of the range of colors that there is, from the colors 1 and 0 as they
 * are before it. The range can have these two in it. */
static void
check_range (const char *device, int is_double, int low, int high)
{
  const rgb_t start = papers[2].foreground, end = papers[2].background;
  cairo_surface_t *page;

  open_page (device, &papers[2]);
  cpgscir (low, high);
  draw_image (1, is_double, LOW, HIGH);
  CHECK (count_not_in_ramp (low, high, start, end) == 0);
  page = close_page (device);
  CHECK (is_colour (cell_colour (page, 0, is_double), start, end, 0., 1.));
  CHECK (is_colour (cell_colour (page, NCELLS - 1, is_double), start, end, high > low, 1.));
  cairo_surface_destroy (page);
}

/* PGGRAY does not change the colors if it draws nothing */
static void
check_nothing (const char *device)
{
  const float data[4] = { 0.f, 1.f, 2.f, 3.f }, tr[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };
  const double doubles[4] = { 0., 1., 2., 3. }, affine[6] = { 1., 0., 0., 1., 0.5, 0.5 };
  char *text;
  int low, high;

  open_page (device, &papers[0]);
  cpgqcir (&low, &high);
  set_table ();
  catch_messages ();
  cpggray (data, 2, 2, 1, 2, 1, 2, 1.f, 1.f, tr);
  cpggray (data, 2, 2, 2, 1, 1, 2, 0.f, 3.f, tr);
  giza_render_gray_shade (2, 2, doubles, 0, 1, 0, 1, 1., 1., GIZA_EXTEND_NONE,
                          GIZA_FILTER_NEAREST, affine);
  giza_render_gray_shade (2, 2, doubles, 0, 1, 1, 0, 0., 3., GIZA_EXTEND_NONE,
                          GIZA_FILTER_NEAREST, affine);
  cpgwedg ("RG", 1.f, 4.f, 1.f, 1.f, " ");
  text = caught_messages ();
  CHECK (count (text, "foreground level = background level") == 3);
  CHECK (count (text, "Invalid index range") == 2);
  free (text);
  CHECK (count_not_in_ramp (low, high, table_start, table_end) == 0);
  cpgclos ();
}

/* In Giza's own style exchanged levels are the same, and PGGRAY draws the background level
 * black and the foreground level white, whatever the colors 0 and 1 are. A gray bar is black
 * at the lower level, and its samples run into each other. The ticks at whole numbers reach
 * its middle. */
static void
check_own_style (int is_gray, int transfer, float first, float second)
{
  const paper_t *paper = &papers[2];
  const int is_negative = is_gray && first < second;
  const rgb_t start = is_negative ? white : is_gray ? black : table_start;
  const rgb_t end = is_negative ? black : is_gray ? white : table_end;
  cairo_surface_t *page;
  int i, wrong = 0, doubles = 0, bars = 0;
  float xch, ych;

  open_page ("own.png/PNG", paper);
  cpgsitf (transfer);
  if (!is_gray)
    set_table ();
  draw_page (is_gray, first, second, &xch, &ych);
  page = close_page ("own.png/PNG");

  for (i = 0; i < NCELLS; i++)
    {
      const double place = place_of (transfer, value_of (i), LOW, HIGH);
      const rgb_t bar_start = is_gray ? black : table_start;
      const rgb_t bar_end = is_gray ? white : table_end;

      wrong += !is_colour (cell_colour (page, i, 0), start, end, place, 2.);
      doubles += cell_colour (page, i, 1) != cell_colour (page, i, 0);
      if (transfer != 0 || i < NBEYOND || i >= NCELLS - NBEYOND
          || fabsf (value_of (i) - roundf (value_of (i))) < 0.01f)
        continue;
      bars += !is_colour (bar_colour (page, 'R', i, xch, ych), bar_start, bar_end, place, 5.);
      bars += !is_colour (bar_colour (page, 'B', i, xch, ych), bar_start, bar_end, place, 5.);
    }
  if (wrong || doubles || bars)
    {
      fprintf (stderr, "Giza's own style, %s, transfer function %d, levels %g and %g: %d of %d "
               "cells have the wrong color, %d differ in double precision, and %d samples of "
               "the bars are wrong\n", is_gray ? "PGGRAY" : "PGIMAG", transfer, first, second,
               wrong, NCELLS, doubles, bars);
      failures++;
    }
  cairo_surface_destroy (page);
}

int
main (void)
{
  size_t i, j;
  int is_gray, is_double, transfer;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  for (i = 0; i < COUNT (devices); i++)
    {
      for (j = 0; j < COUNT (papers); j++)
        for (is_gray = 0; is_gray < 2; is_gray++)
          for (transfer = 0; transfer < 3; transfer++)
            check_levels (devices[i], &papers[j], is_gray, transfer);
      for (is_double = 0; is_double < 2; is_double++)
        {
          check_range (devices[i], is_double, 100, 107);
          check_range (devices[i], is_double, 100, 100);
          check_range (devices[i], is_double, 0, 255);
        }
      check_nothing (devices[i]);
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  for (is_gray = 0; is_gray < 2; is_gray++)
    for (transfer = 0; transfer < 3; transfer++)
      {
        check_own_style (is_gray, transfer, LOW, HIGH);
        check_own_style (is_gray, transfer, HIGH, LOW);
      }
  return failures != 0;
}
