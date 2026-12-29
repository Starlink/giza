/* giza - a scientific plotting library built on cairo
 *
 * The first text of a device has the size of the text after it. That is so for the box
 * of PGQTXT, for the length of PGLEN, and for where text that is not left-justified is
 * drawn, which depends on its length. It is also so after the number of panels or the size
 * of the paper was changed, for what follows the size of characters too: ticks, the
 * distance of labels, the margins of the standard viewport, and the interval between
 * numbers.
 */
#include "check.h"
#include "giza-private.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-first-text.dir"

#define TEXT "Hello"

static const char *const style_names[] = { "Giza's own", "PGPLOT's" };
static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };

/* Open a device and make world coordinates inches from the lower left corner. The size of
 * characters is not set. Returns the number of the device. */
static int
open_inches (const char *device)
{
  const int number = cpgopen (device);
  float x1, x2, y1, y2;

  CHECK (number > 0);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., x2, 0., y2);
  return number;
}

/* Whether two numbers are the same and not zero */
static int
same (const char *what, const char *device, double first, double second)
{
  if (first != 0. && fabs (first - second) <= 1.e-5)
    return 1;
  fprintf (stderr, "%s on %s: %.4f inches at first, and then %.4f\n", what, device,
           first, second);
  return 0;
}

static void
check_box (const char *device)
{
  float x[2][4], y[2][4];
  int i;

  open_inches (device);
  for (i = 0; i < 2; i++)
    cpgqtxt (3., 3., 0., 1., TEXT, x[i], y[i]);
  cpgclos ();

  CHECK (same ("width of the box", device, x[0][2] - x[0][0], x[1][2] - x[1][0]));
  CHECK (same ("height of the box", device, y[0][1] - y[0][0], y[1][1] - y[1][0]));
  CHECK (same ("start of the box", device, x[0][0], x[1][0]));
}

static void
check_length (const char *device)
{
  float x[2], y[2];
  int i;

  open_inches (device);
  for (i = 0; i < 2; i++)
    cpglen (1, TEXT, &x[i], &y[i]);
  cpgclos ();

  CHECK (same ("length", device, x[0], x[1]));
}

/* The first and the last column of an image with a pixel that is not black, between two
 * rows, which are fractions of its height */
static void
find_text (cairo_surface_t *image, double top, double bottom, int *first, int *last)
{
  const unsigned char *pixels = cairo_image_surface_get_data (image);
  const int width = cairo_image_surface_get_width (image);
  const int height = cairo_image_surface_get_height (image);
  const int stride = cairo_image_surface_get_stride (image);
  int row, column;

  *first = *last = -1;
  for (column = 0; pixels && column < width; column++)
    for (row = (int) (top * height); row < (int) (bottom * height); row++)
      if (pixels[row * stride + 4 * column] > 60)
        {
          if (*first < 0)
            *first = column;
          *last = column;
        }
}

/* Two texts above each other start and end at the same places, whatever their
 * justification. The smoothing of their edges can make a difference of one pixel. */
static void
check_justified (float just)
{
  cairo_surface_t *image;
  int i, first[2], last[2];

  open_inches ("a.png/PNG");
  cpgptxt (4., 5., 0., just, TEXT);
  cpgptxt (4., 2., 0., just, TEXT);
  cpgclos ();

  image = cairo_image_surface_create_from_png ("a.png");
  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  for (i = 0; i < 2; i++)
    find_text (image, 0.5 * i, 0.5 * (i + 1), &first[i], &last[i]);
  cairo_surface_destroy (image);

  CHECK (first[0] >= 0 && last[0] > first[0]);
  if (abs (first[0] - first[1]) > 1 || abs (last[0] - last[1]) > 1)
    {
      fprintf (stderr, "justified by %g: the first text is in columns %d to %d, and the"
               " second in %d to %d\n", just, first[0], last[0], first[1], last[1]);
      failures++;
    }
}

/* A context that the caller has made */
static void
check_cairo_device (void)
{
  cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, 800, 600);
  cairo_t *context = cairo_create (surface);
  double x[2], y[2];
  int i;

  CHECK (giza_open_device_size_cairo (800., 600., GIZA_UNITS_PIXELS) > 0);
  CHECK (giza_set_cairo_context (context) == 0);
  for (i = 0; i < 2; i++)
    giza_qtextlen (GIZA_UNITS_INCHES, TEXT, &x[i], &y[i]);
  giza_release_cairo_context ();
  giza_close_device ();
  cairo_destroy (context);
  cairo_surface_destroy (surface);

  CHECK (same ("length", "a cairo context", x[0], x[1]));
}

