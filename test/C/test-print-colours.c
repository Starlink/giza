/* giza - a scientific plotting library built on cairo
 *
 * The colors of print devices with PGPLOT's page: those that psdriv.f starts
 * with, and the gray that a color becomes when it is set on /PS or /VPS.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-print-colours.dir"
#define MONO "m.ps"
#define COLOUR "c.ps"

/* The last color number */
#define LAST 271

/* RINIT, GINIT, BINIT and SHADE of psdriv.f */
static const float in_colour[16][3] = {
  {1.f, 1.f, 1.f}, {0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 1.f, 0.f},
  {0.f, 0.f, 1.f}, {0.f, 1.f, 1.f}, {1.f, 0.f, 1.f}, {1.f, 1.f, 0.f},
  {1.f, 0.5f, 0.f}, {0.5f, 1.f, 0.f}, {0.f, 1.f, 0.5f}, {0.f, 0.5f, 1.f},
  {0.5f, 0.f, 1.f}, {1.f, 0.f, 0.5f}, {0.33f, 0.33f, 0.33f},
  {0.67f, 0.67f, 0.67f}
};
static const float shade[16] = {
  1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f,
  0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.33f, 0.67f
};

static void
open_device (const char *device)
{
  if (cpgopen (device) <= 0)
    {
      fprintf (stderr, "cannot open %s\n", device);
      exit (1);
    }
}

static int
is_colour (int ci, double red, double green, double blue)
{
  float r = -1.f, g = -1.f, b = -1.f;

  cpgqcr (ci, &r, &g, &b);
  if (fabs (r - red) < 1e-5 && fabs (g - green) < 1e-5 && fabs (b - blue) < 1e-5)
    return 1;
  fprintf (stderr, "color %d is %g %g %g, not %g %g %g\n", ci, r, g, b,
           red, green, blue);
  return 0;
}

static int
is_gray (int ci, double level)
{
  return is_colour (ci, level, level, level);
}

/* Whether every color from one number to another is a gray */
static int
are_gray (int from, int to)
{
  float r, g, b;
  int ci;

  for (ci = from; ci <= to; ci++)
    {
      cpgqcr (ci, &r, &g, &b);
      if (r != g || g != b)
        {
          fprintf (stderr, "color %d is %g %g %g\n", ci, r, g, b);
          return 0;
        }
    }
  return 1;
}

static int
starts_in_colour (void)
{
  int ci, ok = 1;

  for (ci = 0; ci < 16; ci++)
    ok &= is_colour (ci, in_colour[ci][0], in_colour[ci][1], in_colour[ci][2]);
  return ok;
}

static int
starts_in_gray (void)
{
  int ci, ok = 1;

  for (ci = 0; ci < 16; ci++)
    ok &= is_gray (ci, shade[ci]);
  return ok && are_gray (16, LAST);
}

/* The colors of each device before any is set */
static void
test_first_colours (void)
{
  static const char *const colour[] = {
    COLOUR "/CPS", COLOUR "/VCPS", COLOUR, "c.pdf/PDF",
    "c.pdf/VPDF", "c.svg/SVG",
    "c.svg/VSVG"
  };
  static const char *const mono[] = { MONO "/PS", MONO "/VPS" };
  size_t i;

  for (i = 0; i < sizeof (colour) / sizeof (colour[0]); i++)
    {
      open_device (colour[i]);
      CHECK (starts_in_colour ());
      CHECK (are_gray (16, LAST));
      cpgclos ();
      CHECK (giza_open_device (colour[i], "pgplot") > 0);
      CHECK (starts_in_colour ());
      cpgclos ();
    }

  for (i = 0; i < sizeof (mono) / sizeof (mono[0]); i++)
    {
      open_device (mono[i]);
      CHECK (starts_in_gray ());
      cpgclos ();
      CHECK (giza_open_device (mono[i], "pgplot") > 0);
      CHECK (starts_in_gray ());
      cpgclos ();
    }

  /* a screen, or an image of one, is white on black */
  open_device ("c.png/PNG");
  CHECK (is_gray (0, 0.));
  CHECK (is_gray (1, 1.));
  CHECK (is_colour (2, 1., 0., 0.));
  cpgclos ();
}

