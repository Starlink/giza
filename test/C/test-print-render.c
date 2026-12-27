/* giza - a scientific plotting library built on cairo
 *
 * The colors that are seen on a PostScript page, as rendered by Ghostscript:
 * on /PS and /VPS everything that is drawn is gray. The test is skipped if
 * there is no gs command.
 */
#include "check.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <stdint.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-print-render.dir"

/* What automake takes as a skipped test */
#define SKIPPED 77

/* The size of the view surface of /PS, which is turned on the paper, and its
 * offset from the lower left corner of the paper, in inches */
#define PAGE_HEIGHT 7.8
#define HOFFSET 0.35
#define VOFFSET 0.25
#define PIXELS_PER_INCH 72.

/* The things drawn by draw_page, which are one inch in size: the place of
 * each from the left, one inch above the bottom of the page */
enum
{
  BOX_IN_PEN_20 = 1,
  CPGPIXL_OF_PEN_20,
  CPGIMAG_RED_TABLE,
  BOX_IN_GREEN,
  BOX_IN_BLUE,
  BOX_IN_MIXTURE,
  BOX_IN_PEN_1,
  CPGPIXL_OF_WHITE
};

typedef struct
{
  int red, green, blue;
} rgb_t;

/* More pixels than in any of the images drawn by draw_page, and fewer than in
 * one of the whole page, which is 562 by 756 points */
#define LARGE_IMAGE 10000L

/* The page of a PostScript file, or an image of no size if there is none */
static cairo_surface_t *
rendered (const char *file)
{
  char command[256];
  cairo_surface_t *image;

  remove ("page.png");
  snprintf (command, sizeof (command),
            "gs -q -dSAFER -dBATCH -dNOPAUSE -sDEVICE=png16m -r%g"
            " -sOutputFile=page.png %s", PIXELS_PER_INCH, file);
  CHECK (system (command) == 0);
  image = cairo_image_surface_create_from_png ("page.png");
  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  return image;
}

/* The pixel at a place in inches from the lower left corner of the paper */
static rgb_t
pixel (cairo_surface_t *image, double x, double y)
{
  const int column = (int) (PIXELS_PER_INCH * x);
  const int row = cairo_image_surface_get_height (image) - 1
    - (int) (PIXELS_PER_INCH * y);
  rgb_t colour = { -1, -1, -1 };
  uint32_t value;

  if (column < 0 || column >= cairo_image_surface_get_width (image) || row < 0)
    return colour;
  memcpy (&value, cairo_image_surface_get_data (image)
          + row * cairo_image_surface_get_stride (image) + 4 * column,
          sizeof (value));
  colour.red = (int) (value >> 16 & 0xff);
  colour.green = (int) (value >> 8 & 0xff);
  colour.blue = (int) (value & 0xff);
  return colour;
}

/* The middle of one of the things drawn by draw_page on /PS */
static rgb_t
seen (cairo_surface_t *image, int thing)
{
  return pixel (image, HOFFSET + PAGE_HEIGHT - 1.5, VOFFSET + thing + 0.5);
}

/* Whether a color is the one given, to within one level */
static int
is_rgb (rgb_t colour, int red, int green, int blue)
{
  if (abs (colour.red - red) <= 1 && abs (colour.green - green) <= 1
      && abs (colour.blue - blue) <= 1)
    return 1;
  fprintf (stderr, "%d %d %d is not %d %d %d\n", colour.red, colour.green,
           colour.blue, red, green, blue);
  return 0;
}

/* Whether a color is a gray, to within one level. Where a gray lies half way
 * between two levels Ghostscript can round its components differently. */
static int
has_no_hue (rgb_t colour)
{
  return abs (colour.red - colour.green) <= 1
    && abs (colour.green - colour.blue) <= 1
    && abs (colour.blue - colour.red) <= 1;
}

static int
is_gray (rgb_t colour, int level)
{
  return is_rgb (colour, level, level, level) && has_no_hue (colour);
}

/* The number of pixels on the page that are not a gray, and in *middle the
 * number of grays other than black and white */
static int
coloured_pixels (cairo_surface_t *image, int *middle)
{
  const int width = cairo_image_surface_get_width (image);
  const int height = cairo_image_surface_get_height (image);
  int coloured = 0;
  int x, y;

  *middle = 0;
  for (y = 0; y < height; y++)
    for (x = 0; x < width; x++)
      {
        const rgb_t p = pixel (image, (x + 0.5) / PIXELS_PER_INCH,
                               (y + 0.5) / PIXELS_PER_INCH);

        if (!has_no_hue (p))
          coloured++;
        else if (p.red > 1 && p.red < 254)
          (*middle)++;
      }
  return coloured;
}