/* What is measured of the characters in a panel */
typedef struct
{
  float box[4];                 /* of a text, as fractions of the viewport */
  float length;                 /* of the text in inches */
  float height;                 /* of a character, as a fraction of the panel */
  float margins[4];             /* of the standard viewport, as fractions of the panel */
} sizes_t;

typedef struct
{
  int nx, ny;
} panels_t;

/* The viewport and window for measure_sizes */
static void
set_window (void)
{
  cpgsvp (0.2, 0.8, 0.2, 0.8);
  cpgswin (0., 1., 0., 1.);
}

/* Measure the first text in the current panel, without a call that sets the size of
 * characters */
static void
measure_sizes (sizes_t *sizes)
{
  float x[4], y[4], world, unused;
  int i;

  cpgqcs (0, &unused, &sizes->height);
  cpgqcs (4, &unused, &world);
  CHECK (fabs (sizes->height - 0.6 * world) < 1.e-4);
  cpgqtxt (0.5, 0.5, 0., 1., TEXT, x, y);
  cpglen (1, TEXT, &sizes->length, &unused);
  for (i = 0; i < 2; i++)
    {
      sizes->box[i] = x[2 * i];
      sizes->box[2 + i] = y[i];
    }
}

/* The same with the margins of the standard viewport, which are measured first. They are
 * four characters wide in every panel. */
static void
measure_panel (sizes_t *sizes)
{
  cpgvstd ();
  cpgqvp (0, &sizes->margins[0], &sizes->margins[1], &sizes->margins[2], &sizes->margins[3]);
  set_window ();
  measure_sizes (sizes);
  CHECK (fabs (sizes->margins[2] - 4. * sizes->height) < 1.e-4);
}

/* The sizes in a panel when the height of characters is set after everything else */
static sizes_t
expect_sizes (const char *device, float width, float aspect, panels_t panels, float height)
{
  sizes_t sizes;

  cpgopen (device);
  if (width > 0.)
    cpgpap (width, aspect);
  cpgsubp (panels.nx, panels.ny);
  cpgpage ();
  cpgsch (height);
  measure_panel (&sizes);
  cpgclos ();
  return sizes;
}

/* Whether the first text after a change has the sizes that are expected */
static void
compare_sizes (const char *device, const char *change, const sizes_t *first,
               const sizes_t *expected)
{
  const float *a = (const float *) first, *b = (const float *) expected;
  int i, good = 1;

  for (i = 0; i < (int) (sizeof (sizes_t) / sizeof (float)); i++)
    if (!(fabs (a[i] - b[i]) <= 1.e-4))
      good = 0;
  if (good)
    return;
  fprintf (stderr, "%s, %s: box %.4f by %.4f, length %.4f, height %.4f and margin %.4f,"
           " instead of %.4f by %.4f, %.4f, %.4f and %.4f\n", device, change,
           first->box[1] - first->box[0], first->box[3] - first->box[2], first->length,
           first->height, first->margins[0], expected->box[1] - expected->box[0],
           expected->box[3] - expected->box[2], expected->length, expected->height,
           expected->margins[0]);
  failures++;
}

/* The first text after a change of panels, in all the panels and in the first one of a
 * second page */
static void
check_panels (const char *device, panels_t panels, int from_start)
{
  static const panels_t other = { 3, 2 }, one = { 1, 1 };
  const sizes_t expected = expect_sizes (device, 0., 0., panels, 1.);
  const sizes_t expected_other = expect_sizes (device, 0., 0., other, 1.);
  const sizes_t expected_one = expect_sizes (device, 0., 0., one, 1.7);
  char change[80];
  sizes_t sizes;
  int i;

  if (from_start)
    cpgbeg (0, device, panels.nx, panels.ny);
  else
    {
      cpgopen (device);
      cpgsubp (panels.nx, panels.ny);
    }
  for (i = 0; i <= abs (panels.nx) * panels.ny; i++)
    {
      cpgpage ();
      measure_panel (&sizes);
      snprintf (change, sizeof (change), "%s (%d, %d), panel %d",
                from_start ? "cpgbeg" : "cpgsubp", panels.nx, panels.ny, i + 1);
      compare_sizes (device, change, &sizes, &expected);
      cpgmove (0.2, 0.2);
      cpgdraw (0.8, 0.8);
    }

  cpgsubp (other.nx, other.ny);
  cpgpage ();
  measure_panel (&sizes);
  compare_sizes (device, "a second cpgsubp", &sizes, &expected_other);

  cpgsch (1.7);
  cpgsubp (one.nx, one.ny);
  cpgpage ();
  measure_panel (&sizes);
  compare_sizes (device, "back to one panel", &sizes, &expected_one);
  cpgclos ();
}

