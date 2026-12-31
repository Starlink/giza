/* giza - a scientific plotting library built on cairo
 *
 * PNG files with PGPLOT's page: the size, names and colors of its pndriv.c,
 * and the thickness of its lines. Also the transparent PNG file, on which
 * anything drawn in color 0 leaves a hole, in both styles of page.
 */
#include "check.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <stdint.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-png-pgplot.dir"

#define BLACK 0xff000000u
#define WHITE 0xffffffffu
#define RED 0xffff0000u
#define GREEN 0xff00ff00u
#define BLUE 0xff0000ffu

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

/* The color number given a transparent blue by use_alpha */
#define ALPHA_INDEX 20

/* A file that has been read back */
typedef struct
{
  cairo_surface_t *surface;
  int width, height;
} image_t;

static int
exists (const char *path)
{
  return access (path, F_OK) == 0;
}

static int
near (double a, double b, double tolerance)
{
  return fabs (a - b) <= tolerance;
}

/* A file that cannot be read has no size */
static image_t
load (const char *file)
{
  image_t image = { cairo_image_surface_create_from_png (file), 0, 0 };
  const cairo_status_t status = cairo_surface_status (image.surface);

  if (status == CAIRO_STATUS_SUCCESS)
    {
      image.width = cairo_image_surface_get_width (image.surface);
      image.height = cairo_image_surface_get_height (image.surface);
    }
  else
    fprintf (stderr, "%s: %s\n", file, cairo_status_to_string (status));
  CHECK (status == CAIRO_STATUS_SUCCESS);
  return image;
}

static void
unload (image_t image)
{
  cairo_surface_destroy (image.surface);
}

/* The pixel in column x and row y, counting from 0 at the lower left. The
 * color is multiplied by the alpha, which is in the highest byte. */
static uint32_t
pixel (image_t image, int x, int y)
{
  static int outside;
  const unsigned char *row;
  uint32_t value;

  if (x < 0 || x >= image.width || y < 0 || y >= image.height)
    {
      /* once is enough, as a file that is missing has no pixels at all */
      if (!outside++)
        CHECK (!"pixel outside the image");
      return 0x12345678u;
    }
  row = cairo_image_surface_get_data (image.surface)
    + (image.height - 1 - y) * cairo_image_surface_get_stride (image.surface);
  memcpy (&value, row + 4 * x, sizeof (value));
  /* cairo writes an image with no transparent pixels without alpha */
  if (cairo_image_surface_get_format (image.surface) == CAIRO_FORMAT_RGB24)
    value |= 0xff000000u;
  return value;
}

static int
alpha_of (uint32_t value)
{
  return (int) (value >> 24);
}

static int
has_size (const char *file, int width, int height)
{
  const image_t image = load (file);
  const int ok = image.width == width && image.height == height;

  if (!ok)
    fprintf (stderr, "%s: %d by %d pixels, not %d by %d\n", file,
             image.width, image.height, width, height);
  unload (image);
  return ok;
}

/* Whether all of an image has the given color */
static int
is_blank (const char *file, uint32_t color)
{
  const image_t image = load (file);
  int blank = image.width > 0;
  int x, y;

  for (y = 0; blank && y < image.height; y++)
    for (x = 0; blank && x < image.width; x++)
      blank = pixel (image, x, y) == color;
  unload (image);
  return blank;
}

static int
is_opaque (image_t image)
{
  int x, y;

  for (y = 0; y < image.height; y++)
    for (x = 0; x < image.width; x++)
      if (alpha_of (pixel (image, x, y)) != 0xff)
        return 0;
  return image.height > 0;
}

/* The number of white pixels within a distance of a point, or -1 if any there
 * is neither black nor white */
static int
dots_near (image_t image, double x, double y, int distance)
{
  const int column = (int) floor (x), row = (int) floor (y);
  int i, j, n = 0;

  for (j = MAX (0, row - distance); j <= MIN (image.height - 1, row + distance); j++)
    for (i = MAX (0, column - distance); i <= MIN (image.width - 1, column + distance); i++)
      {
        const uint32_t value = pixel (image, i, j);

        if (value != WHITE && value != BLACK)
          return -1;
        n += value == WHITE;
      }
  return n;
}

static int
dots_in (image_t image)
{
  return dots_near (image, 0., 0., MAX (image.width, image.height));
}

/* The amount of white in part of a black image, in pixels */
static double
white_in (image_t image, int x1, int x2, int y1, int y2)
{
  double sum = 0.;
  int x, y;

  for (y = y1; y <= y2; y++)
    for (x = x1; x <= x2; x++)
      sum += (pixel (image, x, y) & 0xff) / 255.;
  return sum;
}

/* Make world coordinates pixels from the lower left corner of the page, so
 * that the center of a pixel is at a half */
static void
use_pixels (void)
{
  float x1, x2, y1, y2;

  cpgqvsz (3, &x1, &x2, &y1, &y2);
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., x2 - x1, 0., y2 - y1);
}

static int
open_device (const char *device)
{
  const int devid = cpgopen (device);

  CHECK (devid > 0);
  use_pixels ();
  return devid;
}

/* A filled rectangle, in pixels, in a color */
static void
fill (int ci, float x1, float x2, float y1, float y2)
{
  cpgsci (ci);
  cpgsfs (1);
  cpgrect (x1, x2, y1, y2);
}

static void
draw_mark (void)
{
  fill (1, 10., 20., 10., 20.);
}

/* A file with one page */
static const char *
one_page (const char *device, const char *file)
{
  open_device (device);
  draw_mark ();
  cpgclos ();
  return file;
}

