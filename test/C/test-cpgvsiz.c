/* giza - a scientific plotting library built on cairo
 *
 * PGVSIZ, PGQVP and PGQVSZ on a page that is divided into panels. All three measure
 * from the lower left corner of the current panel, which is the view surface, in inches
 * and other units as in fractions of it.
 */
#include "check.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-cpgvsiz.dir"

/* PGPLOT's units */
enum { FRACTIONS, INCHES, MM, PIXELS, N_UNITS };

static const char *const unit_names[] = { "fractions", "inches", "mm", "pixels" };
static const char *const style_names[] = { "Giza's own", "PGPLOT's" };
static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };

typedef struct
{
  float x1, x2, y1, y2;
} limits_t;

static limits_t
view_surface (int units)
{
  limits_t limits;

  cpgqvsz (units, &limits.x1, &limits.x2, &limits.y1, &limits.y2);
  return limits;
}

static limits_t
viewport (int units)
{
  limits_t limits;

  cpgqvp (units, &limits.x1, &limits.x2, &limits.y1, &limits.y2);
  return limits;
}

/* Compare limits, which can be wrong by the pixel or point that is left over when the
 * page is divided */
static void
expect (const char *where, const char *what, int units, limits_t got, limits_t expected)
{
  const float tolerance[] = { 0.003f, 0.015f, 0.4f, 1.1f };

  if (fabsf (got.x1 - expected.x1) <= tolerance[units]
      && fabsf (got.x2 - expected.x2) <= tolerance[units]
      && fabsf (got.y1 - expected.y1) <= tolerance[units]
      && fabsf (got.y2 - expected.y2) <= tolerance[units])
    return;
  fprintf (stderr, "%s, %s in %s: %.3f to %.3f and %.3f to %.3f, instead of %.3f to %.3f"
           " and %.3f to %.3f\n", where, what, unit_names[units], got.x1, got.x2, got.y1,
           got.y2, expected.x1, expected.x2, expected.y1, expected.y2);
  failures++;
}

/* A part of a view surface, which is given in fractions of it */
static limits_t
part (limits_t surface, limits_t fractions)
{
  const limits_t limits = {
    fractions.x1 * surface.x2, fractions.x2 * surface.x2,
    fractions.y1 * surface.y2, fractions.y2 * surface.y2
  };

  return limits;
}

/* The sizes that are returned in each panel */
static void
check_queries (const char *device, int nx, int ny)
{
  static const limits_t whole = { 0., 1., 0., 1. };
  static const limits_t fractions = { 0.1, 0.4, 0.6, 0.9 }, in_inches = { 0.5, 1.2, 0.3, 0.9 };
  /* an image that is only in memory has no size in pixels */
  const int n_units = strcmp (device, "/NULL") == 0 ? PIXELS : N_UNITS;
  limits_t page[N_UNITS], panel[N_UNITS];
  double width, height;
  int units, i;

  CHECK (cpgopen (device) > 0);
  for (units = 0; units < n_units; units++)
    {
      page[units] = panel[units] = view_surface (units);
      if (units == FRACTIONS)
        continue;
      panel[units].x2 = page[units].x2 / nx;
      panel[units].y2 = page[units].y2 / ny;
    }
  expect (device, "page", FRACTIONS, page[FRACTIONS], whole);
  CHECK (page[INCHES].x2 > 1.);

  cpgsubp (nx, ny);
  for (i = 0; i < nx * ny; i++)
    {
      char where[100];

      cpgpage ();
      snprintf (where, sizeof (where), "%s, panel %d of %d by %d", device, i + 1, nx, ny);

      cpgsvp (fractions.x1, fractions.x2, fractions.y1, fractions.y2);
      for (units = 0; units < n_units; units++)
        {
          expect (where, "view surface", units, view_surface (units), panel[units]);
          expect (where, "viewport", units, viewport (units), part (panel[units], fractions));
        }

      cpgvsiz (in_inches.x1, in_inches.x2, in_inches.y1, in_inches.y2);
      expect (where, "PGVSIZ", INCHES, viewport (INCHES), in_inches);
      expect (where, "PGVSIZ, from its fractions of the panel", INCHES,
              part (panel[INCHES], viewport (FRACTIONS)), in_inches);
      cpgmove (0., 0.);
      cpgdraw (1., 1.);
    }

  /* that of the paper is not a size of the panel */
  giza_get_paper_size (GIZA_UNITS_INCHES, &width, &height);
  CHECK (fabs (width - page[INCHES].x2) < 1.e-3 && fabs (height - page[INCHES].y2) < 1.e-3);
  cpgclos ();
}