/* The first text after a change of the paper, before the first page and between two. The
 * viewport and window are set before the first change. */
static void
check_paper (const char *device, float width, float aspect, panels_t panels, int own_style)
{
  sizes_t expected = expect_sizes (device, width, aspect, panels, 1.);
  const sizes_t expected_next = expect_sizes (device, 5., 1., panels, 1.);
  char change[80];
  sizes_t sizes;

  snprintf (change, sizeof (change), "cpgpap (%g, %g) with %d by %d panels", width, aspect,
            panels.nx, panels.ny);
  cpgbeg (0, device, panels.nx, panels.ny);
  set_window ();
  cpgpap (width, aspect);
  /* on PGPLOT's pages it sets the standard viewport */
  if (!own_style)
    cpgsvp (0.2, 0.8, 0.2, 0.8);
  measure_sizes (&sizes);
  memcpy (sizes.margins, expected.margins, sizeof (sizes.margins));
  compare_sizes (device, change, &sizes, &expected);

  cpgpage ();
  cpgmove (0.2, 0.2);
  cpgdraw (0.8, 0.8);
  cpgpap (5., 1.);
  cpgpage ();
  measure_panel (&sizes);
  strcat (change, " and then cpgpap (5, 1)");
  compare_sizes (device, change, &sizes, &expected_next);
  cpgclos ();
}

static void
check_changes (const char *device, int own_style)
{
  static const panels_t panels[] = {
    { 1, 1 }, { 2, 2 }, { 3, 3 }, { 4, 4 }, { 2, 1 }, { 1, 3 }, { -2, 2 }
  };
  int i;

  for (i = 0; i < (int) (sizeof (panels) / sizeof (panels[0])); i++)
    {
      check_panels (device, panels[i], 0);
      check_panels (device, panels[i], 1);
      check_paper (device, 4., 1.5, panels[i], own_style);
      check_paper (device, 6., 0.5, panels[i], own_style);
    }
}

/* The changes that draw_changed makes. There is text before the last change of some. */
static const char *const change_names[] = {
  "cpgbeg (2, 2)", "cpgsubp (2, 2)", "cpgsubp (1, 3), text and (2, 2)",
  "cpgsubp (2, 2), text and (1, 1)", "cpgpap (4, 1.5)", "cpgsubp (1, 2) and cpgpap (6, 0.5)"
};
enum { BEGIN_PANELS, PANELS, OTHER_PANELS, ONE_PANEL, PAPER, PANELS_AND_PAPER };

/* Draw a frame with ticks and numbers, a label, text that is right-justified, markers and
 * an arrow after a change of panels or paper, in the first two panels if the change is one
 * of panels. The height of characters is set again after the change if that is asked for. */
static cairo_surface_t *
draw_changed (int change, int text_first, int set_height)
{
  const float x[] = { 0.3, 0.7 }, y[] = { 0.4, 0.6 };
  cairo_surface_t *image;
  float unused;
  int i;

  if (change == BEGIN_PANELS)
    cpgbeg (0, "a.png/PNG", 2, 2);
  else
    cpgopen ("a.png/PNG");
  if (change == PANELS || change == ONE_PANEL)
    cpgsubp (2, 2);
  if (change == OTHER_PANELS)
    cpgsubp (1, 3);
  if (change == PANELS_AND_PAPER)
    cpgsubp (1, 2);
  if (change == OTHER_PANELS || change == ONE_PANEL)
    cpglen (1, TEXT, &unused, &unused);
  if (change == OTHER_PANELS)
    cpgsubp (2, 2);
  if (change == ONE_PANEL)
    cpgsubp (1, 1);
  if (change == PAPER)
    cpgpap (4., 1.5);
  if (change == PANELS_AND_PAPER)
    cpgpap (6., 0.5);
  if (set_height)
    cpgsch (1.);

  for (i = 0; i < (change < ONE_PANEL ? 2 : 1); i++)
    {
      /* a new page would set all sizes after a change of the paper */
      if (change < PAPER)
        cpgpage ();
      set_window ();
      if (text_first)
        cpgptxt (0.9, 0.8, 0., 1., TEXT);
      cpgbox ("BCNST", 0.5, 5, "BCNST", 0.5, 5);
      cpgpt (2, x, y, 4);
      cpgarro (0.2, 0.2, 0.8, 0.2);
      cpgmtxt ("T", 1., 1., 1., TEXT);
    }
  cpgclos ();

  image = cairo_image_surface_create_from_png ("a.png");
  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  return image;
}