static void
check_size (void)
{
  static const struct
  {
    const char *width, *height;
  } defaults[] = {
    /* both are needed, and both must be positive */
    { "400", NULL }, { NULL, "300" }, { "400", "0" }, { "-400", "300" },
    { "wide", "300" }, { "400", "" }
  };
  float x1, x2, y1, y2, u1, u2, v1, v2;
  size_t i;

  CHECK (has_size (one_page ("a.png/PNG", "a.png"), 850, 680));
  CHECK (has_size (one_page ("a.png/TPNG", "a.png"), 850, 680));

  setenv ("PGPLOT_PNG_WIDTH", "400", 1);
  setenv ("PGPLOT_PNG_HEIGHT", "300", 1);
  CHECK (cpgopen ("a.png/PNG") > 0);
  cpgqvsz (3, &x1, &x2, &y1, &y2);
  cpgqvsz (1, &u1, &u2, &v1, &v2);
  CHECK (near (x2 - x1, 400., 1.e-3) && near (y2 - y1, 300., 1.e-3));
  /* still 85 dots to the inch */
  CHECK (near ((x2 - x1) / (u2 - u1), 85., 1.e-3));
  CHECK (near ((y2 - y1) / (v2 - v1), 85., 1.e-3));
  cpgeras ();
  cpgclos ();
  CHECK (has_size ("a.png", 400, 300));
  CHECK (has_size (one_page ("a.png/TPNG", "a.png"), 400, 300));

  for (i = 0; i < sizeof (defaults) / sizeof (defaults[0]); i++)
    {
      unsetenv ("PGPLOT_PNG_WIDTH");
      unsetenv ("PGPLOT_PNG_HEIGHT");
      if (defaults[i].width)
        setenv ("PGPLOT_PNG_WIDTH", defaults[i].width, 1);
      if (defaults[i].height)
        setenv ("PGPLOT_PNG_HEIGHT", defaults[i].height, 1);
      CHECK (has_size (one_page ("a.png/PNG", "a.png"), 850, 680));
    }
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");

  /* a size given when the device is opened */
  CHECK (giza_open_device_size ("a.png/PNG", "pgplot", 4., 2., GIZA_UNITS_INCHES) > 0);
  draw_mark ();
  cpgclos ();
  CHECK (has_size ("a.png", 340, 170));
}

/* PGPAP starts a page of the new size. Whatever has been drawn, a width of 0
 * is for the largest page of that shape in the default size. */
static void
check_paper (void)
{
  float x1, x2, y1, y2;
  image_t image;

  unlink ("a_2.png");
  unlink ("a_3.png");
  open_device ("a.png/PNG");
  cpgpap (4., 0.5);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (near (x2 - x1, 4., 1.e-3) && near (y2 - y1, 2., 1.e-3));
  use_pixels ();
  draw_mark ();
  cpgpap (0., 1.);
  cpgpage ();
  cpgpap (0., 1.);
  use_pixels ();
  draw_mark ();
  cpgclos ();
  CHECK (has_size ("a.png", 340, 170));
  CHECK (has_size ("a_2.png", 680, 680));
  CHECK (!exists ("a_3.png"));

  /* the new page has its background and what was set before */
  image = load ("a_2.png");
  CHECK (pixel (image, 0, 0) == BLACK && pixel (image, 679, 679) == BLACK);
  CHECK (pixel (image, 15, 15) == WHITE);
  unload (image);

  setenv ("PGPLOT_PNG_WIDTH", "400", 1);
  setenv ("PGPLOT_PNG_HEIGHT", "300", 1);
  open_device ("a.png/TPNG");
  cpgpap (0., 0.5);
  use_pixels ();
  draw_mark ();
  cpgclos ();
  CHECK (has_size ("a.png", 400, 200));
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");
}

static void
check_names (void)
{
  static const char *files[] = {
    "pgplot.png", "plain", "plain.png", "x.png", "p.png", "p_1.png",
    "p_2.png", "p_3.png", "p_0000.png", "p_0001.png"
  };
  size_t i;

  for (i = 0; i < sizeof (files) / sizeof (files[0]); i++)
    unlink (files[i]);

  one_page ("/PNG", NULL);
  CHECK (exists ("pgplot.png"));
  unlink ("pgplot.png");
  one_page ("/TPNG", NULL);
  CHECK (exists ("pgplot.png"));
  one_page ("plain/PNG", NULL);
  CHECK (exists ("plain") && !exists ("plain.png"));
  one_page ("x.png", NULL);
  CHECK (exists ("x.png"));

  /* a page with nothing on it is not output */
  open_device ("p.png/PNG");
  cpgpage ();
  draw_mark ();
  cpgpage ();
  cpgbbuf ();
  cpgebuf ();
  cpgupdt ();
  cpgpage ();
  use_pixels ();
  fill (2, 30., 40., 30., 40.);
  cpgpage ();
  cpgupdt ();
  cpgclos ();
  CHECK (exists ("p.png") && exists ("p_2.png"));
  CHECK (!exists ("p_1.png") && !exists ("p_3.png"));
  CHECK (!exists ("p_0000.png") && !exists ("p_0001.png"));
  {
    const image_t one = load ("p.png"), two = load ("p_2.png");

    CHECK (pixel (one, 15, 15) == WHITE && pixel (one, 35, 35) == BLACK);
    CHECK (pixel (two, 15, 15) == BLACK && pixel (two, 35, 35) == RED);
    unload (one);
    unload (two);
  }

  /* except for the first, if there is no file yet */
  unlink ("e.png");
  CHECK (cpgopen ("e.png/PNG") > 0);
  cpgpage ();
  cpgclos ();
  CHECK (is_blank ("e.png", BLACK));
  unlink ("e.png");
  CHECK (cpgopen ("e.png/TPNG") > 0);
  cpgpage ();
  cpgclos ();
  CHECK (is_blank ("e.png", 0));

  /* erasing counts as drawing */
  unlink ("e_2.png");
  CHECK (cpgopen ("e.png/PNG") > 0);
  cpgeras ();
  cpgpage ();
  use_pixels ();
  draw_mark ();
  cpgclos ();
  CHECK (is_blank ("e.png", BLACK));
  CHECK (exists ("e_2.png"));
}

/* What is drawn on a page to see whether it is written */
static void
draw_histogram_1 (void)
{
  const float data[] = { 1.f, 3.f, 3.f, 5.f, 7.f };

  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 10., 0., 5.);
  cpghist (5, data, 0., 10., 5, 1);
}

static void
draw_histogram_3 (void)
{
  const float data[] = { 1.f, 3.f, 3.f, 5.f, 7.f };

  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 10., 0., 5.);
  cpghist (5, data, 0., 10., 5, 3);
}

static void
draw_histogram_5 (void)
{
  const float data[] = { 1.f, 3.f, 3.f, 5.f, 7.f };

  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 10., 0., 5.);
  cpghist (5, data, 0., 10., 5, 5);
}

static void
draw_no_box (void)
{
  cpgenv (0., 1., 0., 1., 0, -2);
}

static void
draw_blank_labels (void)
{
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 1., 0., 1.);
  cpglab (" ", "", " ");
}

static void
draw_outside (void)
{
  const float x[] = { 2.f, 3.f }, y[] = { 2.f, 3.f };

  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 1., 0., 1.);
  cpgline (2, x, y);
}