/* A viewport in inches is drawn at its place in the panel, and in its size */
static void
check_drawn (int nx, int ny)
{
  static const limits_t in_inches = { 0.25, 1.5, 0.5, 1.25 };
  cairo_surface_t *image;
  const unsigned char *pixels;
  limits_t page;
  int width, height, stride, i;

  CHECK (cpgopen ("a.png/PNG") > 0);
  page = view_surface (INCHES);
  cpgsubp (nx, ny);
  for (i = 0; i < nx * ny; i++)
    {
      cpgpage ();
      cpgvsiz (in_inches.x1, in_inches.x2, in_inches.y1, in_inches.y2);
      cpgswin (0., 1., 0., 1.);
      cpgsfs (1);
      cpgrect (0., 1., 0., 1.);
    }
  cpgclos ();

  image = cairo_image_surface_create_from_png ("a.png");
  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  pixels = cairo_image_surface_get_data (image);
  width = cairo_image_surface_get_width (image);
  height = cairo_image_surface_get_height (image);
  stride = cairo_image_surface_get_stride (image);

  for (i = 0; pixels && i < nx * ny; i++)
    {
      const int left = i % nx * (width / nx), top = i / nx * (height / ny);
      const double scale = width / page.x2;
      limits_t drawn = { width, -1, height, -1 };
      char where[60];
      int row, column;

      /* in pixels from the lower left corner of the panel */
      for (row = 0; row < height / ny; row++)
        for (column = 0; column < width / nx; column++)
          if (pixels[(top + row) * stride + 4 * (left + column)] > 128)
            {
              const int up = height / ny - row;

              drawn.x1 = fminf (drawn.x1, column);
              drawn.x2 = fmaxf (drawn.x2, column + 1);
              drawn.y1 = fminf (drawn.y1, up - 1);
              drawn.y2 = fmaxf (drawn.y2, up);
            }
      drawn.x1 /= scale;
      drawn.x2 /= scale;
      drawn.y1 /= scale;
      drawn.y2 /= scale;
      snprintf (where, sizeof (where), "drawn in panel %d of %d by %d", i + 1, nx, ny);
      expect (where, "PGVSIZ", INCHES, drawn, in_inches);
    }
  cairo_surface_destroy (image);
}

int
main (void)
{
  static const char *const devices[] = {
    "a.ps/CPS", "a.pdf/PDF", "a.svg/SVG", "a.png/PNG", "/NULL"
  };
  static const int panels[][2] = { { 1, 1 }, { 2, 2 }, { 3, 1 }, { 1, 2 } };
  int style, i, k;

  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  for (style = 0; style < 2; style++)
    {
      const int failures_before = failures;

      CHECK (giza_set_page_style (styles[style]) == 0);
      for (k = 0; k < (int) (sizeof (panels) / sizeof (panels[0])); k++)
        {
          for (i = 0; i < (int) (sizeof (devices) / sizeof (devices[0])); i++)
            check_queries (devices[i], panels[k][0], panels[k][1]);
          check_drawn (panels[k][0], panels[k][1]);
        }
      if (failures > failures_before)
        fprintf (stderr, "%s pages: %d failures\n", style_names[style],
                 failures - failures_before);
    }
  return failures != 0;
}