/* What is drawn after a change is the same if the height of characters is set again, which
 * calculates all their sizes */
static void
check_drawn (int change, int text_first)
{
  cairo_surface_t *image = draw_changed (change, text_first, 0);
  cairo_surface_t *expected = draw_changed (change, text_first, 1);
  const unsigned char *a = cairo_image_surface_get_data (image);
  const unsigned char *b = cairo_image_surface_get_data (expected);
  const int width = cairo_image_surface_get_width (image);
  const int height = cairo_image_surface_get_height (image);
  const int stride = cairo_image_surface_get_stride (image);
  int row, column, drawn = 0, differ = 0;

  CHECK (width == cairo_image_surface_get_width (expected)
         && height == cairo_image_surface_get_height (expected)
         && stride == cairo_image_surface_get_stride (expected));
  for (row = 0; a && b && row < height; row++)
    for (column = 0; column < width; column++)
      {
        const int place = row * stride + 4 * column;

        drawn += memcmp (a + place, a, 4) != 0;
        differ += memcmp (a + place, b + place, 4) != 0;
      }
  cairo_surface_destroy (image);
  cairo_surface_destroy (expected);

  CHECK (drawn > 100);
  if (differ > 0)
    {
      fprintf (stderr, "%s, %s first: %d pixels change if the height of characters is set"
               " again\n", change_names[change], text_first ? "text" : "ticks", differ);
      failures++;
    }
}

/* The number of ticks across a part of a row of an image, or of a column */
static int
count_ticks (cairo_surface_t *image, int vertical, int across, int first, int last)
{
  const unsigned char *pixels = cairo_image_surface_get_data (image);
  const int stride = cairo_image_surface_get_stride (image);
  int i, n = 0, in_tick = 0;

  for (i = first; pixels && i <= last; i++)
    {
      const int row = vertical ? i : across, column = vertical ? across : i;
      const int is_tick = pixels[row * stride + 4 * column] > 60;

      n += is_tick && !in_tick;
      in_tick = is_tick;
    }
  return n;
}

/* The numbers of ticks along x and y in a panel, which PGBOX or PGAXIS has drawn outside
 * the viewport with an interval that it has chosen */
typedef struct
{
  int x, y;
} ticks_t;

/* The width in pixels of the widest character for find_ticks, on a page of the default size */
#define CHARACTER_WIDTH 32.

/* Draw the axes in all panels of a page, whose size is in inches, and count their ticks */
static void
find_ticks (panels_t panels, float width, float height, int with_box, ticks_t *ticks)
{
  const int n = panels.nx * panels.ny;
  cairo_surface_t *image;
  double x, y;
  int i, style;

  cpgopen ("a.png/PNG");
  /* In Giza's own style the length of a tick and the interval depend on the widest character
   * of the font, which gets the same width in all fonts. The changes come after that. */
  giza_get_page_style (&style);
  if (style == GIZA_PAGE_STYLE_GIZA)
    cpgsch (CHARACTER_WIDTH / _giza_char_width ());
  cpgpap (width, height / width);
  cpgsubp (panels.nx, panels.ny);
  for (i = 0; i < n; i++)
    {
      cpgpage ();
      cpgsvp (0.1, 0.9, 0.1, 0.9);
      /* a fifth of each axis is a little more than 10 or 1, so that a slightly smaller part
       * of it gives another interval */
      if (with_box)
        {
          cpgswin (2450000., 2450051., 0., 5.1);
          cpgbox ("BTI", 0., 0, "BTI", 0., 0);
          continue;
        }
      cpgswin (0., 1., 0., 1.);
      cpgaxis ("", 0., 0., 1., 0., 2450000., 2450051., 0., 0, 0., 1., 0., 0., 0.);
      cpgaxis ("", 0., 0., 0., 1., 0., 5.1, 0., 0, 1., 0., 0., 0., 0.);
    }
  cpgclos ();

  image = cairo_image_surface_create_from_png ("a.png");
  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  x = (double) cairo_image_surface_get_width (image) / panels.nx;
  y = (double) cairo_image_surface_get_height (image) / panels.ny;
  for (i = 0; i < n; i++)
    {
      const int left = (int) ((i % panels.nx + 0.1) * x);
      const int right = (int) ((i % panels.nx + 0.9) * x);
      const int top = (int) ((i / panels.nx + 0.1) * y);
      const int bottom = (int) ((i / panels.nx + 0.9) * y);

      ticks[i].x = count_ticks (image, 0, bottom + 3, left - 3, right + 3);
      ticks[i].y = count_ticks (image, 1, left - 3, top - 3, bottom + 3);
    }
  cairo_surface_destroy (image);
}