static void
draw_nothing (void)
{
}

/* A page is written if there is something on it, whatever was called */
static void
check_written (void)
{
  static const struct
  {
    void (*draw) (void);
    int written;
  } cases[] = {
    { draw_histogram_1, 1 }, { draw_histogram_3, 1 }, { draw_histogram_5, 1 },
    { cpgeras, 1 }, { draw_mark, 1 },
    { draw_no_box, 0 }, { draw_blank_labels, 0 }, { draw_outside, 0 },
    { draw_nothing, 0 }
  };
  size_t i;
  int advance, transparent;

  for (i = 0; i < sizeof (cases) / sizeof (cases[0]); i++)
    for (advance = 0; advance < 2; advance++)
      for (transparent = 0; transparent < 2; transparent++)
        {
          const int before = failures;
          image_t image;

          unlink ("w.png");
          unlink ("w_2.png");
          unlink ("w_3.png");
          open_device (transparent ? "w.png/TPNG" : "w.png/PNG");
          if (advance)
            {
              cpgpage ();
              use_pixels ();
            }
          cases[i].draw ();
          cpgpage ();
          use_pixels ();
          fill (2, 30., 40., 30., 40.);
          cpgclos ();

          CHECK (exists ("w.png") && !exists ("w_3.png"));
          CHECK (exists ("w_2.png") == cases[i].written);
          image = load (cases[i].written ? "w_2.png" : "w.png");
          CHECK (pixel (image, 35, 35) == RED);
          CHECK (pixel (image, 15, 15) == (transparent ? 0 : BLACK));
          unload (image);
          if (failures != before)
            fprintf (stderr, "case %d, %s first page, %s\n", (int) i,
                     advance ? "after" : "on", transparent ? "/TPNG" : "/PNG");
        }
}

/* A device that cannot be opened leaves the other one in use */
static void
check_failure (void)
{
  const int first = open_device ("ok.png/PNG");
  int now;

  CHECK (cpgopen ("no/such/dir/x.png/PNG") <= 0);
  CHECK (cpgopen ("no/such/dir/x.png/TPNG") <= 0);

  /* larger than cairo allows */
  unlink ("huge.png");
  setenv ("PGPLOT_PNG_WIDTH", "1000000", 1);
  setenv ("PGPLOT_PNG_HEIGHT", "1000000", 1);
  CHECK (cpgopen ("huge.png/PNG") <= 0);
  CHECK (!exists ("huge.png"));
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");

  cpgqid (&now);
  CHECK (now == first);
  draw_mark ();
  cpgclos ();
  CHECK (has_size ("ok.png", 850, 680));
}

static void
check_colors (void)
{
  float red, green, blue;
  image_t image;
  int page;

  /* white on black, also if giza opened the device */
  open_device ("c.png/PNG");
  cpgqcr (0, &red, &green, &blue);
  CHECK (red == 0.f && green == 0.f && blue == 0.f);
  cpgqcr (1, &red, &green, &blue);
  CHECK (red == 1.f && green == 1.f && blue == 1.f);
  draw_mark ();
  cpgclos ();
  image = load ("c.png");
  CHECK (pixel (image, 5, 5) == BLACK);
  CHECK (pixel (image, 15, 15) == WHITE);
  unload (image);

  CHECK (giza_open_device ("c.png/PNG", "pgplot") > 0);
  use_pixels ();
  draw_mark ();
  giza_close_device ();
  image = load ("c.png");
  CHECK (pixel (image, 5, 5) == BLACK);
  CHECK (pixel (image, 15, 15) == WHITE);
  unload (image);

  /* a background that is set before the first page is drawn */
  open_device ("c.png/PNG");
  cpgscr (0, 0., 0., 1.);
  for (page = 0; page < 2; page++)
    {
      cpgpage ();
      use_pixels ();
      draw_mark ();
    }
  cpgclos ();
  for (page = 0; page < 2; page++)
    {
      image = load (page == 0 ? "c.png" : "c_2.png");
      CHECK (pixel (image, 5, 5) == BLUE);
      CHECK (pixel (image, 15, 15) == WHITE);
      unload (image);
    }
}

/* A white page with a black box, as set by a program that keeps its colors */
static void
draw_saved_colors (void)
{
  cpgscr (0, 1., 1., 1.);
  cpgscr (1, 0., 0., 0.);
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 1., 0., 1.);
  cpgbox ("BCNST", 0., 0, "BCNST", 0., 0);
}

/* The background is color 0 as it is when the page is written */
static void
check_background (void)
{
  image_t image;
  int x, y, white = 0;

  unlink ("d_2.png");
  unlink ("d_3.png");
  cpgopen ("d.png/PNG");
  draw_saved_colors ();
  cpgclos ();
  image = load ("d.png");
  for (y = 0; y < image.height; y++)
    for (x = 0; x < image.width; x++)
      white += pixel (image, x, y) == WHITE;
  CHECK (white > 570000 && white < 850 * 680 - 1000);
  CHECK (is_opaque (image));
  unload (image);

  /* it changes after drawing, and what was drawn in color 0 with it */
  open_device ("d.png/PNG");
  fill (2, 20., 580., 20., 580.);
  fill (0, 30., 80., 30., 80.);
  cpgsch (4.);
  cpgtext (200., 100., "Holes");
  cpgscr (0, 0., 0., 1.);
  cpgclos ();
  image = load ("d.png");
  CHECK (pixel (image, 5, 5) == BLUE && pixel (image, 845, 675) == BLUE);
  CHECK (pixel (image, 25, 25) == RED);
  CHECK (pixel (image, 50, 50) == BLUE);
  {
    int blue = 0, black = 0;

    for (y = 90; y < 160; y++)
      for (x = 190; x < 400; x++)
        {
          blue += pixel (image, x, y) == BLUE;
          black += pixel (image, x, y) == BLACK;
        }
    CHECK (blue > 300 && black == 0);
  }
  CHECK (is_opaque (image));
  unload (image);

  /* a change after a page has ended is for the next one */
  open_device ("d.png/PNG");
  draw_mark ();
  cpgscr (0, 0., 1., 0.);
  cpgpage ();
  cpgscr (0, 0., 0., 1.);
  use_pixels ();
  draw_mark ();
  cpgpage ();
  cpgscr (0, 1., 0., 0.);
  cpgclos ();
  image = load ("d.png");
  CHECK (pixel (image, 5, 5) == GREEN && pixel (image, 15, 15) == WHITE);
  CHECK (is_opaque (image));
  unload (image);
  image = load ("d_2.png");
  CHECK (pixel (image, 5, 5) == BLUE && pixel (image, 15, 15) == WHITE);
  CHECK (is_opaque (image));
  unload (image);
  CHECK (!exists ("d_3.png"));

  /* also on a page that has been erased, or not drawn on */
  open_device ("d.png/PNG");
  fill (2, 20., 580., 20., 580.);
  cpgeras ();
  cpgscr (0, 0., 0., 1.);
  cpgclos ();
  CHECK (is_blank ("d.png", BLUE));
  cpgopen ("d.png/PNG");
  cpgscr (0, 0., 0., 1.);
  cpgclos ();
  CHECK (is_blank ("d.png", BLUE));

  /* and is never transparent */
  open_device ("d.png/PNG");
  giza_set_colour_representation_alpha (0, 0., 0., 1., 0.25);
  cpgclos ();
  CHECK (is_blank ("d.png", BLUE));
}

