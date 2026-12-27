/* giza - a scientific plotting library built on cairo
 *
 * The numbers that PGBOX writes along an axis: which there are, and where they are.
 *
 * An axis is drawn on a page of its own, and compared with a page on which PGMTXT
 * has written the same numbers one by one. That is done in both page styles.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-box-axes.dir"

/* Sides of the frame, where PGBOX writes numbers with options N and M */
enum { CONVENTIONAL, OTHER, N_SIDES };

typedef struct
{
  double value;     /* of the axis, so the logarithm on a logarithmic one */
  const char *text;
} number_t;

typedef struct
{
  const char *options; /* without those for the place of the numbers */
  float first, last;   /* the window */
  float interval;
  const number_t *numbers; /* the last has no text */
} axis_t;

static const char *const style_names[] = { "Giza's own", "PGPLOT's" };
static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };

/* A page with an axis that goes along x or y. The numbers of a y axis can be upright. */
static void
open_page (int vertical, const axis_t *axis)
{
  CHECK (cpgopen ("a.png/PNG") > 0);
  cpgsch (1.);
  cpgsvp (0.2, 0.8, 0.2, 0.8);
  if (vertical)
    cpgswin (0., 1., axis->first, axis->last);
  else
    cpgswin (axis->first, axis->last, 0., 1.);
}

/* Close the page, and return the file, which the caller frees */
static char *
close_page (size_t *size)
{
  struct stat info;
  char *bytes;

  cpgclos ();
  bytes = slurp ("a.png");
  CHECK (bytes != NULL && stat ("a.png", &info) == 0);
  *size = bytes ? (size_t) info.st_size : 0;
  return bytes;
}

/* Write a number where pgbox.f, or Giza in its own style, does */
static void
write_number (int style, int side, int vertical, int upright, double place, const char *text)
{
  const int other = side == OTHER;

  if (!vertical)
    cpgmtxt (other ? "T" : "B",
             !other ? 1.2 : style == GIZA_PAGE_STYLE_PGPLOT ? 0.7 : 0.8, place, 0.5, text);
  else if (upright)
    cpgmtxt (other ? "RV" : "LV", 0.7, place, other ? 0. : 1., text);
  else
    cpgmtxt (other ? "R" : "L", other ? 1.2 : 0.7, place, 0.5, text);
}

/* Whether an axis has its numbers, and nothing else, at each side of the frame */
static int
numbers_are_right (int style, const axis_t *axis)
{
  int side, direction, good = 1;

  for (side = 0; side < N_SIDES; side++)
    for (direction = 0; direction < 3; direction++)
      {
        const int vertical = direction > 0, upright = direction == 2;
        const number_t *number;
        char options[20], *box, *numbers;
        size_t box_size, numbers_size;

        snprintf (options, sizeof (options), "%s%s%s", axis->options,
                  side == OTHER ? "M" : "N", upright ? "V" : "");
        open_page (vertical, axis);
        cpgbox (vertical ? "" : options, axis->interval, 0,
                vertical ? options : "", axis->interval, 0);
        box = close_page (&box_size);

        open_page (vertical, axis);
        for (number = axis->numbers; number->text; number++)
          write_number (style, side, vertical, upright,
                        (number->value - axis->first) / ((double) axis->last - axis->first),
                        number->text);
        numbers = close_page (&numbers_size);

        if (!box || !numbers || box_size != numbers_size
            || memcmp (box, numbers, box_size) != 0)
          {
            fprintf (stderr, "%s pages, %s axis from %g to %g, options %s: wrong numbers\n",
                     style_names[style == GIZA_PAGE_STYLE_PGPLOT], vertical ? "y" : "x",
                     axis->first, axis->last, options);
            good = 0;
          }
        free (box);
        free (numbers);
      }
  return good;
}

/* An axis can go from a larger to a smaller value, and be below zero at either end */
static void
check_directions (void)
{
  static const number_t to_ten[] = {
    { 0., "0" }, { 2., "2" }, { 4., "4" }, { 6., "6" }, { 8., "8" }, { 10., "10" }, { 0., NULL }
  };
  static const number_t around_zero[] = {
    { -4., "-4" }, { -2., "-2" }, { 0., "0" }, { 2., "2" }, { 4., "4" }, { 6., "6" }, { 0., NULL }
  };
  static const number_t below_zero[] = {
    { -40., "-40" }, { -30., "-30" }, { -20., "-20" }, { 0., NULL }
  };
  /* logarithms */
  static const number_t decade[] = {
    { 0., "1" }, { 1., "10" }, { 0.301030, "2" }, { 0.698970, "5" }, { 0., NULL }
  };
  static const number_t part_of_decades[] = {
    { 0., "1" }, { -0.698970, "0.2" }, { -0.301030, "0.5" }, { 0.301030, "2" }, { 0., NULL }
  };
  static const axis_t axes[] = {
    { "", 0., 10., 2., to_ten },
    { "", 10., 0., 2., to_ten },
    { "", 10., 0., 0., to_ten },
    { "", -5., 7., 2., around_zero },
    { "", 7., -5., 2., around_zero },
    { "", -45., -15., 10., below_zero },
    { "", -15., -45., 10., below_zero },
    { "LS", -0.25, 1.25, 0., decade },
    { "LS", 1.25, -0.25, 0., decade },
    { "LS", -0.75, 0.5, 0., part_of_decades },
    { "LS", 0.5, -0.75, 0., part_of_decades },
  };
  /* powers of ten are written differently in the two styles */
  static const number_t powers[] = {
    { -5., "10^{-5}" }, { -4., "10^{-4}" }, { -3., "10^{-3}" }, { 0., NULL }
  };
  static const number_t pgplot_powers[] = {
    { -5., "10\\u-5\\d" }, { -4., "10\\u-4\\d" }, { -3., "10\\u-3\\d" }, { 0., NULL }
  };
  static const axis_t power_axes[] = {
    { "L", -5.25, -2.75, 0., powers }, { "L", -2.75, -5.25, 0., powers },
    { "L", -5.25, -2.75, 0., pgplot_powers }, { "L", -2.75, -5.25, 0., pgplot_powers }
  };
  int style, i;

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      for (i = 0; i < (int) (sizeof (axes) / sizeof (axes[0])); i++)
        CHECK (numbers_are_right (styles[style], &axes[i]));
      for (i = 0; i < 2; i++)
        CHECK (numbers_are_right (styles[style], &power_axes[2 * style + i]));
    }
}

int
main (void)
{
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");
  unsetenv ("GIZA_FONT");

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  check_directions ();
  return failures != 0;
}