/* The interval between numbers in a panel is that on a page of the size of the panel */
static void
check_intervals (int own_style)
{
  static const panels_t all_panels[] = { { 4, 4 }, { 2, 2 }, { 3, 1 }, { 1, 3 } };
  static const panels_t one = { 1, 1 };
  const float width = 16., height = 12.;
  int i, k, with_box;

  for (with_box = 0; with_box < 2; with_box++)
    for (i = 0; i < (int) (sizeof (all_panels) / sizeof (all_panels[0])); i++)
      {
        const panels_t panels = all_panels[i];
        ticks_t ticks[16], expected;

        find_ticks (one, width / panels.nx, height / panels.ny, with_box, &expected);
        find_ticks (panels, width, height, with_box, ticks);
        /* every 20 and every 2 in a panel that has the shape of the page */
        if (own_style && panels.nx == panels.ny)
          CHECK (expected.x == 3 && expected.y == 3);
        for (k = 0; k < panels.nx * panels.ny; k++)
          if (ticks[k].x != expected.x || ticks[k].y != expected.y)
            {
              fprintf (stderr, "%s, panel %d of %d by %d: %d ticks along x and %d along y,"
                       " instead of %d and %d\n", with_box ? "PGBOX" : "PGAXIS", k + 1,
                       panels.nx, panels.ny, ticks[k].x, ticks[k].y, expected.x, expected.y);
              failures++;
            }
      }
}

int
main (void)
{
  static const char *const devices[] = {
    "a.ps/CPS", "a.pdf/PDF", "a.svg/SVG", "a.png/PNG", "/NULL"
  };
  int style, i, other;

  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");
  unsetenv ("PGPLOT_PS_FONT");
  unsetenv ("GIZA_FONT");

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
      for (i = 0; i < (int) (sizeof (devices) / sizeof (devices[0])); i++)
        {
          check_box (devices[i]);
          check_length (devices[i]);

          /* while another device is open, on which there is text of another size */
          other = open_inches ("b.png/PNG");
          cpgsch (2.);
          cpgptxt (1., 1., 0., 0., TEXT);
          check_box (devices[i]);
          check_length (devices[i]);
          cpgslct (other);
          cpgclos ();
        }
      check_justified (0.);
      check_justified (0.5);
      check_justified (1.);
      check_cairo_device ();
      for (i = 0; i < (int) (sizeof (devices) / sizeof (devices[0])); i++)
        check_changes (devices[i], styles[style] == GIZA_PAGE_STYLE_GIZA);
      for (i = 0; i < (int) (sizeof (change_names) / sizeof (change_names[0])); i++)
        {
          check_drawn (i, 0);
          check_drawn (i, 1);
        }
      check_intervals (styles[style] == GIZA_PAGE_STYLE_GIZA);

      /* with a font from the environment, which on PGPLOT's pages is the second one that
       * is selected */
      setenv ("GIZA_FONT", "Courier", 1);
      check_box ("a.png/PNG");
      check_length ("a.png/PNG");
      check_justified (1.);
      unsetenv ("GIZA_FONT");

      if (failures > failures_before)
        fprintf (stderr, "%s pages: %d failures\n", style_names[style],
                 failures - failures_before);
    }
  return failures != 0;
}