/* Whether a page has the mark and nothing else in the corner around it */
static int
has_mark (const char *file, uint32_t background, uint32_t mark)
{
  const image_t image = load (file);
  const uint32_t beside = pixel (image, 5, 5), on = pixel (image, 15, 15);

  unload (image);
  if (beside == background && on == mark)
    return 1;
  fprintf (stderr, "%s: %08x on %08x, not %08x on %08x\n", file, (unsigned) on,
           (unsigned) beside, (unsigned) mark, (unsigned) background);
  return 0;
}

/* PGPLOT_BACKGROUND and PGPLOT_FOREGROUND, as on a screen */
static void
check_environment (void)
{
  setenv ("PGPLOT_BACKGROUND", "white", 1);
  setenv ("PGPLOT_FOREGROUND", "Red", 1);
  CHECK (has_mark (one_page ("v.png/PNG", "v.png"), WHITE, RED));
  /* a page with nothing on it */
  cpgopen ("v.png/PNG");
  cpgeras ();
  cpgclos ();
  CHECK (is_blank ("v.png", WHITE));
  unsetenv ("PGPLOT_BACKGROUND");
  CHECK (has_mark (one_page ("v.png/PNG", "v.png"), BLACK, RED));
  unsetenv ("PGPLOT_FOREGROUND");
  CHECK (has_mark (one_page ("v.png/PNG", "v.png"), BLACK, WHITE));
}

static void
set_black_on_white (void)
{
  cpgscr (0, 1., 1., 1.);
  cpgscr (1, 0., 0., 0.);
}

/* Bind a cairo device to a context, which sets its colors, and close it */
static void
use_cairo_device (void)
{
  cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, 50, 50);
  cairo_t *context = cairo_create (surface);

  CHECK (giza_open_device_cairo () > 0);
  CHECK (giza_set_cairo_context (context) == 0);
  set_black_on_white ();
  giza_close_device ();
  cairo_destroy (context);
  cairo_surface_destroy (surface);
}

/* The colors of a file are its own, whatever is done with another device. The
 * names are those of its two pages. */
static void
check_other_device (const char *page_1, const char *page_2)
{
  static const char *const devices[] = { "other.ps/CPS", "other.png/PNG", "other.svg/SVG" };
  int first, second, closed;
  size_t i;

  /* another device is opened, and has other colors, between two pages */
  for (i = 0; i < sizeof (devices) / sizeof (devices[0]); i++)
    for (closed = 0; closed < 2; closed++)
      {
        const int before = failures;

        first = open_device ("two.png/PNG");
        draw_mark ();
        second = open_device (devices[i]);
        set_black_on_white ();
        draw_mark ();
        if (closed)
          cpgclos ();
        cpgslct (first);
        cpgpage ();
        use_pixels ();
        draw_mark ();
        cpgclos ();
        if (!closed)
          {
            cpgslct (second);
            cpgclos ();
          }
        CHECK (has_mark (page_1, BLACK, WHITE));
        CHECK (has_mark (page_2, BLACK, WHITE));
        if (failures != before)
          fprintf (stderr, "with %s, %s\n", devices[i], closed ? "closed" : "open");
      }

  /* and before anything is drawn on the only page */
  first = open_device ("two.png/PNG");
  second = open_device ("other.ps/CPS");
  cpgslct (first);
  draw_mark ();
  cpgclos ();
  cpgslct (second);
  cpgclos ();
  CHECK (has_mark ("two.png", BLACK, WHITE));

  /* the colors are changed on the other one only */
  first = open_device ("other.png/PNG");
  second = open_device ("two.png/PNG");
  draw_mark ();
  cpgslct (first);
  set_black_on_white ();
  cpgslct (second);
  cpgpage ();
  use_pixels ();
  draw_mark ();
  cpgclos ();
  cpgslct (first);
  cpgclos ();
  CHECK (has_mark (page_1, BLACK, WHITE));
  CHECK (has_mark (page_2, BLACK, WHITE));

  /* or on this one only. The page begins after that, as in Giza's style the
   * background is painted then. */
  first = open_device ("two.png/PNG");
  set_black_on_white ();
  cpgpage ();
  use_pixels ();
  second = open_device ("other.png/PNG");
  draw_mark ();
  cpgslct (first);
  draw_mark ();
  cpgclos ();
  cpgslct (second);
  cpgclos ();
  CHECK (has_mark ("two.png", WHITE, BLACK));
  CHECK (has_mark ("other.png", BLACK, WHITE));

  /* a device that draws on a context of the caller's */
  first = open_device ("two.png/PNG");
  draw_mark ();
  use_cairo_device ();
  cpgslct (first);
  cpgpage ();
  use_pixels ();
  draw_mark ();
  cpgclos ();
  CHECK (has_mark (page_1, BLACK, WHITE));
  CHECK (has_mark (page_2, BLACK, WHITE));
}

/* Draws a horizontal line */
static void
draw_across (float x1, float x2, float y)
{
  const float x[] = { x1, x2 }, ys[] = { y, y };

  cpgline (2, x, ys);
}

/* A line is one pixel thick and 1/200 inch more for each unit of width after
 * the first, with round ends and corners */
