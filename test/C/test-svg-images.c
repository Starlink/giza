/* giza - a scientific plotting library built on cairo
 *
 * The images in SVG files. PGPLOT's are made of cells that have one color each, and viewers
 * would let their colors run into each other if the file did not say so.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-svg-images.dir"

/* How an image starts, and one whose pixels stay areas in one color */
#define IMAGE "<image "
#define HINT "image-rendering=\"optimizeSpeed\" style=\"image-rendering:pixelated\" "

/* A new file, and one that the same page is added to */
#define NEW "a.svg/SVG"
#define ADDED "a.svg/SVG/APPEND"

/* More marks than a part of a page has */
#define MANY_MARKS 2500

static const float same_place[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };
static const float cells[4] = { 0.f, 0.3f, 0.6f, 1.f };
static const int color_indices[4] = { 2, 3, 4, 5 };

static void
start_page (const char *device)
{
  CHECK (cpgopen (device) > 0);
  cpgsvp (0.2f, 0.8f, 0.2f, 0.8f);
  cpgswin (0.5f, 2.5f, 0.5f, 2.5f);
}

/* Checks how many images there are in a file and how many are made of areas, which each
 * says once */
static void
check_file (const char *name, int all, int of_areas)
{
  char *svg = slurp (name);

  CHECK (svg != NULL);
  CHECK (count (svg, IMAGE) == all);
  CHECK (count (svg, IMAGE HINT) == of_areas);
  CHECK (count (svg, HINT) == of_areas);
  free (svg);
}

/* The same for the file of a page that is complete */
static void
check_images (int all, int of_areas)
{
  cpgclos ();
  check_file ("a.svg", all, of_areas);
}

static void
draw_cells (void)
{
  cpgimag (cells, 2, 2, 1, 2, 1, 2, 0.f, 1.f, same_place);
}

/* All that PGPLOT draws as an image */
static void
draw_images (void)
{
  draw_cells ();
  cpggray (cells, 2, 2, 1, 2, 1, 2, 1.f, 0.f, same_place);
  cpgpixl (color_indices, 2, 2, 1, 2, 1, 2, 1.f, 2.f, 1.f, 2.f);
  cpgwedg ("RI", 1.f, 3.f, 0.f, 1.f, "");
}

/* An image with a choice of what is beyond its sides and of how its pixels are blended */
static void
render (int extend, int filter)
{
  static const double values[4] = { 0., 0.3, 0.6, 1. };
  static const double affine[6] = { 1., 0., 0., 1., 0., 0. };

  giza_render (2, 2, values, 0, 1, 0, 1, 0., 1., extend, filter, affine);
}

/* What decides is whether the pixels of an image are blended, and not what is beyond its
 * sides. If those of one on a page are not, no image of the page is smooth. */
static void
check_filters (void)
{
  static const int sharp[2] = { GIZA_FILTER_NEAREST, GIZA_FILTER_FAST };
  static const int smooth[4] = { GIZA_FILTER_DEFAULT, GIZA_FILTER_GOOD, GIZA_FILTER_BEST,
                                 GIZA_FILTER_BILINEAR };
  int i;

  for (i = 0; i < 2; i++)
    {
      start_page (NEW);
      render (GIZA_EXTEND_NONE, sharp[i]);
      check_images (1, 1);
      start_page (NEW);
      render (GIZA_EXTEND_PAD, sharp[i]);
      check_images (1, 1);
    }
  for (i = 0; i < 4; i++)
    {
      start_page (NEW);
      render (GIZA_EXTEND_NONE, smooth[i]);
      check_images (1, 0);
    }
  start_page (NEW);
  render (GIZA_EXTEND_NONE, GIZA_FILTER_BILINEAR);
  cpgupdt ();
  render (GIZA_EXTEND_REPEAT, GIZA_FILTER_DEFAULT);
  check_images (2, 0);

  start_page (NEW);
  draw_cells ();
  cpgupdt ();
  render (GIZA_EXTEND_NONE, GIZA_FILTER_BILINEAR);
  check_images (2, 2);
  start_page (NEW);
  render (GIZA_EXTEND_NONE, GIZA_FILTER_BILINEAR);
  cpgupdt ();
  draw_cells ();
  check_images (2, 2);
}

/* Each page of Giza's own style is a file, whose images are not those of the others */
static void
check_own_pages (void)
{
  start_page (NEW);
  draw_cells ();
  cpgpage ();
  render (GIZA_EXTEND_NONE, GIZA_FILTER_BILINEAR);
  cpgpage ();
  draw_cells ();
  cpgpixl (color_indices, 2, 2, 1, 2, 1, 2, 1.f, 2.f, 1.f, 2.f);
  cpgclos ();
  check_file ("a_0000.svg", 1, 1);
  check_file ("a_0001.svg", 1, 0);
  check_file ("a_0002.svg", 2, 2);
}

int
main (void)
{
  int i;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);

  start_page (NEW);
  draw_images ();
  check_images (4, 4);

  /* the images that are in the file are written again with those that are added */
  for (i = 1; i <= 2; i++)
    {
      start_page (ADDED);
      cpgsvp (0.1f * (float) i, 0.1f * (float) i + 0.05f, 0.05f, 0.1f);
      draw_cells ();
      check_images (4 + i, 4 + i);
    }

  /* a page that is painted in parts */
  start_page (NEW);
  for (i = 0; i < MANY_MARKS; i++)
    cpgpt1 (0.5f + 2.f * (float) i / MANY_MARKS, 1.f + (float) (i % 7) / 7.f, 4);
  draw_images ();
  check_images (4, 4);

  /* a file does not depend on what the last one had */
  check_filters ();
  start_page (NEW);
  draw_images ();
  check_images (4, 4);

  /* the bar is a smooth image in Giza's own style */
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  start_page (NEW);
  draw_images ();
  check_images (4, 4);
  check_filters ();
  check_own_pages ();
  return failures;
}
