/* giza - a scientific plotting library built on cairo
 *
 * Images, wedges and filled contours whose two levels are equal, so that there
 * is no color for a value. As in PGPLOT they are not drawn.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-equal-levels.dir"
#define FILE_NAME "p.svg"

/* The size of the array, each way */
#define NPIXELS 4

/* The value of all its elements but one */
#define LEVEL 3.f

typedef void (*plot_t) (float first, float second);

static float data[NPIXELS * NPIXELS];
static const float tr[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };

static void
draw_gray (float foreground, float background)
{
  cpggray (data, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, foreground, background, tr);
}

static void
draw_colours (float first, float second)
{
  cpgimag (data, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, first, second, tr);
}

static void
draw_doubles (float first, float second)
{
  const double affine[6] = { 1., 0., 0., 1., 0.5, 0.5 };
  double values[NPIXELS * NPIXELS];
  int i;

  for (i = 0; i < NPIXELS * NPIXELS; i++)
    values[i] = data[i];
  giza_render (NPIXELS, NPIXELS, values, 0, NPIXELS - 1, 0, NPIXELS - 1, first, second,
               GIZA_EXTEND_NONE, GIZA_FILTER_NEAREST, affine);
}

static void
draw_gray_wedge (float foreground, float background)
{
  cpgwedg ("RG", 1.f, 3.f, foreground, background, " ");
}

static void
draw_colour_wedge (float foreground, float background)
{
  cpgwedg ("BI", 1.f, 3.f, foreground, background, " ");
}

static void
draw_filled_contour (float low, float high)
{
  cpgconf (data, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, low, high, tr);
}

/* Draws a plot with these levels, and returns how often a word is in the file.
 * There has to be this number of warnings. */
static int
words_in_plot (plot_t draw, float first, float second, const char *word, int warnings)
{
  char *text;
  int n;

  CHECK (cpgopen (FILE_NAME "/SVG") > 0);
  cpgsvp (0.2f, 0.8f, 0.2f, 0.8f);
  cpgswin (0.5f, NPIXELS + 0.5f, 0.5f, NPIXELS + 0.5f);
  cpgeras ();
  catch_messages ();
  draw (first, second);
  text = caught_messages ();
  CHECK (count (text, "foreground level = background level") == warnings);
  free (text);
  cpgclos ();

  text = slurp (FILE_NAME);
  CHECK (text != NULL);
  n = count (text, word);
  free (text);
  return n;
}

int
main (void)
{
  const plot_t images[] = {
    draw_gray, draw_colours, draw_doubles, draw_gray_wedge, draw_colour_wedge
  };
  const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };
  size_t i, j;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  for (i = 0; i < NPIXELS * NPIXELS; i++)
    data[i] = LEVEL;
  data[0] = LEVEL + 1.f;

  for (j = 0; j < sizeof (styles) / sizeof (styles[0]); j++)
    {
      int blank;

      CHECK (giza_set_page_style (styles[j]) == 0);
      for (i = 0; i < sizeof (images) / sizeof (images[0]); i++)
        {
          CHECK (words_in_plot (images[i], LEVEL, LEVEL + 1.f, "<image", 0) > 0);
          CHECK (words_in_plot (images[i], LEVEL + 1.f, LEVEL, "<image", 0) > 0);
          CHECK (words_in_plot (images[i], LEVEL, LEVEL, "<image", 1) == 0);
          CHECK (words_in_plot (images[i], 0.f, 0.f, "<image", 1) == 0);
        }

      /* PGCONF needs a lower and a higher level, and gives no warning */
      blank = words_in_plot (draw_filled_contour, LEVEL + 2.f, LEVEL + 3.f, "<path", 0);
      CHECK (words_in_plot (draw_filled_contour, LEVEL, LEVEL + 1.f, "<path", 0) > blank);
      CHECK (words_in_plot (draw_filled_contour, LEVEL, LEVEL, "<path", 0) == blank);
      CHECK (words_in_plot (draw_filled_contour, LEVEL + 0.7f, LEVEL + 0.3f, "<path", 0)
             == blank);
    }
  return failures > 0;
}