static void
check_lines (void)
{
  const float x[] = { 500.5, 500.5 }, y[] = { 50.5, 150.5 };
  int page, ls;

  unlink ("l_2.png");
  open_device ("l.png/PNG");
  for (page = 0; page < 2; page++)
    {
      cpgpage ();
      use_pixels ();
      cpgslw (1);
      draw_across (50.5, 150.5, 100.5);
      cpgline (2, x, y);
      cpgslw (5);
      draw_across (50.5, 150.5, 200.5);
      cpgslw (41);
      draw_across (300.5, 400.5, 300.5);
      cpgsfs (2);
      cpgrect (500.5, 600.5, 300.5, 400.5);
      cpgslw (1);
      for (ls = 2; ls <= 5; ls++)
        {
          cpgsls (ls);
          draw_across (50.5, 450.5, 500.5 + 20 * ls);
        }
      cpgsls (1);
    }
  cpgclos ();

  for (page = 0; page < 2; page++)
    {
      const image_t image = load (page == 0 ? "l.png" : "l_2.png");

      CHECK (pixel (image, 100, 100) == WHITE);
      CHECK (pixel (image, 100, 99) == BLACK && pixel (image, 100, 101) == BLACK);
      CHECK (pixel (image, 500, 100) == WHITE);
      CHECK (pixel (image, 499, 100) == BLACK && pixel (image, 501, 100) == BLACK);
      CHECK (near (white_in (image, 100, 100, 190, 210), 2.7, 0.05));

      /* 18 pixels thick */
      CHECK (near (white_in (image, 350, 350, 280, 320), 18., 0.05));
      CHECK (pixel (image, 293, 300) == WHITE && pixel (image, 289, 300) == BLACK);
      CHECK (pixel (image, 302, 308) == WHITE && pixel (image, 293, 308) == BLACK);
      CHECK (pixel (image, 493, 300) == WHITE && pixel (image, 493, 293) == BLACK);

      /* broken lines have dashes and gaps */
      for (ls = 2; ls <= 5; ls++)
        {
          int column, dashes = 0, gaps = 0;

          for (column = 60; column < 440; column++)
            {
              const int level = pixel (image, column, 500 + 20 * ls) & 0xff;

              dashes += level > 200;
              gaps += level < 50;
            }
          CHECK (dashes >= 20 && gaps >= 20);
        }
      unload (image);
    }
}

/* Draws a line through many points that go up and down at random, with an alpha
 * of its color, and returns the processor time that it took in seconds */
static double
draw_long_line (const char *device, int npoints, int width, int style, double alpha)
{
  float *x = malloc (npoints * sizeof (*x)), *y = malloc (npoints * sizeof (*y));
  uint32_t random = 1;
  clock_t start;
  double seconds;
  int i;

  for (i = 0; i < npoints; i++)
    {
      random = random * 1103515245u + 12345u;
      x[i] = i / (float) npoints;
      y[i] = (random >> 16 & 0x7fff) / 32768.f;
    }

  open_device (device);
  cpgpage ();
  /* the line goes out of the viewport */
  cpgsvp (0.1003f, 0.9f, 0.1f, 0.8007f);
  cpgswin (0.f, 0.95f, 0.1f, 1.f);
  giza_set_colour_representation_alpha (1, 1., 1., 1., alpha);
  cpgslw (width);
  cpgsls (style);
  start = clock ();
  cpgline (npoints, x, y);
  seconds = (double) (clock () - start) / CLOCKS_PER_SEC;
  cpgclos ();

  free (x);
  free (y);
  return seconds;
}

/* A long line is drawn in parts, which has to be faster and to give the same
 * picture. An alpha that is not quite 1 keeps the line whole. */
static void
check_long_line (void)
{
  static const struct { int npoints, width, style; } lines[] = {
    { 20000, 1, 1 }, { 5000, 1, 1 }, { 3000, 20, 1 }, { 2500, 3, 2 }
  };
  size_t i;

  for (i = 0; i < sizeof (lines) / sizeof (lines[0]); i++)
    {
      const double parts = draw_long_line ("a.png/PNG", lines[i].npoints,
                                           lines[i].width, lines[i].style, 1.);
      const double whole = draw_long_line ("b.png/PNG", lines[i].npoints,
                                           lines[i].width, lines[i].style,
                                           1. - 3.e-5);
      const image_t a = load ("a.png"), b = load ("b.png");
      int x, y, different = 0, drawn = 0;

      for (y = 0; y < a.height; y++)
        for (x = 0; x < a.width; x++)
          {
            const int level = pixel (a, x, y) & 0xff;

            drawn += level > 0;
            different += abs (level - (int) (pixel (b, x, y) & 0xff)) > 2;
          }
      CHECK (drawn > 100000);
      CHECK (different == 0);
      unload (a);
      unload (b);

      /* the time is only long enough to measure for the first one */
      if (i == 0)
        {
          printf ("line of %d points: %.2f s, whole %.2f s\n", lines[i].npoints,
                  parts, whole);
          CHECK (parts < 0.5 * whole);
        }
    }
}

/* Dots on the edges and in the corners of a viewport, whose window is from 0 to
 * 1, and just outside it */
static void
draw_dots (void)
{
  static const float outside[] = { -0.001f, 1.001f };
  int i, j;

  for (i = 0; i <= 2; i++)
    for (j = 0; j <= 2; j++)
      if (i != 1 || j != 1)
        cpgpt1 (0.5 * i, 0.5 * j, -1);
  for (i = 0; i < 2; i++)
    {
      cpgpt1 (outside[i], 0.25, -1);
      cpgpt1 (0.25, outside[i], -1);
      cpgpt1 (outside[i], outside[i], -1);
      cpgpt1 (outside[i], outside[1 - i], -1);
    }
}

/* A dot is a whole pixel if the point is in the viewport, or on its edge, and
 * otherwise there is none */
