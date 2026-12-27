/* giza - a scientific plotting library built on cairo
 *
 * The color index, the color table and the ramp are settings of each device,
 * like the line width, so what is drawn on one device does not depend on the
 * colors last used or set on another.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <math.h>

/* The number of times an SVG file has something in one of the two spellings
 * of cairo */
static int
count_either (const char *file, const char *one, const char *other)
{
  char *svg = slurp (file);
  const int n = count (svg, one) + count (svg, other);

  CHECK (svg != NULL);
  free (svg);
  return n;
}

static int
current_index (void)
{
  int ci = -1;

  cpgqci (&ci);
  return ci;
}

static int
has_color (int ci, double red, double green, double blue)
{
  float r = -1.f, g = -1.f, b = -1.f;

  cpgqcr (ci, &r, &g, &b);
  if (fabs (r - red) < 1.e-3 && fabs (g - green) < 1.e-3 && fabs (b - blue) < 1.e-3)
    return 1;
  fprintf (stderr, "color %d is %g %g %g, not %g %g %g\n", ci, r, g, b, red, green, blue);
  return 0;
}

static int
has_range (int low, int high)
{
  int now_low = -1, now_high = -1;

  cpgqcir (&now_low, &now_high);
  if (now_low == low && now_high == high)
    return 1;
  fprintf (stderr, "range %d %d, not %d %d\n", now_low, now_high, low, high);
  return 0;
}

/* Whether the middle of the ramp, which images are drawn with, has a color */
static int
has_ramp (double red, double green, double blue)
{
  double r = -1., g = -1., b = -1.;

  giza_rgb_from_table (0.5, &r, &g, &b);
  if (fabs (r - red) < 1.e-3 && fabs (g - green) < 1.e-3 && fabs (b - blue) < 1.e-3)
    return 1;
  fprintf (stderr, "ramp is %g %g %g, not %g %g %g\n", r, g, b, red, green, blue);
  return 0;
}

/* A ramp from black to a color */
static void
set_ramp (float red, float green, float blue)
{
  const float l[] = { 0.f, 1.f }, r[] = { 0.f, red }, g[] = { 0.f, green }, b[] = { 0.f, blue };

  cpgctab (l, r, g, b, 2, 1., 0.5);
}

static void
check_index (void)
{
  const int first = cpgopen ("test-select-device-1.svg/SVG");
  const int second = cpgopen ("test-select-device-2.svg/SVG");

  CHECK (first > 0 && second > 0);

  cpgslct (first);
  CHECK (current_index () == 1);
  cpgsci (3);
  cpgslct (second);
  CHECK (current_index () == 1);
  cpgsci (2);
  cpgslct (first);
  CHECK (current_index () == 3);

  /* hatching is drawn in the current color */
  cpgswin (0., 1., 0., 1.);
  cpgsfs (3);
  cpgrect (0.2, 0.8, 0.2, 0.8);

  cpgclos ();
  cpgslct (second);
  CHECK (current_index () == 2);
  cpgclos ();

  /* color 3 is green, and 2 red */
  CHECK (count_either ("test-select-device-1.svg", "rgb(0%, 100%, 0%)",
                       "rgb(0%,100%,0%)") == 1);
  CHECK (count_either ("test-select-device-1.svg", "rgb(100%, 0%, 0%)",
                       "rgb(100%,0%,0%)") == 0);
}

/* What is set by set_first, and on the second device */
static void
set_first (void)
{
  int ier;

  cpgscir (20, 60);
  set_ramp (1., 0., 0.);
  cpgscr (0, 0.1, 0.2, 0.3);
  cpgscr (1, 0.4, 0.5, 0.6);
  cpgscr (16, 0.7, 0.8, 0.9);
  cpgshls (5, 0., 0.25, 0.);
  cpgscrn (6, "white", &ier);
}

static void
check_first (void)
{
  CHECK (has_range (20, 60));
  CHECK (has_ramp (0.5, 0., 0.));
  CHECK (has_color (0, 0.1, 0.2, 0.3));
  CHECK (has_color (1, 0.4, 0.5, 0.6));
  CHECK (has_color (16, 0.7, 0.8, 0.9));
  CHECK (has_color (5, 0.25, 0.25, 0.25));
  CHECK (has_color (6, 1., 1., 1.));
  CHECK (has_color (40, 0.5, 0., 0.));
  CHECK (has_color (60, 1., 0., 0.));
}

static void
set_second (void)
{
  cpgscir (30, 90);
  set_ramp (0., 1., 0.);
  cpgscr (0, 0.9, 0.8, 0.7);
  cpgscr (1, 0.6, 0.5, 0.4);
  cpgscr (16, 0.3, 0.2, 0.1);
}

static void
check_second (void)
{
  CHECK (has_range (30, 90));
  CHECK (has_ramp (0., 0.5, 0.));
  CHECK (has_color (0, 0.9, 0.8, 0.7));
  CHECK (has_color (1, 0.6, 0.5, 0.4));
  CHECK (has_color (16, 0.3, 0.2, 0.1));
  CHECK (has_color (5, 0., 1., 1.));
  CHECK (has_color (60, 0., 0.5, 0.));
  CHECK (has_color (90, 0., 1., 0.));
}