/* A color becomes 0.30 R + 0.59 G + 0.11 B when it is set */
static void
test_set_colour (void)
{
  float r, g, b, r2, g2, b2;
  double red, green, blue, alpha;
  int i, ier = 1;

  open_device (MONO "/PS");

  cpgscr (20, 1.f, 0.f, 0.f);
  CHECK (is_gray (20, 0.30));
  cpgscr (21, 0.f, 1.f, 0.f);
  CHECK (is_gray (21, 0.59));
  cpgscr (22, 0.f, 0.f, 1.f);
  CHECK (is_gray (22, 0.11));
  cpgscr (23, 0.2f, 0.4f, 0.8f);
  CHECK (is_gray (23, 0.30 * 0.2 + 0.59 * 0.4 + 0.11 * 0.8));
  cpgscr (0, 1.f, 1.f, 0.f);
  CHECK (is_gray (0, 0.89));
  cpgshls (24, 120.f, 0.5f, 1.f);
  CHECK (are_gray (24, 24));
  cpgscrn (25, "RED", &ier);
  CHECK (ier == 0);
  CHECK (is_gray (25, 0.30));

  /* a gray does not change at all, however often it is set */
  cpgqcr (23, &r, &g, &b);
  for (i = 0; i < 100; i++)
    {
      cpgqcr (23, &r2, &g2, &b2);
      cpgscr (23, r2, g2, b2);
    }
  cpgqcr (23, &r2, &g2, &b2);
  CHECK (r2 == r && g2 == g && b2 == b);
  cpgscr (24, 1.f, 1.f, 1.f);
  cpgqcr (24, &r, &g, &b);
  CHECK (r == 1.f && g == 1.f && b == 1.f);

  /* an alpha value stays as it is */
  giza_set_colour_representation_alpha (26, 0., 1., 0., 0.25);
  giza_get_colour_representation_alpha (26, &red, &green, &blue, &alpha);
  CHECK (is_gray (26, 0.59));
  CHECK (red == green && green == blue && alpha == 0.25);

  giza_set_colour_palette (5);
  CHECK (are_gray (0, LAST));
  CHECK (is_gray (2, 0.30 * 0.9 + 0.59 * 0.6));
  cpgclos ();

  open_device (COLOUR "/CPS");
  cpgscr (20, 1.f, 0.f, 0.f);
  CHECK (is_colour (20, 1., 0., 0.));
  cpgclos ();
}

/* The color table of images, and the color numbers that it sets */
static void
test_colour_table (void)
{
  static const float position[3] = { 0.f, 0.5f, 1.f };
  static const float red[3] = { 1.f, 0.f, 0.f };
  static const float green[3] = { 0.f, 1.f, 0.f };
  static const float blue[3] = { 0.f, 0.f, 1.f };
  double r, g, b;

  open_device (MONO "/PS");
  cpgscir (100, 104);
  cpgctab (position, red, green, blue, 3, 1.f, 0.5f);
  CHECK (is_gray (100, 0.30));
  CHECK (is_gray (101, 0.5 * (0.30 + 0.59)));
  CHECK (is_gray (102, 0.59));
  CHECK (is_gray (103, 0.5 * (0.59 + 0.11)));
  CHECK (is_gray (104, 0.11));

  giza_save_colour_table ();
  giza_set_colour_table_gray ();
  CHECK (is_gray (104, 1.));
  giza_restore_colour_table ();
  giza_rgb_from_table (1., &r, &g, &b);
  CHECK (fabs (r - 0.11) < 1e-5 && r == g && g == b);

  cpgctab (position, red, green, blue, 3, -1.f, 0.5f);
  CHECK (is_gray (100, 0.11));
  CHECK (is_gray (104, 0.30));
  cpgclos ();
}

