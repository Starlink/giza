/* giza - a scientific plotting library built on cairo
 *
 * The places that tr gives to the elements of an array, for a range that starts with the
 * first one and for others. An image has element (i,j) in the parallelogram from i-0.5 to
 * i+0.5 and from j-0.5 to j+0.5, contours go from the middle of one element to that of the
 * next, and arrows start there. test-array-places.f90 has the same for Fortran.
 */
#include "check.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <math.h>
#include <stdlib.h>

#define FILE_NAME "test-array-places.png"

#define NI 8
#define NJ 6

/* The window, which is the whole page */
#define LEAST (-4.f)
#define GREATEST 12.f

/* the first color index of the images */
#define FIRST_INDEX 16

typedef struct
{
  int i1, i2, j1, j2;
} range_t;

/* Element (i,j) is values[j-1][i-1] */
static float values[NJ][NI], columns[NJ][NI], length[NJ][NI], zero[NJ][NI];

static const struct
{
  const char *name;
  float tr[6];
} transforms[] = {
  { "plain", { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f } },
  { "reflected", { 9.f, -1.f, 0.f, 0.f, 0.f, 1.f } },
  { "turned", { 3.f, 0.8f, -0.6f, -1.5f, 0.6f, 0.8f } },
  { "transposed", { 0.f, 0.f, 1.f, 0.f, 1.f, 0.f } },
  { "sheared", { 0.f, 0.75f, 0.5f, 1.f, 0.f, 1.f } }
};

static const range_t all = { 1, NI, 1, NJ };
static const range_t part = { 3, 7, 2, 5 };

typedef void (*plot_t) (const range_t *range, const float *tr);

static void
draw_image (const range_t *r, const float *tr)
{
  int k;

  cpgscir (FIRST_INDEX, FIRST_INDEX + NI * NJ - 1);
  for (k = 0; k < NI * NJ; k++)
    cpgscr (FIRST_INDEX + k, 0.9f, (float) (5 * (k + 1)) / 255.f, 0.2f);
  cpgimag (*values, NI, NJ, r->i1, r->i2, r->j1, r->j2, 1.f, NI * NJ, tr);
}

static void
draw_contour (const range_t *r, const float *tr)
{
  const float level = 4.5f;

  cpgcont (*columns, NI, NJ, r->i1, r->i2, r->j1, r->j2, &level, 1, tr);
}

static void
draw_fast_contour (const range_t *r, const float *tr)
{
  const float level = 4.5f;

  cpgcons (*columns, NI, NJ, r->i1, r->i2, r->j1, r->j2, &level, 1, tr);
}

static void
draw_blanked_contour (const range_t *r, const float *tr)
{
  const float level = 4.5f;

  cpgconb (*columns, NI, NJ, r->i1, r->i2, r->j1, r->j2, &level, 1, tr, -1.f);
}

static void
draw_labelled_contour (const range_t *r, const float *tr)
{
  cpgconl (*columns, NI, NJ, r->i1, r->i2, r->j1, r->j2, 4.5f, tr, "", 100, 100);
}

static void
draw_filled_contour (const range_t *r, const float *tr)
{
  cpgconf (*columns, NI, NJ, r->i1, r->i2, r->j1, r->j2, 3.5f, 5.5f, tr);
}

static void
draw_arrows (const range_t *r, const float *tr)
{
  cpgsch (0.2f);
  cpgvect (*length, *zero, NI, NJ, r->i1, r->i2, r->j1, r->j2, 1.f, 1, tr, -1.f);
}

/* Draws a page, which the caller destroys */
static cairo_surface_t *
draw (plot_t plot, const range_t *range, const float *tr)
{
  cairo_surface_t *page;

  CHECK (cpgopen (FILE_NAME "/PNG") > 0);
  cpgsvp (0.f, 1.f, 0.f, 1.f);
  cpgswin (LEAST, GREATEST, LEAST, GREATEST);
  plot (range, tr);
  cpgclos ();

  page = cairo_image_surface_create_from_png (FILE_NAME);
  CHECK (cairo_surface_status (page) == CAIRO_STATUS_SUCCESS);
  return page;
}

/* The green part of a pixel, or -1 if there is none */
static int
green (cairo_surface_t *page, int column, int row)
{
  const unsigned char *data = cairo_image_surface_get_data (page);

  if (!data || column < 0 || column >= cairo_image_surface_get_width (page)
      || row < 0 || row >= cairo_image_surface_get_height (page))
    return -1;
  data += (size_t) row * (size_t) cairo_image_surface_get_stride (page);
  return (int) (((const unsigned int *) data)[column] >> 8 & 255u);
}

/* The column and the row of the place that tr gives to (i,j), which can have fractions,
 * or of the place at a distance to the right of it */
static void
get_place (cairo_surface_t *page, const float *tr, double i, double j, double right,
           int *column, int *row)
{
  const double x = tr[0] + tr[1] * i + tr[2] * j + right;
  const double y = tr[3] + tr[4] * i + tr[5] * j;

  *column = (int) ((x - LEAST) / (GREATEST - LEAST) * cairo_image_surface_get_width (page));
  *row = (int) ((GREATEST - y) / (GREATEST - LEAST) * cairo_image_surface_get_height (page));
}