/* Colors that are set on each of two devices, while others come and go */
static void
check_table (void)
{
  const int first = cpgopen ("/NULL"), second = cpgopen ("/NULL");
  int third;

  CHECK (first > 0 && second > 0 && first != second);
  cpgslct (first);
  set_first ();
  cpgslct (second);
  set_second ();
  cpgslct (first);
  check_first ();
  cpgslct (second);
  check_second ();

  /* a ramp that is saved is not lost when a device is opened */
  cpgslct (first);
  giza_save_colour_table ();
  set_ramp (0., 0., 1.);
  third = cpgopen ("/NULL");
  CHECK (has_range (16, GIZA_COLOUR_INDEX_MAX));
  CHECK (has_ramp (0.5, 0.5, 0.5));
  CHECK (has_color (0, 0., 0., 0.) && has_color (1, 1., 1., 1.));
  giza_save_colour_table ();
  giza_set_colour_palette (GIZA_COLOUR_PALETTE_DEFAULT);
  cpgslct (first);
  CHECK (has_ramp (0., 0., 0.5));
  giza_restore_colour_table ();
  CHECK (has_ramp (0.5, 0., 0.));
  set_first ();
  cpgslct (second);
  check_second ();
  cpgslct (third);
  cpgclos ();

  cpgslct (first);
  check_first ();

  /* a device that cannot be opened leaves the current one as it is */
  CHECK (cpgopen ("/NOSUCHDEVICE") <= 0);
  check_first ();

  /* a cairo device has colors before it has a context, and again when it gets
   * its first one */
  third = giza_open_device_cairo ();
  CHECK (third > 0);
  cpgscr (0, 0., 0., 0.5);
  cpgscir (100, 110);
  CHECK (has_color (0, 0., 0., 0.5));
  cpgslct (first);
  check_first ();
  cpgslct (third);
  CHECK (has_color (0, 0., 0., 0.5));
  CHECK (has_range (100, 110));
  cpgclos ();

  cpgslct (first);
  check_first ();
  cpgclos ();
  cpgslct (second);
  check_second ();
  cpgclos ();
}

/* An alpha value is one of the colors too */
static void
check_alpha (void)
{
  double red, green, blue, alpha = -1.;
  const int first = cpgopen ("/NULL");
  int second;

  giza_set_colour_representation_alpha (3, 0., 1., 0., 0.25);
  second = cpgopen ("/NULL");
  giza_get_colour_representation_alpha (3, &red, &green, &blue, &alpha);
  CHECK (fabs (alpha - 1.) < 1.e-6);
  cpgslct (first);
  giza_get_colour_representation_alpha (3, &red, &green, &blue, &alpha);
  CHECK (fabs (alpha - 0.25) < 1.e-6);
  cpgclos ();
  cpgslct (second);
  cpgclos ();
}

/* A ramp that there is no room to save is not restored */
static void
check_saved_ramps (void)
{
  int i;

  CHECK (cpgopen ("/NULL") > 0);
  set_ramp (1., 0., 0.);
  for (i = 0; i < 10; i++)
    giza_save_colour_table ();
  set_ramp (0., 1., 0.);
  giza_save_colour_table ();
  set_ramp (0., 0., 1.);
  giza_restore_colour_table ();
  CHECK (has_ramp (0., 0., 0.5));
  giza_restore_colour_table ();
  CHECK (has_ramp (0.5, 0., 0.));
  cpgclos ();
}

/* A file for paper is black on white, though a PNG file is opened after it */
static void
check_paper_colors (void)
{
  const int first = cpgopen ("test-select-device-c.ps/CPS");
  const int second = cpgopen ("test-select-device-3.svg/SVG");
  const int third = cpgopen ("test-select-device.png/PNG");
  char *ps;

  CHECK (first > 0 && second > 0 && third > 0);
  CHECK (has_color (0, 0., 0., 0.) && has_color (1, 1., 1., 1.));
  cpgslct (first);
  CHECK (has_color (0, 1., 1., 1.) && has_color (1, 0., 0., 0.));
  cpgsci (1);
  cpgswin (0., 1., 0., 1.);
  cpgrect (0.2, 0.8, 0.2, 0.8);
  cpgclos ();
  cpgslct (second);
  cpgsci (1);
  cpgswin (0., 1., 0., 1.);
  cpgrect (0.2, 0.8, 0.2, 0.8);
  cpgclos ();
  cpgslct (third);
  cpgclos ();

  ps = slurp ("test-select-device-c.ps");
  CHECK (ps != NULL);
  CHECK (count (ps, "\n0 g\n") == 1);
  free (ps);
  CHECK (count_either ("test-select-device-3.svg", "rgb(0%, 0%, 0%)",
                       "rgb(0%,0%,0%)") >= 1);
}

/* The range can be set and queried when no device is open */
static void
check_no_device (void)
{
  cpgscir (40, 50);
  CHECK (has_range (40, 50));
  CHECK (cpgopen ("/NULL") > 0);
  CHECK (has_range (16, GIZA_COLOUR_INDEX_MAX));
  cpgscir (70, 80);
  cpgclos ();
  CHECK (has_range (70, 80));
}

int
main (void)
{
  int style;

  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");

  for (style = GIZA_PAGE_STYLE_GIZA; style <= GIZA_PAGE_STYLE_PGPLOT; style++)
    {
      CHECK (giza_set_page_style (style) == 0);
      check_index ();
      check_table ();
      check_alpha ();
      check_saved_ramps ();
      check_paper_colors ();
      check_no_device ();
    }
  remove ("test-select-device-c.ps");
  return failures != 0;
}