static void
check_dots (void)
{
  static const float viewports[][4] = {
    { 0.f, 1.f, 0.f, 1.f },
    { 0.1f, 0.9f, 0.1f, 0.9f },
    { 1.f / 3.f, 2.f / 3.f, 1.f / 7.f, 6.f / 7.f },
    /* edges inside a pixel */
    { 100.3f / 850.f, 700.6f / 850.f, 90.4f / 680.f, 500.7f / 680.f },
    { 100.5f / 850.f, 700.5f / 850.f, 90.5f / 680.f, 500.5f / 680.f }
  };
  const int n = sizeof (viewports) / sizeof (viewports[0]);
  float x1, x2, y1, y2;
  image_t image;
  int v, i, j, reversed;

  for (v = -1; v < n; v++)
    for (reversed = 0; reversed < 2; reversed++)
      {
        const int before = failures;

        open_device ("dot.png/PNG");
        if (v < 0)
          cpgvstd ();
        else
          cpgsvp (viewports[v][0], viewports[v][1], viewports[v][2], viewports[v][3]);
        cpgswin (reversed, 1 - reversed, reversed, 1 - reversed);
        draw_dots ();
        cpgqvp (3, &x1, &x2, &y1, &y2);
        cpgclos ();
        image = load ("dot.png");
        CHECK (dots_in (image) == 8);
        for (i = 0; i <= 2; i++)
          for (j = 0; j <= 2; j++)
            CHECK (dots_near (image, x1 + 0.5 * i * (x2 - x1), y1 + 0.5 * j * (y2 - y1), 1)
                   == (i != 1 || j != 1));
        unload (image);
        if (failures != before)
          fprintf (stderr, "viewport %d, %s\n", v, reversed ? "reversed" : "not reversed");
      }

  /* in a panel */
  open_device ("dot.png/PNG");
  cpgsubp (2, 2);
  cpgpanl (2, 1);
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., 1., 0., 1.);
  draw_dots ();
  cpgclos ();
  image = load ("dot.png");
  CHECK (dots_in (image) == 8);
  CHECK (pixel (image, 425, 679) == WHITE && pixel (image, 849, 679) == WHITE);
  CHECK (pixel (image, 425, 340) == WHITE && pixel (image, 849, 340) == WHITE);
  unload (image);

  /* without clipping the limits are those of the page */
  open_device ("dot.png/PNG");
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (85., 765., 68., 612.);
  cpgsclp (0);
  cpgpt1 (0., 340., -1);
  cpgpt1 (850., 340., -1);
  cpgpt1 (425., 0., -1);
  cpgpt1 (425., 680., -1);
  cpgpt1 (0., 0., -1);
  cpgpt1 (850., 680., -1);
  cpgpt1 (80., 60., -1);
  cpgpt1 (-0.5, 100., -1);
  cpgpt1 (850.5, 100., -1);
  cpgpt1 (100., -0.5, -1);
  cpgpt1 (100., 680.5, -1);
  cpgclos ();
  image = load ("dot.png");
  CHECK (dots_in (image) == 7);
  CHECK (pixel (image, 0, 0) == WHITE && pixel (image, 849, 679) == WHITE);
  unload (image);

  /* a dot made with thicker lines is there or not by the same rule */
  open_device ("dot.png/PNG");
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 1., 0., 1.);
  cpgslw (21);
  cpgpt1 (1.001, 0.5, -1);
  cpgpt1 (0.5, -0.001, -1);
  cpgclos ();
  CHECK (is_blank ("dot.png", BLACK));
  open_device ("dot.png/PNG");
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 1., 0., 1.);
  cpgslw (21);
  cpgpt1 (1., 0.5, -1);
  cpgclos ();
  image = load ("dot.png");
  CHECK (white_in (image, 750, 780, 325, 355) > 30.);
  unload (image);
}

/* Marks and patterns whose size is that of a line or of the page */
static void
check_marks (void)
{
  image_t image;

  open_device ("m.png/PNG");
  /* a dot is the pixel that the point is in */
  cpgpt1 (50.5, 50.5, -1);
  cpgpt1 (60.1, 60.9, -1);
  /* or as wide as a thicker line */
  cpgslw (21);
  cpgpt1 (100.5, 100.5, -1);
  cpgslw (1);
  /* symbol 1 is a diamond 2 units of the character grid across, drawn as a
   * line. A unit is 680 / 1300 pixels. */
  cpgsch (20.);
  cpgpt1 (200.5, 100.5, 1);
  cpgsch (1.);
  cpgpt1 (300.5, 100.5, 1);
  cpgclos ();
  image = load ("m.png");
  CHECK (pixel (image, 50, 50) == WHITE);
  CHECK (near (white_in (image, 45, 55, 45, 55), 1., 0.01));
  CHECK (pixel (image, 60, 60) == WHITE);
  CHECK (near (white_in (image, 56, 65, 56, 65), 1., 0.01));
  CHECK (near (white_in (image, 90, 110, 100, 100), 9.5, 0.1));
  CHECK (near (white_in (image, 180, 220, 100, 100), 2. * 10.46 + 1., 0.2));
  CHECK (near (white_in (image, 290, 310, 100, 100), 2. * 0.523 + 1., 0.2));
  unload (image);

  /* hatching with 100 lines in the smaller side of the page */
  open_device ("m.png/PNG");
  cpgsfs (3);
  cpgshs (0., 1., 0.);
  cpgrect (100., 300., 0., 680.);
  cpgclos ();
  image = load ("m.png");
  CHECK (near (white_in (image, 200, 200, 0, 679), 100., 1.5));
  unload (image);
}

/* Make ALPHA_INDEX the current color */
static void
use_alpha (void)
{
  giza_set_colour_representation_alpha (ALPHA_INDEX, 0., 0., 1., 0.5);
  cpgsci (ALPHA_INDEX);
}

/* Whether a pixel of the red rectangle has been drawn over in that color, and
 * not replaced by it */
static int
is_blended (uint32_t value)
{
  const int red = (value >> 16) & 0xff, blue = value & 0xff;

  if (alpha_of (value) == 0xff && abs (red - 128) <= 2 && abs (blue - 128) <= 2)
    return 1;
  fprintf (stderr, "%08x is not a mixture of red and blue\n", (unsigned) value);
  return 0;
}

/* The number of pixels at least half cleared in part of a red rectangle, or
 * -1 if there is anything but red, or less of it */
static int
holes (image_t image, int x1, int x2, int y1, int y2)
{
  int x, y, n = 0;

  for (y = y1; y <= y2; y++)
    for (x = x1; x <= x2; x++)
      {
        const uint32_t value = pixel (image, x, y);

        if ((value & 0xffff) != 0 || (int) ((value >> 16) & 0xff) != alpha_of (value))
          return -1;
        n += alpha_of (value) < 128;
      }
  return n;
}