/* Whether something is drawn at that place */
static int
is_drawn (cairo_surface_t *page, const float *tr, double i, double j, double right)
{
  int column, row, m, n;

  get_place (page, tr, i, j, right, &column, &row);
  for (m = -1; m <= 1; m++)
    for (n = -1; n <= 1; n++)
      if (abs (green (page, column + m, row + n) - green (page, 1, 1)) > 50)
        return 1;
  return 0;
}

static int
is_in (const range_t *range, int i, int j)
{
  return i >= range->i1 && i <= range->i2 && j >= range->j1 && j <= range->j2;
}

static void
check_image (const range_t *range, const float *tr)
{
  /* the middle of an element, and near its corners */
  static const double di[] = { 0., -0.4, 0.4, -0.4, 0.4 }, dj[] = { 0., -0.4, -0.4, 0.4, 0.4 };
  cairo_surface_t *page = draw (draw_image, range, tr);
  int i, j, k, column, row, nwrong = 0;

  for (j = 1; j <= NJ; j++)
    for (i = 1; i <= NI; i++)
      for (k = 0; k < 5; k++)
        {
          const int expected = is_in (range, i, j) ? 5 * (int) values[j - 1][i - 1]
                                                   : green (page, 1, 1);

          get_place (page, tr, i + di[k], j + dj[k], 0., &column, &row);
          nwrong += abs (green (page, column, row) - expected) > 1;
        }
  CHECK (nwrong == 0);
  cairo_surface_destroy (page);
}

static void
check_line (plot_t plot, const range_t *range, const float *tr)
{
  cairo_surface_t *page = draw (plot, range, tr);
  const double middle = 0.5 * (range->j1 + range->j2);

  CHECK (is_drawn (page, tr, 4.5, range->j1 + 0.2, 0.));
  CHECK (is_drawn (page, tr, 4.5, middle, 0.));
  CHECK (is_drawn (page, tr, 4.5, range->j2 - 0.2, 0.));
  CHECK (!is_drawn (page, tr, 4.5, range->j1 - 0.2, 0.));
  CHECK (!is_drawn (page, tr, 4.5, range->j2 + 0.2, 0.));
  CHECK (!is_drawn (page, tr, 4.3, middle, 0.));
  CHECK (!is_drawn (page, tr, 4.7, middle, 0.));
  cairo_surface_destroy (page);
}

static void
check_area (const range_t *range, const float *tr)
{
  cairo_surface_t *page = draw (draw_filled_contour, range, tr);
  const double middle = 0.5 * (range->j1 + range->j2);
  int k;

  for (k = 0; k < 5; k++)
    {
      const double i = 3.7 + 0.4 * k;

      CHECK (is_drawn (page, tr, i, range->j1 + 0.2, 0.));
      CHECK (is_drawn (page, tr, i, middle, 0.));
      CHECK (is_drawn (page, tr, i, range->j2 - 0.2, 0.));
      CHECK (!is_drawn (page, tr, i, range->j1 - 0.2, 0.));
      CHECK (!is_drawn (page, tr, i, range->j2 + 0.2, 0.));
    }
  CHECK (!is_drawn (page, tr, 3.3, middle, 0.));
  CHECK (!is_drawn (page, tr, 5.7, middle, 0.));
  cairo_surface_destroy (page);
}

static void
check_arrows (const range_t *range, const float *tr)
{
  cairo_surface_t *page = draw (draw_arrows, range, tr);
  int i, j, nwrong = 0;

  for (j = 1; j <= NJ; j++)
    for (i = 1; i <= NI; i++)
      {
        nwrong += is_drawn (page, tr, i, j, 0.1) != is_in (range, i, j);
        nwrong += is_drawn (page, tr, i, j, 0.3) != is_in (range, i, j);
        nwrong += is_drawn (page, tr, i, j, -0.15);
      }
  CHECK (nwrong == 0);
  cairo_surface_destroy (page);
}

int
main (void)
{
  const range_t *ranges[] = { &all, &part };
  size_t k, m;
  int i, j;

  for (j = 0; j < NJ; j++)
    for (i = 0; i < NI; i++)
      {
        values[j][i] = (float) (1 + i + NI * j);
        columns[j][i] = (float) (1 + i);
        length[j][i] = 0.4f;
      }

  for (k = 0; k < sizeof (transforms) / sizeof (transforms[0]); k++)
    for (m = 0; m < 2; m++)
      {
        const float *tr = transforms[k].tr;
        const int before = failures;

        check_image (ranges[m], tr);
        check_line (draw_contour, ranges[m], tr);
        check_line (draw_fast_contour, ranges[m], tr);
        check_line (draw_blanked_contour, ranges[m], tr);
        check_line (draw_labelled_contour, ranges[m], tr);
        check_area (ranges[m], tr);
        check_arrows (ranges[m], tr);
        if (failures > before)
          printf ("%s, %s of the array: %d checks failed\n", transforms[k].name,
                  m == 0 ? "all" : "part", failures - before);
      }
  return failures > 0;
}