/* The number of pixels in the largest image in a PostScript file, or 0 if
 * there is none */
static long
largest_image (const char *text)
{
  long largest = 0;

  while (text && (text = strstr (text, "/Width ")) != NULL)
    {
      const char *height = strstr (text, "/Height ");
      const long pixels = height
        ? strtol (text + 7, NULL, 10) * strtol (height + 8, NULL, 10) : 0;

      if (pixels > largest)
        largest = pixels;
      text += 7;
    }
  return largest;
}

/* Whether what was drawn is in the file as it was drawn, with images of its
 * own and at least the given number of operators that set a gray, or if gray
 * is 0 a color. Cairo turns a page into one image if part of it is
 * transparent. */
static int
is_drawn (const char *file, int gray, int operators)
{
  char *text = slurp (file);
  const long pixels = largest_image (text);
  const int n = count (text, gray ? " g\n" : " rg\n");

  free (text);
  if (pixels > 0 && pixels < LARGE_IMAGE && n >= operators)
    return 1;
  fprintf (stderr, "%s: largest image %ld pixels, %d operators\n", file,
           pixels, n);
  return 0;
}

static void
open_page (const char *device)
{
  if (cpgopen (device) <= 0)
    {
      fprintf (stderr, "cannot open %s\n", device);
      exit (1);
    }
  cpgsvp (0.f, 1.f, 0.f, 1.f);
  cpgswin (0.f, 10.5f, 0.f, 7.8f);
}

static void
box (int place, int ci)
{
  cpgsci (ci);
  cpgrect (place, place + 1.f, 1.f, 2.f);
}

static void
image_of_pen (int place, int ci)
{
  const int pixels[4] = { ci, ci, ci, ci };

  cpgpixl (pixels, 2, 2, 1, 2, 1, 2, place, place + 1.f, 1.f, 2.f);
}

/* Everything that has a color: shapes, lines, text, markers, hatching and
 * images. World coordinates are inches on /PS, and are the same numbers from
 * corner to corner on /VPS. */
static void
draw_page (const char *device)
{
  static const float position[2] = { 0.f, 1.f };
  static const float one[2] = { 1.f, 1.f }, none[2] = { 0.f, 0.f };
  static const float rising[2] = { 0.f, 1.f }, falling[2] = { 1.f, 0.f };
  static const float data[4] = { 0.f, 1.f, 1.f, 0.f };
  float tr[6] = { CPGIMAG_RED_TABLE - 0.25f, 0.5f, 0.f, 0.75f, 0.f, 0.5f };

  open_page (device);
  cpgscr (20, 1.f, 0.f, 0.f);
  cpgscr (21, 0.f, 1.f, 0.f);
  cpgscr (22, 0.f, 0.f, 1.f);
  cpgscr (23, 0.2f, 0.4f, 0.8f);
  cpgscr (24, 1.f, 1.f, 1.f);
  box (BOX_IN_PEN_20, 20);
  box (BOX_IN_GREEN, 21);
  box (BOX_IN_BLUE, 22);
  box (BOX_IN_MIXTURE, 23);
  box (BOX_IN_PEN_1, 1);
  image_of_pen (CPGPIXL_OF_PEN_20, 20);
  image_of_pen (CPGPIXL_OF_WHITE, 24);
  cpgscir (30, 60);
  cpgctab (position, one, none, none, 2, 1.f, 0.5f);
  cpgimag (data, 2, 2, 1, 2, 1, 2, 0.f, 1.f, tr);

  cpgsci (20);
  cpgsch (3.f);
  cpgslw (10);
  cpgmove (1.f, 4.f);
  cpgdraw (3.f, 5.f);
  cpgptxt (1.f, 6.f, 0.f, 0.f, "Label \\gb\\u2\\d");
  cpgpt1 (4.f, 4.f, 17);
  cpgsfs (4);
  cpgrect (4.5f, 6.f, 3.f, 5.f);
  cpgsfs (1);
  cpgctab (position, rising, falling, one, 2, 1.f, 0.5f);
  tr[0] = 8.f;
  tr[3] = 5.f;
  cpgimag (data, 2, 2, 1, 2, 1, 2, 0.f, 1.f, tr);
  cpgwedg ("RI", -6.f, 2.f, 0.f, 1.f, "wedge");
  cpgclos ();
}

/* What only Giza's own calls can draw: a box and an image that are partly
 * transparent, the box over the corner of another */
