/* giza - a scientific plotting library built on cairo
 *
 * PGBIN draws one line along the tops of the bins, with a vertical step between
 * neighbors. There is nothing between the line and zero, and none at its ends.
 *
 * A page with bins is compared with a page on which cpgline has drawn the line, whose
 * points are written out here. The two files are the same only if the color, the width
 * and the place of each dash are too.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>

#define FILE_NAME "test-cpgbin.png"
#define MAX_BINS 5

typedef struct
{
  int center, n;
  float x[MAX_BINS], data[MAX_BINS];
  float edges[MAX_BINS + 1];
} bins_t;

static const bins_t examples[] = {
  { 1, 5, { 1., 2., 3., 4., 5. }, { 3., 5., -2., 1., 1. }, { 0.5, 1.5, 2.5, 3.5, 4.5, 5.5 } },
  { 0, 5, { 1., 2., 3., 4., 5. }, { 3., 5., -2., 1., 1. }, { 1., 2., 3., 4., 5., 6. } },
  /* uneven bins: the ends are as far from x as the edge at its other side */
  { 1, 4, { 1., 2., 4., 8. }, { 3., 5., -2., 1. }, { 0.5, 1.5, 3., 6., 10. } },
  { 0, 4, { 1., 2., 4., 8. }, { 3., 5., -2., 1. }, { 1., 2., 4., 8., 12. } },
  /* x that goes down */
  { 1, 4, { 8., 4., 2., 1. }, { 3., 5., -2., 1. }, { 10., 6., 3., 1.5, 0.5 } },
  { 0, 4, { 8., 4., 2., 1. }, { 3., 5., -2., 1. }, { 8., 4., 2., 1., 0. } },
  /* the fewest that are drawn */
  { 1, 2, { 2., 5. }, { -1., 4. }, { 0.5, 3.5, 6.5 } },
  { 0, 2, { 2., 5. }, { -1., 4. }, { 2., 5., 8. } },
};

#define N_EXAMPLES ((int) (sizeof (examples) / sizeof (examples[0])))

static const char *const style_names[] = { "Giza's own", "PGPLOT's" };
static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };

/* The line as it should be: two points for each bin */
static void
draw_line (const bins_t *bins)
{
  float x[2 * MAX_BINS], y[2 * MAX_BINS];
  int i;

  for (i = 0; i < bins->n; i++)
    {
      x[2 * i] = bins->edges[i];
      x[2 * i + 1] = bins->edges[i + 1];
      y[2 * i] = y[2 * i + 1] = bins->data[i];
    }
  cpgline (2 * bins->n, x, y);
}

static void
draw_bins (const bins_t *bins)
{
  cpgbin (bins->n, bins->x, bins->data, bins->center);
}

static void
draw_giza_bins (const bins_t *bins)
{
  giza_histogram_binned_float (bins->n, bins->x, bins->data, bins->center);
}

/* Bars from zero in the current fill style. The width of each is the distance to the next
 * x, so there can be gaps between bars that are centered. */
static void
draw_bars (const bins_t *bins)
{
  int i;

  for (i = 0; i < bins->n; i++)
    {
      const int next = i < bins->n - 1 ? i + 1 : i;
      const double width = bins->x[next] - bins->x[next - 1];
      const double start = bins->x[i] - (bins->center ? 0.5 * width : 0.);

      giza_rectangle (start, start + width, 0., bins->data[i]);
    }
}

static void
draw_nothing (const bins_t *bins)
{
  (void) bins;
}

/* A page with a frame and a drawing. The caller frees it. The frame is there because Giza
 * writes no file for a page of its own that is empty. */
static char *
draw_page (void (*draw) (const bins_t *), const bins_t *bins, int reversed, int line_style,
           int line_width, int fill_style, size_t *size)
{
  struct stat info;
  char *bytes;

  remove (FILE_NAME);
  CHECK (cpgopen (FILE_NAME "/PNG") > 0);
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (reversed ? 13. : -1., reversed ? -1. : 13., -4., 7.);
  cpgbox ("BC", 0., 0, "BC", 0., 0);
  cpgsci (2);
  cpgsls (line_style);
  cpgslw (line_width);
  cpgsfs (fill_style);
  draw (bins);
  cpgclos ();

  bytes = slurp (FILE_NAME);
  CHECK (bytes != NULL && stat (FILE_NAME, &info) == 0);
  *size = bytes ? (size_t) info.st_size : 0;
  return bytes;
}

/* Whether two ways to draw the bins give the same page */
static int
same_page (void (*draw) (const bins_t *), void (*expected) (const bins_t *),
           const bins_t *bins, int reversed, int line_style, int line_width, int fill_style)
{
  size_t size, expected_size;
  char *page = draw_page (draw, bins, reversed, line_style, line_width, fill_style, &size);
  char *expected_page = draw_page (expected, bins, reversed, line_style, line_width,
                                   fill_style, &expected_size);
  const int same = page && expected_page && size == expected_size
                   && memcmp (page, expected_page, size) == 0;

  free (page);
  free (expected_page);
  return same;
}

int
main (void)
{
  static const bins_t one = { 1, 1, { 2. }, { 3. }, { 0. } };
  static const bins_t none = { 1, 0, { 2. }, { 3. }, { 0. } };
  int style, i, reversed, line_style, fill_style;

  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      for (i = 0; i < N_EXAMPLES; i++)
        for (reversed = 0; reversed < 2; reversed++)
          {
            /* solid, dashed, and dash-dot-dot-dot, whose dashes go around the steps */
            for (line_style = 1; line_style <= 5; line_style += line_style == 1 ? 1 : 3)
              for (fill_style = 1; fill_style <= 4; fill_style++)
                if (!same_page (draw_bins, draw_line, &examples[i], reversed, line_style,
                                line_style == 1 ? 1 : 6, fill_style))
                  {
                    fprintf (stderr, "%s pages, example %d%s, line style %d, fill style %d:"
                             " not the line along the tops\n", style_names[style], i,
                             reversed ? " in a reversed window" : "", line_style, fill_style);
                    failures++;
                  }
            CHECK (!same_page (draw_bins, draw_nothing, &examples[i], reversed, 1, 1, 1));

            /* Giza's own call draws bars */
            for (fill_style = 1; fill_style <= 4; fill_style++)
              CHECK (same_page (draw_giza_bins, draw_bars, &examples[i], reversed, 1, 1,
                                fill_style));
          }

      CHECK (same_page (draw_bins, draw_nothing, &one, 0, 1, 1, 1));
      CHECK (same_page (draw_bins, draw_nothing, &none, 0, 1, 1, 1));
    }
  return failures != 0;
}