/* What is drawn in color 0 */
static void
check_holes (void)
{
  const float x[] = { 40., 180. }, y[] = { 420.5, 420.5 };
  const float outline_x[] = { 400., 480., 440. }, outline_y[] = { 220., 220., 280. };
  image_t image;

  open_device ("t.png/TPNG");
  fill (2, 20., 580., 20., 580.);

  fill (0, 30., 80., 30., 80.);         /* a rectangle, */
  cpgline (2, x, y);                    /* a line, */
  cpgcirc (440., 440., 40.);            /* a circle, */
  cpgpoly (3, outline_x, outline_y);    /* a polygon, */
  cpgsch (4.);
  cpgtext (200., 40., "Holes");         /* text, */
  cpgpt1 (60., 200., 17);               /* markers, */
  cpgpt1 (330., 200., 4);
  cpgpt1 (180., 200., 'A');
  cpgpt1 (240.5, 200.5, -1);
  cpgsch (1.);
  cpgsfs (3);                           /* and hatching */
  cpgshs (0., 2., 0.);
  cpgrect (40., 100., 260., 380.);
  cpgsfs (4);
  cpgrect (120., 180., 260., 380.);
  cpgclos ();

  image = load ("t.png");
  CHECK (pixel (image, 5, 5) == 0);
  CHECK (pixel (image, 25, 25) == RED);
  CHECK (holes (image, 25, 84, 25, 84) == 50 * 50);
  CHECK (alpha_of (pixel (image, 100, 420)) < 128);
  CHECK (pixel (image, 100, 430) == RED);
  CHECK (pixel (image, 440, 440) == 0);
  CHECK (pixel (image, 440, 240) == 0);
  CHECK (holes (image, 180, 560, 25, 130) > 300);
  CHECK (holes (image, 30, 90, 170, 230) > 30);
  CHECK (holes (image, 262, 398, 132, 268) > 10);
  CHECK (holes (image, 151, 220, 170, 230) > 30);
  CHECK (holes (image, 221, 260, 180, 220) >= 1);
  /* the lines of the pattern, and not what is between them */
  CHECK (holes (image, 40, 99, 260, 379) >= 60 * 6);
  CHECK (holes (image, 40, 99, 260, 379) <= 60 * 40);
  CHECK (holes (image, 120, 179, 260, 379) > holes (image, 40, 99, 260, 379));
  CHECK (holes (image, 20, 579, 20, 579) > 0);
  unload (image);

  /* text with a background */
  open_device ("t.png/TPNG");
  fill (2, 20., 580., 20., 580.);
  cpgsci (3);
  cpgsch (4.);
  cpgstbg (0);
  cpgtext (100., 100., "Hole");
  /* the color of the text is still in use */
  cpgrect (400., 500., 400., 500.);
  cpgclos ();
  image = load ("t.png");
  {
    int column, row, clear = 0, green = 0;

    for (row = 90; row < 150; row++)
      for (column = 100; column < 300; column++)
        {
          const uint32_t value = pixel (image, column, row);

          clear += value == 0;
          green += value == GREEN;
        }
    CHECK (clear > 500 && green > 100);
  }
  CHECK (pixel (image, 450, 450) == GREEN);
  CHECK (pixel (image, 550, 550) == RED);
  unload (image);

  /* erasing clears the page, for what is drawn next */
  open_device ("t.png/TPNG");
  fill (2, 20., 580., 20., 580.);
  cpgeras ();
  cpgrect (100., 200., 100., 200.);
  cpgclos ();
  image = load ("t.png");
  CHECK (pixel (image, 50, 50) == 0 && pixel (image, 300, 300) == 0);
  CHECK (pixel (image, 150, 150) == RED);
  unload (image);

  /* color 0 is the number, whatever its color is */
  open_device ("t.png/TPNG");
  cpgscr (0, 0., 1., 0.);
  cpgpage ();
  use_pixels ();
  fill (2, 20., 580., 20., 580.);
  fill (0, 100., 200., 100., 200.);
  cpgscr (0, 0., 0., 1.);
  cpgrect (300., 400., 100., 200.);
  cpgclos ();
  image = load ("t.png");
  CHECK (pixel (image, 5, 5) == 0);
  CHECK (pixel (image, 150, 150) == 0 && pixel (image, 350, 150) == 0);
  unload (image);
}

/* Images, which replace what is under them */
static void
check_images (void)
{
  /* color 17 looks the same as color 0 */
  const int numbers[] = { 0, 3, 17, 0 };
  const float values[] = { 0., 1., 1., 0. };
  const float tr[] = { 25., 50., 0., 425., 0., 50. };
  const double affine[] = { 50., 0., 0., 50., 300., 100. };
  const double data[] = { 0., 1., 1., 0. };
  float red, green, blue;
  int current;

  /* whether or not the current color is color 0 */
  for (current = 0; current <= 2; current += 2)
    {
      image_t image;

      open_device ("i.png/TPNG");
      fill (2, 20., 580., 20., 580.);
      cpgqcr (0, &red, &green, &blue);
      cpgscr (17, red, green, blue);
      cpgsci (current);

      cpgmove (40., 300.5);
      cpgpixl (numbers, 2, 2, 1, 2, 1, 2, 100., 200., 100., 200.);
      /* the pen stays where it was */
      cpgsci (2);
      cpgmove (590.5, 300.5);
      cpgpixl (numbers, 2, 2, 1, 2, 1, 2, 100., 200., 100., 200.);
      cpgdraw (640.5, 300.5);
      cpgsci (current);

      /* the lowest value in color 0 */
      cpgscir (0, 3);
      cpgscr (1, 0., 1., 0.);
      cpgscr (3, 0., 1., 0.);
      cpgimag (values, 2, 2, 1, 2, 1, 2, 0., 1., tr);

      /* an image with a transparent color of its own shows what is under it */
      giza_render_transparent (2, 2, data, 0, 1, 0, 1, 0., 1.,
                               GIZA_EXTEND_NONE, GIZA_FILTER_NEAREST, affine);
      cpgclos ();

      image = load ("i.png");
      CHECK (pixel (image, 125, 125) == 0);
      CHECK (pixel (image, 175, 125) == GREEN);
      CHECK (pixel (image, 125, 175) == BLACK || red + green + blue > 0.f);
      CHECK (alpha_of (pixel (image, 125, 175)) == 0xff);
      CHECK (pixel (image, 175, 175) == 0);
      /* to the edge of the image, and no further */
      CHECK (pixel (image, 100, 100) == 0 && pixel (image, 199, 199) == 0);
      CHECK (pixel (image, 99, 125) == RED && pixel (image, 200, 175) == RED);
      CHECK (pixel (image, 125, 99) == RED && pixel (image, 175, 200) == RED);
      CHECK (pixel (image, 300, 300) == RED);
      CHECK (alpha_of (pixel (image, 620, 300)) > 128);

      CHECK (pixel (image, 75, 475) == 0 && pixel (image, 125, 525) == 0);
      CHECK (pixel (image, 125, 475) == GREEN && pixel (image, 75, 525) == GREEN);
      CHECK (pixel (image, 49, 475) == RED && pixel (image, 150, 525) == RED);

      CHECK (alpha_of (pixel (image, 325, 125)) == 0xff);
      CHECK (pixel (image, 375, 125) == GREEN);
      CHECK (pixel (image, 299, 125) == RED);
      unload (image);
    }
}

