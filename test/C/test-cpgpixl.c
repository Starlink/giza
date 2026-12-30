/* giza - a scientific plotting library built on cairo
 *
 * The place of an image of PGPIXL and the side that its first element is on, by the pixels
 * of a PNG file.
 */
#include "check.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-cpgpixl.dir"

/* The color index of each element of an array of 3 by 2 */
static const int elements[] = { 2, 3, 4, 5, 6, 7 };

/* The red, green and blue of each index */
static const float colors[][3] = {
  { 1., 0., 0. }, { 0., 1., 0. }, { 0., 0., 1. }, { 0., 1., 1. }, { 1., 0., 1. }, { 1., 1., 0. }
};

/* Draw a part of the array into a window of 3 by 2, and return the picture, and the messages
 * for the caller to free */
static cairo_surface_t *
draw (const float *window, const int *range, const float *place, char **messages)
{
  int i;

  CHECK (cpgopen ("a.png/PNG") > 0);
  for (i = 0; i < 6; i++)
    cpgscr (2 + i, colors[i][0], colors[i][1], colors[i][2]);
  cpgsvp (0., 1., 0., 1.);
  cpgswin (window[0], window[1], window[2], window[3]);
  catch_messages ();
  cpgpixl (elements, 3, 2, range[0], range[1], range[2], range[3], place[0], place[1],
           place[2], place[3]);
  *messages = caught_messages ();
  /* a page with nothing on it can be left out */
  cpgpt1 (window[0], window[2], 1);
  cpgclos ();
  return cairo_image_surface_create_from_png ("a.png");
}

/* The element of the array whose color is in the middle of a part of the picture, which is
 * divided into 3 by 2 parts from the lower left corner. It is -1 if there is none. */
static int
find_element (cairo_surface_t *picture, int column, int row)
{
  const int x = cairo_image_surface_get_width (picture) * (2 * column + 1) / 6;
  const int y = cairo_image_surface_get_height (picture) * (3 - 2 * row) / 4;
  const unsigned char *pixel = cairo_image_surface_get_data (picture)
    + y * cairo_image_surface_get_stride (picture) + 4 * x;
  int i;

  for (i = 0; i < 6; i++)
    if (pixel[2] == 255.f * colors[i][0] && pixel[1] == 255.f * colors[i][1]
        && pixel[0] == 255.f * colors[i][2])
      return i;
  return -1;
}

/* The first element is on the left at the bottom, also if an axis is reversed or if the
 * corners are given in another order */
static void
check_order (void)
{
  static const float windows[][4] = {
    { 0., 3., 0., 2. }, { 3., 0., 0., 2. }, { 0., 3., 2., 0. }, { 3., 0., 2., 0. }
  };
  static const int whole[] = { 1, 3, 1, 2 };
  int i, k, column, row;

  for (i = 0; i < 4; i++)
    for (k = 0; k < 4; k++)
      {
        char *messages;
        cairo_surface_t *picture = draw (windows[i], whole, windows[k], &messages);

        CHECK (count (messages, "\n") == 0);
        for (row = 0; row < 2; row++)
          for (column = 0; column < 3; column++)
            CHECK (find_element (picture, column, row) == 3 * row + column);
        free (messages);
        cairo_surface_destroy (picture);
      }
}

/* There is no image, but a message, if a range is reversed or is not in the array */
static void
check_ranges (void)
{
  static const float all[] = { 0., 3., 0., 2. };
  static const int ranges[][4] = {
    { 3, 1, 1, 2 }, { 1, 3, 2, 1 }, { 0, 3, 1, 2 }, { 1, 4, 1, 2 }, { 1, 3, 0, 2 },
    { 1, 3, 1, 3 }
  };
  int i, column, row;

  for (i = 0; i < (int) (sizeof (ranges) / sizeof (ranges[0])); i++)
    {
      char *messages;
      cairo_surface_t *picture = draw (all, ranges[i], all, &messages);

      CHECK (count (messages, "\n") == 1);
      for (row = 0; row < 2; row++)
        for (column = 0; column < 3; column++)
          CHECK (find_element (picture, column, row) == -1);
      free (messages);
      cairo_surface_destroy (picture);
    }
}

int
main (void)
{
  static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };
  int style;

  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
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
      CHECK (giza_set_page_style (styles[style]) == 0);
      check_order ();
      check_ranges ();
    }
  return failures != 0;
}