/* PGPLOT_PS_COLOR makes /PS and /VPS the same as /CPS and /VCPS */
static void
test_environment (void)
{
  setenv ("PGPLOT_PS_COLOR", "NO", 1);
  open_device (COLOUR "/PS");
  CHECK (starts_in_colour ());
  /* it was read when the device was opened */
  unsetenv ("PGPLOT_PS_COLOR");
  cpgscr (20, 1.f, 0.f, 0.f);
  CHECK (is_colour (20, 1., 0., 0.));
  cpgclos ();

  setenv ("PGPLOT_PS_COLOR", "1", 1);
  open_device (COLOUR "/VPS");
  CHECK (starts_in_colour ());
  cpgclos ();

  /* blanks are the same as nothing */
  setenv ("PGPLOT_PS_COLOR", "", 1);
  open_device (MONO "/PS");
  CHECK (starts_in_gray ());
  cpgclos ();
  setenv ("PGPLOT_PS_COLOR", "  ", 1);
  open_device (MONO "/PS");
  CHECK (starts_in_gray ());
  setenv ("PGPLOT_PS_COLOR", "1", 1);
  cpgscr (20, 1.f, 0.f, 0.f);
  CHECK (is_gray (20, 0.30));
  cpgclos ();
  unsetenv ("PGPLOT_PS_COLOR");
}

/* One device in gray and one in color, both open */
static void
test_two_devices (void)
{
  int mono, colour;

  mono = cpgopen (MONO "/PS");
  colour = cpgopen (COLOUR "/CPS");
  CHECK (mono > 0 && colour > 0);
  CHECK (starts_in_colour ());
  cpgscr (20, 1.f, 0.f, 0.f);
  cpgslct (mono);
  CHECK (starts_in_gray ());
  cpgscr (20, 1.f, 0.f, 0.f);
  CHECK (is_gray (20, 0.30));
  cpgslct (colour);
  CHECK (is_colour (20, 1., 0., 0.));
  cpgclos ();
  cpgslct (mono);
  cpgclos ();
}

/* In Giza's own style there is no monochrome device */
static void
test_giza_style (void)
{
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  open_device (MONO "/PS");
  CHECK (is_gray (0, 1.));
  CHECK (is_gray (1, 0.));
  CHECK (is_colour (2, 1., 0., 0.));
  cpgscr (20, 0.f, 1.f, 0.f);
  CHECK (is_colour (20, 0., 1., 0.));
  cpgclos ();
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
}

/* Draws with a color, a color table and a color number of an image, and
 * returns the file */
static char *
drawing (const char *device, const char *file)
{
  static const float position[2] = { 0.f, 1.f };
  static const float red[2] = { 1.f, 1.f }, none[2] = { 0.f, 0.f };
  static const float data[4] = { 0.f, 1.f, 1.f, 0.f };
  static const float tr[6] = { 0.f, 0.2f, 0.f, 0.f, 0.f, 0.2f };
  static const int pixels[2] = { 20, 20 };

  remove (file);
  open_device (device);
  cpgscr (20, 1.f, 0.f, 0.f);
  cpgsci (20);
  cpgrect (0.1f, 0.2f, 0.1f, 0.2f);
  cpgptxt (0.5f, 0.9f, 0.f, 0.f, "label");
  cpgsfs (3);
  cpgrect (0.3f, 0.4f, 0.7f, 0.8f);
  cpgpixl (pixels, 2, 1, 1, 2, 1, 1, 0.6f, 0.7f, 0.1f, 0.2f);
  cpgscir (30, 40);
  cpgctab (position, red, none, none, 2, 1.f, 0.5f);
  cpgimag (data, 2, 2, 1, 2, 1, 2, 0.f, 1.f, tr);
  cpgclos ();
  return slurp (file);
}

/* The operators that set colors in the file, and the kind of its images */
static void
test_file (void)
{
  char *text = drawing (COLOUR "/CPS", COLOUR);

  CHECK (count (text, "\n1 0 0 rg\n") > 0);
  CHECK (count (text, "/DeviceRGB") > 0);
  free (text);

  text = drawing (MONO "/PS", MONO);
  CHECK (count (text, "\n0.3 g\n") > 0);
  CHECK (count (text, " rg\n") == 0);
  CHECK (count (text, "/DeviceGray") > 0);
  CHECK (count (text, "/DeviceRGB") == 0);
  free (text);
}

int
main (void)
{
  unsetenv ("GIZA_PALETTE");
  unsetenv ("PGPLOT_PS_COLOR");

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  test_first_colours ();
  test_set_colour ();
  test_colour_table ();
  test_environment ();
  test_two_devices ();
  test_giza_style ();
  test_file ();
  return failures != 0;
}