static void
draw_transparent_page (const char *device)
{
  static const float position[2] = { 0.f, 1.f };
  static const float one[2] = { 1.f, 1.f };
  static const float rising[2] = { 0.f, 1.f }, falling[2] = { 1.f, 0.f };
  static const float data[4] = { 0.f, 1.f, 1.f, 0.f };
  static const float alpha[4] = { 1.f, 0.5f, 0.f, 0.25f };
  const float affine[6] = { 1.f, 0.f, 0.f, 1.f, 7.f, 3.f };

  open_page (device);
  giza_set_colour_representation_alpha (20, 1., 0., 1., 0.5);
  cpgscr (21, 0.f, 1.f, 0.f);
  cpgsci (21);
  cpgrect (BOX_IN_PEN_20 + 0.8f, BOX_IN_PEN_20 + 2.f, 1.8f, 3.f);
  box (BOX_IN_PEN_20, 20);
  cpgscir (30, 60);
  cpgctab (position, rising, falling, one, 2, 1.f, 0.5f);
  giza_render_alpha_float (2, 2, data, alpha, 0, 1, 0, 1, 0.f, 1.f, 0, 0, affine);
  cpgclos ();
}

static void
check_gray_page (void)
{
  cairo_surface_t *image;
  int middle;

  draw_page ("m.ps/PS");
  CHECK (is_drawn ("m.ps", 1, 10));
  image = rendered ("m.ps");
  CHECK (is_gray (seen (image, BOX_IN_PEN_20), 77));
  CHECK (is_gray (seen (image, CPGPIXL_OF_PEN_20), 77));
  CHECK (is_gray (seen (image, CPGIMAG_RED_TABLE), 77));
  CHECK (is_gray (seen (image, BOX_IN_GREEN), 150));
  CHECK (is_gray (seen (image, BOX_IN_BLUE), 28));
  CHECK (is_gray (seen (image, BOX_IN_MIXTURE), 98));
  CHECK (is_gray (seen (image, BOX_IN_PEN_1), 0));
  CHECK (is_gray (seen (image, CPGPIXL_OF_WHITE), 255));
  CHECK (coloured_pixels (image, &middle) == 0);
  CHECK (middle > 10000);
  cairo_surface_destroy (image);

  draw_page ("v.ps/VPS");
  CHECK (is_drawn ("v.ps", 1, 10));
  image = rendered ("v.ps");
  CHECK (coloured_pixels (image, &middle) == 0);
  CHECK (middle > 10000);
  cairo_surface_destroy (image);

  /* half of the gray of magenta and half of the white paper */
  draw_transparent_page ("t.ps/PS");
  image = rendered ("t.ps");
  CHECK (is_gray (seen (image, BOX_IN_PEN_20), 180));
  CHECK (coloured_pixels (image, &middle) == 0);
  CHECK (middle > 10000);
  cairo_surface_destroy (image);
}

/* The same page in color */
static void
check_colour_page (const char *file)
{
  cairo_surface_t *image = rendered (file);
  int middle;

  CHECK (is_drawn (file, 0, 5));
  CHECK (is_rgb (seen (image, BOX_IN_PEN_20), 255, 0, 0));
  CHECK (is_rgb (seen (image, CPGPIXL_OF_PEN_20), 255, 0, 0));
  CHECK (is_rgb (seen (image, CPGIMAG_RED_TABLE), 255, 0, 0));
  CHECK (is_rgb (seen (image, BOX_IN_GREEN), 0, 255, 0));
  CHECK (is_rgb (seen (image, BOX_IN_BLUE), 0, 0, 255));
  CHECK (is_rgb (seen (image, BOX_IN_MIXTURE), 51, 102, 204));
  CHECK (is_rgb (seen (image, BOX_IN_PEN_1), 0, 0, 0));
  CHECK (is_rgb (seen (image, CPGPIXL_OF_WHITE), 255, 255, 255));
  CHECK (coloured_pixels (image, &middle) > 10000);
  cairo_surface_destroy (image);
}

int
main (void)
{
  if (system ("gs --version > /dev/null 2>&1") != 0)
    {
      fprintf (stderr, "there is no gs command\n");
      return SKIPPED;
    }

  unsetenv ("GIZA_PALETTE");
  unsetenv ("PGPLOT_PS_COLOR");
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  unsetenv ("PGPLOT_PS_WIDTH");
  unsetenv ("PGPLOT_PS_HEIGHT");
  unsetenv ("PGPLOT_PS_HOFFSET");
  unsetenv ("PGPLOT_PS_VOFFSET");
  unsetenv ("PGPLOT_PS_BBOX");

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  check_gray_page ();
  draw_page ("c.ps/CPS");
  check_colour_page ("c.ps");
  setenv ("PGPLOT_PS_COLOR", "1", 1);
  draw_page ("e.ps/PS");
  check_colour_page ("e.ps");
  return failures != 0;
}
