/* giza - a scientific plotting library built on cairo
 *
 * PGWEDG on PGPLOT's pages. pgwedg.f draws 100 samples with PGIMAG or PGGRAY, so each of
 * them is an area in one color, and the bar has the colors of an image with the same
 * levels. The pixels of a PNG file are compared with this.
 */
#include "check.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <stdint.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-cpgwedg.dir"

#define NSAMPLES 100

/* The levels of the bar, and the color indices of an image */
#define LEAST 2.f
#define MOST 5.f
#define FIRST_INDEX 20
#define LAST_INDEX 219

/* The page, and the bar on it, which is two fifths of the width of the wedge, in pixels */
#define WIDTH 850
#define HEIGHT 1000
#define BAR_START 0.1f
#define BAR_END 0.9f

/* Whether a bar is beside or below the viewport, and whether it is gray */
typedef struct
{
  const char *side;
  int is_beside, is_gray;
} bar_t;

static const bar_t bars[] = {
  { "RI", 1, 0 }, { "LI", 1, 0 }, { "TI", 0, 0 }, { "BI", 0, 0 },
  { "RG", 1, 1 }, { "BG", 0, 1 }
};

static float
value_of (int sample)
{
  return LEAST + (MOST - LEAST) * (float) sample / (NSAMPLES - 1);
}

/* Draws a bar beside a viewport and, along the same axis of the viewport, an image of the same
 * values, whose cells are then where the samples of the bar are */
static void
draw (const bar_t *bar, float foreground, float background)
{
  const float transform[6] = {
    0.f, bar->is_beside ? 0.f : 1.f, bar->is_beside ? 1.f : 0.f,
    0.f, bar->is_beside ? 1.f : 0.f, bar->is_beside ? 0.f : 1.f
  };
  float values[NSAMPLES];
  int i;

  remove ("wedge.png");
  if (cpgopen ("wedge.png/PNG") <= 0)
    {
      fprintf (stderr, "cannot open the file\n");
      exit (1);
    }
  cpgscir (FIRST_INDEX, LAST_INDEX);
  for (i = FIRST_INDEX; i <= LAST_INDEX; i++)
    cpgscr (i, (float) i / 255.f, 1.f - (float) i / 255.f, (float) (i % 7) / 7.f);
  for (i = 0; i < NSAMPLES; i++)
    values[i] = value_of (i);
  cpgsvp (0.3f, 0.7f, BAR_START, BAR_END);
  if (!bar->is_beside)
    cpgsvp (BAR_START, BAR_END, 0.3f, 0.7f);
  if (bar->is_beside)
    cpgswin (0.5f, 1.5f, 1.f, NSAMPLES);
  else
    cpgswin (1.f, NSAMPLES, 0.5f, 1.5f);
  if (bar->is_gray)
    cpggray (values, NSAMPLES, 1, 1, NSAMPLES, 1, 1, foreground, background, transform);
  else
    cpgimag (values, NSAMPLES, 1, 1, NSAMPLES, 1, 1, foreground, background, transform);
  cpgwedg (bar->side, 1.f, 4.f, foreground, background, " ");
  cpgclos ();
}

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

/* The colors along the image, or along the middle of the bar that starts one character from
 * it and is 1.6 of them wide */
static uint32_t
pixel_along (cairo_surface_t *page, const bar_t *bar, double along, int is_bar)
{
  const double place = BAR_START + (BAR_END - BAR_START) * along;
  const double height = cairo_image_surface_get_height (page);
  const double width = cairo_image_surface_get_width (page);
  const double character = fmin (width, height) / 40.;
  const double across = character / (bar->is_beside ? width : height) * 1.8;
  double where = 0.5;

  if (is_bar)
    where = strchr ("RT", bar->side[0]) ? 0.7 + across : 0.3 - across;
  return bar->is_beside ? pixel (page, where, place) : pixel (page, place, where);
}

/* The bar has the colors of the image in the same places, and none between them */
static void
check_bar (const bar_t *bar, float foreground, float background)
{
  cairo_surface_t *page;
  uint32_t last = 0xffffffff;
  int i, different = 0, ncolours = 0;

  draw (bar, foreground, background);
  page = cairo_image_surface_create_from_png ("wedge.png");
  CHECK (cairo_surface_status (page) == CAIRO_STATUS_SUCCESS);
  if (cairo_surface_status (page) != CAIRO_STATUS_SUCCESS)
    return;

  for (i = 1; i < 2000; i++)
    {
      const uint32_t colour = pixel_along (page, bar, i / 2000., 1);

      /* the frame is on the first and last pixels */
      if (i < 6 || i > 1994)
        continue;
      different += colour != pixel_along (page, bar, i / 2000., 0);
      ncolours += colour != last;
      last = colour;
    }
  if (different > 0 || ncolours != NSAMPLES)
    {
      fprintf (stderr, "%s from %g to %g: %d colors, and %d pixels that are not those of an "
               "image\n", bar->side, background, foreground, ncolours, different);
      failures++;
    }
  cairo_surface_destroy (page);
}

int
main (void)
{
  char size[20];
  size_t i;

  snprintf (size, sizeof (size), "%d", WIDTH);
  setenv ("PGPLOT_PNG_WIDTH", size, 1);
  snprintf (size, sizeof (size), "%d", HEIGHT);
  setenv ("PGPLOT_PNG_HEIGHT", size, 1);
  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  for (i = 0; i < sizeof (bars) / sizeof (bars[0]); i++)
    {
      check_bar (&bars[i], MOST, LEAST);
      check_bar (&bars[i], LEAST, MOST);
    }
  return failures != 0;
}