/* A color with an alpha value is drawn over what is there, whatever was drawn
 * before it */
static void
check_blending (void)
{
  const int numbers[] = { 0, 3, 3, 0 };
  image_t image;
  int first, second;

  unlink ("b_2.png");
  first = open_device ("b.png/TPNG");
  fill (2, 20., 580., 20., 580.);

  fill (0, 500., 550., 500., 550.);
  use_alpha ();
  cpgrect (100., 120., 100., 120.);     /* after color 0, */
  cpgpixl (numbers, 2, 2, 1, 2, 1, 2, 500., 550., 400., 450.);
  cpgrect (200., 220., 100., 120.);     /* an image, */
  cpgstbg (0);
  cpgtext (500., 300., "text");
  cpgstbg (-1);
  cpgrect (300., 320., 100., 120.);     /* a text background, */
  cpgsci (0);
  cpgsave ();
  cpgsci (ALPHA_INDEX);
  cpgsave ();
  cpgsci (0);
  cpgunsa ();
  cpgrect (400., 420., 100., 120.);     /* restored settings, */

  /* and while another device is in use */
  second = open_device ("b2.png/TPNG");
  fill (2, 20., 580., 20., 580.);
  cpgsci (0);
  cpgslct (first);
  use_alpha ();
  cpgrect (100., 120., 200., 220.);
  cpgslct (second);
  cpgrect (100., 120., 200., 220.);
  use_alpha ();
  cpgrect (200., 220., 200., 220.);
  cpgsci (0);
  cpgslct (first);
  cpgsfs (1);
  cpgrect (200., 220., 200., 220.);

  /* the color goes on to the next page */
  cpgpage ();
  use_pixels ();
  cpgsci (2);
  cpgrect (20., 580., 20., 580.);
  use_alpha ();
  cpgrect (100., 120., 100., 120.);
  cpgsci (0);
  cpgpage ();
  use_pixels ();
  use_alpha ();
  cpgsave ();
  cpgsci (2);
  cpgrect (20., 580., 20., 580.);
  cpgunsa ();
  cpgrect (100., 120., 100., 120.);
  cpgclos ();
  cpgslct (second);
  cpgclos ();

  image = load ("b.png");
  CHECK (is_blended (pixel (image, 110, 110)));
  CHECK (is_blended (pixel (image, 210, 110)));
  CHECK (is_blended (pixel (image, 310, 110)));
  CHECK (is_blended (pixel (image, 410, 110)));
  CHECK (is_blended (pixel (image, 110, 210)));
  CHECK (is_blended (pixel (image, 210, 210)));
  CHECK (pixel (image, 525, 525) == 0);
  unload (image);
  image = load ("b2.png");
  CHECK (pixel (image, 110, 210) == 0);
  CHECK (is_blended (pixel (image, 210, 210)));
  unload (image);
  image = load ("b_2.png");
  CHECK (is_blended (pixel (image, 110, 110)));
  unload (image);
  image = load ("b_3.png");
  CHECK (is_blended (pixel (image, 110, 110)));
  unload (image);
}

/* On an opaque file color 0 is a color like any other */
static void
check_opaque (void)
{
  const int numbers[] = { 0, 3, 3, 0 };
  image_t image;

  open_device ("o.png/PNG");
  fill (2, 20., 580., 20., 580.);
  fill (0, 100., 200., 100., 200.);
  cpgsch (4.);
  cpgtext (200., 40., "Black");
  cpgpixl (numbers, 2, 2, 1, 2, 1, 2, 300., 400., 300., 400.);
  cpgclos ();

  image = load ("o.png");
  CHECK (is_opaque (image));
  CHECK (pixel (image, 150, 150) == BLACK);
  CHECK (pixel (image, 325, 325) == BLACK && pixel (image, 375, 325) == GREEN);
  unload (image);
}

/* Giza's own page, whose files are numbered from 0 */
static void
check_giza_style (void)
{
  image_t image;

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  CHECK (has_size (one_page ("g.png/PNG", "g.png"), 800, 600));
  CHECK (has_size (one_page ("g.png/TPNG", "g.png"), 800, 600));

  setenv ("PGPLOT_PNG_WIDTH", "400", 1);
  setenv ("PGPLOT_PNG_HEIGHT", "300", 1);
  CHECK (has_size (one_page ("g.png/PNG", "g.png"), 800, 600));
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");

  /* the background is painted when the page begins */
  open_device ("g.png/PNG");
  draw_mark ();
  cpgscr (0, 0., 0., 1.);
  cpgclos ();
  image = load ("g.png");
  CHECK (pixel (image, 5, 5) == BLACK && pixel (image, 15, 15) == WHITE);
  unload (image);

  /* black on white */
  CHECK (giza_open_device ("g.png/PNG", "giza") > 0);
  use_pixels ();
  draw_mark ();
  giza_change_page ();
  use_pixels ();
  draw_mark ();
  giza_close_device ();
  CHECK (exists ("g_0000.png") && exists ("g_0001.png"));
  image = load ("g_0001.png");
  CHECK (pixel (image, 5, 5) == WHITE && pixel (image, 15, 15) == BLACK);
  unload (image);

  check_other_device ("two_0000.png", "two_0001.png");
  check_holes ();
  check_images ();
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
}

int
main (void)
{
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  unsetenv ("PGPLOT_RGB");
  unsetenv ("PGPLOT_DIR");

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  check_size ();
  check_paper ();
  check_names ();
  check_written ();
  check_failure ();
  check_colors ();
  check_background ();
  check_environment ();
  check_other_device ("two.png", "two_2.png");
  check_lines ();
  check_long_line ();
  check_dots ();
  check_marks ();
  check_holes ();
  check_images ();
  check_blending ();
  check_opaque ();
  check_giza_style ();
  return failures != 0;
}
