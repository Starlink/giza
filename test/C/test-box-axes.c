/* giza - a scientific plotting library built on cairo
 *
 * The numbers, ticks and grid lines of PGBOX: which there are, and where they are, and the
 * labels of PGTBOX.
 *
 * For the numbers the text of an axis is kept in a list, and compared with that of the
 * same numbers when PGMTXT writes them one by one. Ticks and grid lines are found by the
 * pixels that they color. That is done in both page styles.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-tick-private.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-box-axes.dir"

/* The width in pixels that the widest character has at size 1 in Giza's own style */
#define CHARACTER_WIDTH 32.

/* The largest distance in pixels between two texts that are in the same place, which is
 * more than the errors of single precision and less than anybody could see */
#define SAME_PLACE 0.02

/* What stands before a negative number, which is not the hyphen of ASCII */
#define MINUS "\u2212"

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
  double first, last;  /* the window */
  double interval;
  const number_t *numbers; /* the last has no text */
  int in_double;       /* whether Giza's own functions set the window and draw the box */
  float size;          /* of the characters, or 0 for 1 */
} axis_t;

static const char *const style_names[] = { "Giza's own", "PGPLOT's" };
static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };

/* Set the size of characters. In Giza's own style the length of a tick, and the interval
 * that PGBOX chooses, depend on the widest character of the font. It gets the same width
 * in all fonts, so that these do not depend on the fonts that a system has. */
static void
set_size (double size)
{
  int style;

  cpgsch (size);
  giza_get_page_style (&style);
  if (style == GIZA_PAGE_STYLE_GIZA)
    cpgsch (size * size * CHARACTER_WIDTH / _giza_char_width ());
}

/* A page with an axis that goes along x or y. The other one has zero in the middle, for
 * option A. The characters of an axis of time (option Z) have size 1 in each font, as those
 * of times_are_right do, because PGTBOX chooses an interval for which the labels fit. */
static void
open_page (int vertical, const axis_t *axis)
{
  CHECK (cpgopen ("a.png/PNG") > 0);
  if (strchr (axis->options, 'Z'))
    cpgsch (1.);
  else
    set_size (axis->size > 0. ? axis->size : 1.);
  cpgsvp (0.2, 0.8, 0.2, 0.8);
  if (axis->in_double)
    giza_set_window (vertical ? -1. : axis->first, vertical ? 1. : axis->last,
                     vertical ? axis->first : -1., vertical ? axis->last : 1.);
  else
    cpgswin (vertical ? -1. : axis->first, vertical ? 1. : axis->last,
             vertical ? axis->first : -1., vertical ? axis->last : 1.);
}

/* Draw the box: with option Z that of an axis of time */
static void
draw_box (int vertical, const axis_t *axis, const char *options, int nsub)
{
  const char *xopt = vertical ? "" : options, *yopt = vertical ? options : "";

  if (strchr (options, 'Z') && axis->in_double)
    giza_box_time (xopt, axis->interval, nsub, yopt, axis->interval, nsub);
  else if (strchr (options, 'Z'))
    cpgtbox (xopt, axis->interval, nsub, yopt, axis->interval, nsub);
  else if (axis->in_double)
    giza_box (xopt, axis->interval, nsub, yopt, axis->interval, nsub);
  else
    cpgbox (xopt, axis->interval, nsub, yopt, axis->interval, nsub);
}

/* From here on what is drawn on the page is kept in a list */
static void
start_list (void)
{
  Dev[id].drawing = _giza_drawing_create (0);
  CHECK (Dev[id].drawing != NULL);
}

/* Close the page, and return the list, which the caller frees. As there is nothing on the
 * page itself, a file of it would only take time. */
static giza_drawing_t *
close_page (void)
{
  giza_drawing_t *list = Dev[id].drawing;

  Dev[id].drawing = NULL;
  Dev[id].marked = 0;
  cpgclos ();
  CHECK (list && list->status == CAIRO_STATUS_SUCCESS);
  return list;
}

/* The number of pieces of text in a list, or -1 if it has anything else */
static int
count_pieces (const giza_drawing_t *list)
{
  int i, n = 0;

  for (i = 0; list && i < list->nsteps; i++)
    {
      if (list->steps[i].kind != GIZA_STEP_TEXT)
        return -1;
      n += list->steps[i].npieces;
    }
  return n;
}

/* A piece of the text in a list, counting from 0 */
static const giza_step_piece_t *
find_piece (const giza_drawing_t *list, int n, const giza_step_t **step)
{
  for (*step = list->steps; n >= (*step)->npieces; (*step)++)
    n -= (*step)->npieces;
  return &(*step)->pieces[n];
}

static int
same_clip (const giza_box_t *a, const giza_box_t *b)
{
  return fabs (a->x1 - b->x1) < SAME_PLACE && fabs (a->y1 - b->y1) < SAME_PLACE
    && fabs (a->x2 - b->x2) < SAME_PLACE && fabs (a->y2 - b->y2) < SAME_PLACE;
}

/* Whether two pieces are the same text, in the same font, size, color and place, of which
 * the same part can be seen */
static int
same_piece (const giza_drawing_t *a, int i, const giza_drawing_t *b, int k)
{
  const giza_step_t *step, *other_step;
  const giza_step_piece_t *piece = find_piece (a, i, &step);
  const giza_step_piece_t *other = find_piece (b, k, &other_step);
  const giza_step_font_t *font = step->font, *other_font = other_step->font;
  const cairo_matrix_t *m = &font->matrix, *n = &other_font->matrix;

  return strcmp (step->text + piece->start, other_step->text + other->start) == 0
    && strcmp (font->family, other_font->family) == 0
    && font->slant == other_font->slant && font->weight == other_font->weight
    && memcmp (step->pen->colour, other_step->pen->colour, sizeof (step->pen->colour)) == 0
    && same_clip (&step->pen->clip, &other_step->pen->clip)
    && fabs (m->xx - n->xx) < 1.e-6 && fabs (m->xy - n->xy) < 1.e-6
    && fabs (m->yx - n->yx) < 1.e-6 && fabs (m->yy - n->yy) < 1.e-6
    && hypot (piece->x - other->x, piece->y - other->y) < SAME_PLACE;
}

/* Whether two lists have the same text and nothing else. The order can be another one:
 * PGBOX starts at the smallest number, and not at the start of the axis. */
static int
same_texts (const giza_drawing_t *a, const giza_drawing_t *b)
{
  enum { MOST = 200 };
  const int n = count_pieces (a);
  char is_found[MOST] = "";
  int i, k;

  if (n <= 0 || n > MOST || count_pieces (b) != n)
    return 0;
  for (i = 0; i < n; i++)
    {
      for (k = 0; k < n; k++)
        if (!is_found[k] && same_piece (a, i, b, k))
          break;
      if (k == n)
        return 0;
      is_found[k] = 1;
    }
  return 1;
}

/* Write a number where pgbox.f, or Giza in its own style, does. The numbers of a y axis can
 * be upright. */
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
        giza_drawing_t *box, *numbers;
        char options[20];

        snprintf (options, sizeof (options), "%s%s%s", axis->options,
                  side == OTHER ? "M" : "N", upright ? "V" : "");
        open_page (vertical, axis);
        start_list ();
        draw_box (vertical, axis, options, 0);
        box = close_page ();

        open_page (vertical, axis);
        start_list ();
        for (number = axis->numbers; number->text; number++)
          {
            const double place = (number->value - axis->first) / (axis->last - axis->first);

            /* an end in single precision can be just short of its number */
            write_number (style, side, vertical, upright, fmax (0., fmin (1., place)),
                          number->text);
          }
        numbers = close_page ();

        if (!same_texts (box, numbers))
          {
            fprintf (stderr, "%s pages, %s axis from %.10g to %.10g in %s precision,"
                     " options %s: wrong numbers\n",
                     style_names[style == GIZA_PAGE_STYLE_PGPLOT], vertical ? "y" : "x",
                     axis->first, axis->last, axis->in_double ? "double" : "single", options);
            good = 0;
          }
        _giza_drawing_destroy (box);
        _giza_drawing_destroy (numbers);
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
    { -4., MINUS "4" }, { -2., MINUS "2" }, { 0., "0" }, { 2., "2" }, { 4., "4" }, { 6., "6" },
    { 0., NULL }
  };
  static const number_t below_zero[] = {
    { -40., MINUS "40" }, { -30., MINUS "30" }, { -20., MINUS "20" }, { 0., NULL }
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
    { -5., "10^{" MINUS "5}" }, { -4., "10^{" MINUS "4}" }, { -3., "10^{" MINUS "3}" }, { 0., NULL }
  };
  static const number_t pgplot_powers[] = {
    { -5., "10\\u" MINUS "5\\d" }, { -4., "10\\u" MINUS "4\\d" },
    { -3., "10\\u" MINUS "3\\d" }, { 0., NULL }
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

/* A number is written at the end of an axis if it is there but for the errors of single
 * precision, in which PGPLOT's interface has the window and the interval */
static void
check_ends (void)
{
  static const number_t fifths[] = {
    { 0., "0" }, { 0.2, "0.2" }, { 0.4, "0.4" }, { 0.6, "0.6" }, { 0.8, "0.8" }, { 1., "1" },
    { 0., NULL }
  };
  static const number_t fifths_before_one[] = {
    { 0., "0" }, { 0.2, "0.2" }, { 0.4, "0.4" }, { 0.6, "0.6" }, { 0.8, "0.8" }, { 0., NULL }
  };
  static const number_t tenths[] = {
    { 0., "0" }, { 0.1, "0.1" }, { 0.2, "0.2" }, { 0.3, "0.3" }, { 0., NULL }
  };
  static const number_t three_tenths[] = {
    { 0., "0" }, { 0.3, "0.3" }, { 0.6, "0.6" }, { 0.9, "0.9" }, { 0., NULL }
  };
  static const number_t negative[] = {
    { -0.6, MINUS "0.6" }, { -0.4, MINUS "0.4" }, { -0.2, MINUS "0.2" }, { 0., NULL }
  };
  static const number_t between_two_and_ten[] = {
    { 4., "4" }, { 6., "6" }, { 8., "8" }, { 0., NULL }
  };
  static const number_t one_to_five[] = {
    { 0., "1" }, { 0.301030, "2" }, { 0.698970, "5" }, { 0., NULL }
  };
  static const number_t from_14[] = {
    { -1.4, MINUS "1.4" }, { -1.5, MINUS "1.5" }, { -1.6, MINUS "1.6" }, { -1.7, MINUS "1.7" },
    { 0., NULL }
  };
  static const number_t two_decades[] = {
    { 0., "1" }, { 1., "10" }, { 0.301030, "2" }, { 0.698970, "5" }, { 1.301030, "20" },
    { 1.698970, "50" }, { 0., NULL }
  };
  const axis_t axes[] = {
    { "", 0., 1., 0.2f, fifths },
    { "", 1., 0., 0.2f, fifths },
    { "", 0., 1., -0.2f, fifths },
    { "", 0., 0.3f, 0.1f, tenths },
    { "", 0.3f, 0., 0.1f, tenths },
    { "", 0., 0.3, 0.1, tenths, 1 },
    { "", 0.3, 0., 0.1, tenths, 1 },
    /* three times the interval is further from the end than half the spacing there */
    { "", 0., 0.9f, 0.3f, three_tenths },
    { "", 0.9f, 0., 0.3f, three_tenths },
    { "", -1.4f, -1.7f, 0., from_14 },
    { "", -1.7f, -1.4f, 0., from_14 },
    { "", -0.6f, -0.2f, 0.2f, negative },
    { "", -0.2f, -0.6f, 0.2f, negative },
    { "LS", 0., log10f (5.f), 0., one_to_five },
    { "LS", log10f (5.f), 0., 0., one_to_five },
    { "LS", -0.1f, 1.9f, 0., two_decades },
    /* a few times the spacing of single precision before the end, and after the start */
    { "", 0., 0.9999997f, 0.2f, fifths_before_one },
    { "", 0.9999997f, 0., 0.2f, fifths_before_one },
    { "", 2.000001f, 9.999996f, 2., between_two_and_ten },
    { "", 9.999996f, 2.000001f, 2., between_two_and_ten },
  };
  int style, i;

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      for (i = 0; i < (int) (sizeof (axes) / sizeof (axes[0])); i++)
        CHECK (numbers_are_right (styles[style], &axes[i]));
    }
}

enum { TICKS, GRID };

/* The values of an axis where there is a tick, or a grid line: at most max of them */
static int
find_lines (int vertical, const axis_t *axis, int nsub, int what, double *values, int max)
{
  cairo_surface_t *image;
  const unsigned char *pixels;
  int width, height, stride, length, outside, i, across, n = 0, in_line = 0, start = 0;
  float x1, x2, y1, y2;

  open_page (vertical, axis);
  draw_box (vertical, axis, axis->options, nsub);
  cpgqvp (0, &x1, &x2, &y1, &y2);
  /* in some fonts the ticks of an axis of time are not longer than 4 pixels */
  outside = (int) fmin (4., _giza_major_tick_length () - 1.);
  cpgclos ();

  image = cairo_image_surface_create_from_png ("a.png");
  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  pixels = cairo_image_surface_get_data (image);
  if (!pixels)
    return -1;
  width = cairo_image_surface_get_width (image);
  height = cairo_image_surface_get_height (image);
  stride = cairo_image_surface_get_stride (image);
  length = vertical ? height : width;

  /* ticks are outside the frame, and grid lines are looked for in the middle of it */
  if (vertical)
    across = what == GRID ? width / 2 + 7 : (int) (x1 * width) - outside;
  else
    across = what == GRID ? height / 2 + 7 : (int) ((1. - y1) * height) + outside;

  for (i = 0; i <= length; i++)
    {
      const unsigned char *pixel = NULL;
      int is_line = 0;

      if (i < length)
        {
          pixel = vertical ? pixels + i * stride + 4 * across : pixels + across * stride + 4 * i;
          is_line = pixel[0] > 60;
        }
      if (is_line && !in_line)
        start = i;
      if (!is_line && in_line && n < max)
        {
          double place = 0.5 * (start + i) / length;

          place = vertical ? (1. - place - y1) / (y2 - y1) : (place - x1) / (x2 - x1);
          values[n++] = axis->first + place * (axis->last - axis->first);
        }
      in_line = is_line;
    }
  cairo_surface_destroy (image);
  return n;
}

/* Whether lines are at the values expected, and nowhere else */
static int
lines_are_right (int style, const axis_t *axis, int nsub, int what)
{
  int vertical, good = 1;

  for (vertical = 0; vertical < 2; vertical++)
    {
      const double tolerance = 0.005 * fabs (axis->last - axis->first);
      const number_t *line;
      double values[100];
      const int n = find_lines (vertical, axis, nsub, what, values, 100);
      int i, expected = 0, found = 0;

      for (line = axis->numbers; line->text; line++, expected++)
        for (i = 0; i < n; i++)
          if (fabs (values[i] - line->value) < tolerance)
            {
              found++;
              break;
            }
      if (n != expected || found != expected)
        {
          fprintf (stderr, "%s pages, %s axis from %.10g to %.10g in %s precision, options"
                   " %s: %d %s, of which %d are right, instead of %d\n",
                   style_names[style == GIZA_PAGE_STYLE_PGPLOT], vertical ? "y" : "x",
                   axis->first, axis->last, axis->in_double ? "double" : "single",
                   axis->options, n,
                   what == GRID ? "grid lines" : "ticks", found, expected);
          good = 0;
        }
    }
  return good;
}

/* Ticks and grid lines at the ends of an axis follow the same rule as the numbers */
static void
check_lines (void)
{
  static const number_t fifths[] = {
    { 0., "" }, { 0.2, "" }, { 0.4, "" }, { 0.6, "" }, { 0.8, "" }, { 1., "" }, { 0., NULL }
  };
  static const number_t before_one[] = {
    { 0., "" }, { 0.2, "" }, { 0.4, "" }, { 0.6, "" }, { 0.8, "" }, { 0., NULL }
  };
  static const number_t halves[] = {
    { 0., "" }, { 0.5, "" }, { 1., "" }, { 1.5, "" }, { 2., "" }, { 0., NULL }
  };
  /* logarithms of 6 to 10, and of 20 to 50 */
  static const number_t from_six[] = {
    { 0.778151, "" }, { 0.845098, "" }, { 0.903090, "" }, { 0.954243, "" }, { 1., "" },
    { 1.301030, "" }, { 1.477121, "" }, { 1.602060, "" }, { 1.698970, "" }, { 0., NULL }
  };
  /* logarithms of 2 to 9, and of the same tenths */
  static const number_t two_to_nine[] = {
    { 0.301030, "" }, { 0.477121, "" }, { 0.602060, "" }, { 0.698970, "" }, { 0.778151, "" },
    { 0.845098, "" }, { 0.903090, "" }, { 0.954243, "" }, { 0., NULL }
  };
  static const number_t tenths[] = {
    { -0.698970, "" }, { -0.522879, "" }, { -0.397940, "" }, { -0.301030, "" },
    { -0.221849, "" }, { -0.154902, "" }, { -0.096910, "" }, { -0.045757, "" }, { 0., NULL }
  };
  static const struct { axis_t axis; int nsub, what; } lines[] = {
    { { "BTI", 0., 1., 0.2f, fifths }, 0, TICKS },
    { { "BTI", 1., 0., 0.2f, fifths }, 0, TICKS },
    { { "BTI", 0., 0.9999997f, 0.2f, before_one }, 0, TICKS },
    { { "BTI", 0.9999997f, 0., 0.2f, before_one }, 0, TICKS },
    { { "BTSI", 0., 2., 1., halves }, 2, TICKS },
    { { "BTSI", 2., 0., 1., halves }, 2, TICKS },
    { { "BLTSI", 0.7f, 1.75f, 0., from_six }, 0, TICKS },
    { { "BLTSI", 1.75f, 0.7f, 0., from_six }, 0, TICKS },
    { { "ABLTSI", 0.2f, 0.98f, 0., two_to_nine }, 0, TICKS },
    { { "ABLTSI", 0.98f, 0.2f, 0., two_to_nine }, 0, TICKS },
    { { "ABLTSI", -0.8f, -0.02f, 0., tenths }, 0, TICKS },
    { { "ABLTSI", -0.02f, -0.8f, 0., tenths }, 0, TICKS },
    { { "BTG", 0., 1., 0.2f, fifths }, 0, GRID },
    { { "BTG", 1., 0., 0.2f, fifths }, 0, GRID },
    { { "BTG", 0., 0.9999997f, 0.2f, before_one }, 0, GRID },
  };
  int style, i;

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      for (i = 0; i < (int) (sizeof (lines) / sizeof (lines[0])); i++)
        CHECK (lines_are_right (styles[style], &lines[i].axis, lines[i].nsub, lines[i].what));
    }
}

/* Single precision is coarse beside the ticks of a narrow window at large values. Ticks and
 * numbers are where they belong all the same, and none is outside the frame. */
static void
check_narrow_windows (void)
{
  static const struct
  {
    double first, last, interval;
    int nsub;
    double unit;             /* between two ticks */
    int first_tick, n_ticks; /* the first one in units, and how many there are */
    int first_number, number_step, n_numbers, power; /* the numbers, in powers of ten */
    int only_double;         /* whether single precision cannot hold the window */
  } windows[] = {
    /* a day and a quarter of a day from midnight in Julian date */
    { 2459000.5, 2459001.5, 0., 0, 0.1, 24590005, 11, 24590006, 2, 5, -1 },
    { 2459000.5, 2459000.75, 0., 0, 0.01, 245900050, 26, 245900050, 5, 6, -2 },
    /* a day that starts after a tick, by less than the error of single precision */
    { 2459000.503, 2459001.503, 0., 0, 0.1, 24590006, 10, 24590006, 2, 5, -1, 1 },
    /* 45 minutes in modified Julian date */
    { 59000., 59000.03125, 0., 0, 0.002, 29500000, 16, 5900000, 1, 4, -2 },
    /* seconds from the start of a day in Unix time */
    { 1766793600., 1766794624., 200., 2, 100., 17667936, 11, 17667936, 2, 6, 2 },
    /* a spectral line, where single precision moves the first end by 0.0002 */
    { 6562.7, 6563., 0.1f, 2, 0.05, 131254, 7, 65627, 1, 4, -1 },
    { 6562.7, 6563., 0., 0, 0.02, 328135, 16, 65627, 1, 4, -1 },
    { 1000.00008, 1000.00032, 0.0001, 1, 0.0001, 10000001, 3, 10000001, 1, 3, -4, 1 },
  };
  int style, in_double, reversed, i, k;

  for (style = 0; style < 2; style++)
    for (i = 0; i < (int) (sizeof (windows) / sizeof (windows[0])); i++)
      for (in_double = 0; in_double < 2; in_double++)
        for (reversed = 0; reversed < 2; reversed++)
          {
            const int n_ticks = windows[i].n_ticks, n_numbers = windows[i].n_numbers;
            const double ends[] = {
              in_double ? windows[i].first : (float) windows[i].first,
              in_double ? windows[i].last : (float) windows[i].last
            };
            axis_t axis = { "", ends[reversed], ends[!reversed], windows[i].interval, NULL,
                            in_double };
            number_t ticks[30], numbers[10];
            char text[10][40];

            if (windows[i].only_double && !in_double)
              continue;
            CHECK (giza_set_page_style (styles[style]) == 0);

            for (k = 0; k < n_ticks; k++)
              {
                ticks[k].value = (windows[i].first_tick + k) * windows[i].unit;
                ticks[k].text = "";
              }
            ticks[n_ticks].text = NULL;
            axis.numbers = ticks;
            axis.options = "BTSI";
            CHECK (lines_are_right (styles[style], &axis, windows[i].nsub, TICKS));

            for (k = 0; k < n_numbers; k++)
              {
                const int place = reversed ? n_numbers - 1 - k : k;
                const int number = windows[i].first_number + place * windows[i].number_step;

                giza_format_number (number, windows[i].power, GIZA_NUMBER_FORMAT_AUTO,
                                    text[k], sizeof (text[k]));
                /* a step that is given in single precision is not exactly 0.1 */
                numbers[k].value = windows[i].interval != 0.
                                   ? number / windows[i].number_step * windows[i].interval
                                   : number * pow (10., windows[i].power);
                numbers[k].text = text[k];
              }
            numbers[n_numbers].text = NULL;
            axis.numbers = numbers;
            axis.options = "";
            CHECK (numbers_are_right (styles[style], &axis));
          }
}

/* The interval that PGBOX chooses is the first round number that is not below a fifth of the
 * axis, or a smaller part if the characters are small. An axis whose ends are decimal numbers
 * is often on the limit between two, and the errors of single precision have no effect on
 * the choice. */
static void
check_automatic_interval (void)
{
  static const number_t fifths[] = {
    { 0.2, "0.2" }, { 0.4, "0.4" }, { 0.6, "0.6" }, { 0.8, "0.8" }, { 1., "1" }, { 0., NULL }
  };
  static const struct
  {
    double first, last, interval;
    int nsub, in_double;
  } windows[] = {
    /* a fifth is 0.2, 0.01 and 0.05, but a little more in single precision */
    { 0.1, 1.1, 0.2, 2 },
    { 0.04, 0.09, 0.01, 5 },
    { -0.0005, 0.2495, 0.05, 5 },
    /* from 1 up, a fifth that is a power of ten gives twice that, as from 0 to 5. It is a
     * little less in single precision. */
    { 0., 5., 2., 2 },
    { -0.8, 4.2, 2., 2 },
    /* a fifth is 0.02, but a little more in the calculation in double precision */
    { 0.3, 0.4, 0.02, 2, 1 },
    /* a little more than a fifth, and not because of errors */
    { 0., 1.001, 0.5, 5 },
    { 0., 1.000001, 0.5, 5, 1 },
    { 2459000.5, 2459001.502, 0.5, 5, 1 },
  };
  int style, reversed, i;

  for (style = 0; style < 2; style++)
    for (reversed = 0; reversed < 2; reversed++)
      {
        axis_t axis = { "", reversed ? 1.1 : 0.1, reversed ? 0.1 : 1.1, 0., fifths, 0, 2. };

        CHECK (giza_set_page_style (styles[style]) == 0);
        CHECK (numbers_are_right (styles[style], &axis));

        for (i = 0; i < (int) (sizeof (windows) / sizeof (windows[0])); i++)
          {
            const double first = windows[i].first, last = windows[i].last;
            int what;

            axis.first = reversed ? last : first;
            axis.last = reversed ? first : last;
            axis.in_double = windows[i].in_double;

            /* grid lines are at the major ticks */
            for (what = TICKS; what <= GRID; what++)
              {
                const double unit = windows[i].interval / (what == GRID ? 1 : windows[i].nsub);
                const double slack = 0.001 * unit;
                number_t lines[40];
                double value = ceil ((first - slack) / unit) * unit;
                int n = 0;

                for (; value < last + slack && n < 39; value += unit, n++)
                  {
                    lines[n].value = value;
                    lines[n].text = "";
                  }
                lines[n].text = NULL;
                axis.numbers = lines;
                axis.options = what == GRID ? "BTG" : "BTSI";
                CHECK (lines_are_right (styles[style], &axis, 0, what));
              }
          }
      }
}

/* An axis of time, in seconds, with the labels that pgtbox.f writes */
typedef struct
{
  const char *options; /* in addition to N and Z */
  double first, last;  /* the window */
  double interval;
  const number_t *labels; /* the last has no text */
  const char *field;      /* the last field of the first label */
  double fit;             /* how many fields of minutes fill an interval of 10 minutes, or 0
                             for characters of size 1 */
  int in_double;          /* whether Giza's own functions set the window and draw the box */
} time_axis_t;

/* The time of a label. An interval that is given in single precision is not exactly 0.02. */
static double
get_time (const time_axis_t *axis, const number_t *label)
{
  if (axis->in_double || axis->interval == 0.)
    return label->value;
  return label->value * ((float) axis->interval / axis->interval);
}

/* Whether an axis of time has its labels, and nothing else. All are centered on their ticks,
 * and of the first one, which has all the fields, the last field. */
static int
times_are_right (const time_axis_t *axis, int vertical, int upright)
{
  const char *side = upright ? "LV" : vertical ? "L" : "B";
  const double disp = vertical ? 0.7 : strpbrk (axis->options, "DH") ? 1.4 : 1.2;
  const number_t *label;
  giza_drawing_t *lists[2];
  char options[20];
  float length[2], size = 1.;
  int i, good;

  snprintf (options, sizeof (options), "NZ%s%s", axis->options, upright ? "V" : "");
  for (i = 0; i < 2; i++)
    {
      CHECK (cpgopen ("a.png/PNG") > 0);
      cpgsvp (0.2, 0.8, 0.2, 0.8);
      if (axis->in_double)
        giza_set_window (vertical ? 0. : axis->first, vertical ? 1. : axis->last,
                         vertical ? axis->first : 0., vertical ? axis->last : 1.);
      else
        cpgswin (vertical ? 0. : axis->first, vertical ? 1. : axis->last,
                 vertical ? axis->first : 0., vertical ? axis->last : 1.);
      if (axis->fit > 0.)
        {
          cpglen (4, "42m", &length[0], &length[1]);
          size = 600. / axis->fit / length[vertical];
        }
      cpgsch (size);

      start_list ();
      if (i == 0 && axis->in_double)
        giza_box_time (vertical ? "" : options, axis->interval, 0,
                       vertical ? options : "", axis->interval, 0);
      else if (i == 0)
        cpgtbox (vertical ? "" : options, axis->interval, 0,
                 vertical ? options : "", axis->interval, 0);
      else
        for (label = axis->labels; label->text; label++)
          {
            const double first = axis->in_double ? axis->first : (float) axis->first;
            const double last = axis->in_double ? axis->last : (float) axis->last;
            /* a label that is on a limit in single precision is at the end of the axis */
            const double time = get_time (axis, label);
            const double place = fmax (0., fmin (1., (time - first) / (last - first)));

            cpglen (5, axis->field, &length[0], &length[1]);
            if (upright)
              cpgmtxt (side, disp, place, 1., label->text);
            else if (label == axis->labels)
              cpgmtxt (side, disp, place + 0.5 * length[vertical], 1., label->text);
            else
              cpgmtxt (side, disp, place, 0.5, label->text);
          }
      lists[i] = close_page ();
    }

  good = same_texts (lists[0], lists[1]);
  if (!good)
    fprintf (stderr, "%s axis from %.10g to %.10g, options %s: %d pieces of text and not %d,"
             " or others\n", vertical ? "y" : "x", axis->first, axis->last, options,
             count_pieces (lists[0]), count_pieces (lists[1]));
  _giza_drawing_destroy (lists[0]);
  _giza_drawing_destroy (lists[1]);
  return good;
}

/* Whether an axis of time has a tick at each of its labels, and no others. The ticks are those of
 * PGBOX. It leaves out one at the end of the axis that would have to move there by more than a
 * fiftieth of the interval, as single precision moves some limits. */
static int
time_ticks_are_right (int style, const time_axis_t *axis)
{
  const double first = axis->in_double ? axis->first : (float) axis->first;
  const double last = axis->in_double ? axis->last : (float) axis->last;
  const double most = 0.02 * fabs (axis->labels[1].value - axis->labels[0].value);
  const number_t *label;
  number_t ticks[30];
  axis_t box = { "", first, last, axis->interval, ticks, axis->in_double };
  char options[20];
  int n = 0;

  for (label = axis->labels; label->text; label++)
    {
      const double time = get_time (axis, label);
      const double place = fmax (fmin (first, last), fmin (fmax (first, last), time));

      if (fabs (place - time) > most)
        continue;
      ticks[n].value = place;
      ticks[n++].text = "";
    }
  ticks[n].text = NULL;
  snprintf (options, sizeof (options), "BTIZ%s", axis->options);
  box.options = options;
  return lines_are_right (style, &box, 0, TICKS);
}

static void
check_times (void)
{
  /* 90 hours */
  static const number_t degrees[] = {
    { 0., "00\\u\\(2729)\\d" }, { 72000., "20\\u\\(2729)\\d" }, { 144000., "40\\u\\(2729)\\d" },
    { 216000., "60\\u\\(2729)\\d" }, { 288000., "80\\u\\(2729)\\d" }, { 0., NULL }
  };
  /* the unit is above the point of the seconds */
  static const number_t hundredths[] = {
    { 0., "00\\uh\\d00\\um\\d00.\\b\\us\\d00" }, { 0.01, "00.\\b\\us\\d01" },
    { 0.02, "00.\\b\\us\\d02" }, { 0.03, "00.\\b\\us\\d03" }, { 0.04, "00.\\b\\us\\d04" },
    { 0.05, "00.\\b\\us\\d05" }, { 0., NULL }
  };
  static const number_t fifths[] = {
    { 0., "00\\uh\\d00\\um\\d00.\\b\\us\\d0" }, { 0.2, "00.\\b\\us\\d2" },
    { 0.4, "00.\\b\\us\\d4" }, { 0.6, "00.\\b\\us\\d6" }, { 0.8, "00.\\b\\us\\d8" },
    { 1., "01.\\b\\us\\d0" }, { 1.2, "01.\\b\\us\\d2" }, { 0., NULL }
  };
  /* a field is written if it is not that of the label before it */
  static const number_t from_zero[] = {
    { 0., "00\\uh\\d00\\um\\d" }, { 1200., "20\\um\\d" }, { 2400., "40\\um\\d" },
    { 3600., "01\\uh\\d00\\um\\d" }, { 4800., "20\\um\\d" }, { 6000., "40\\um\\d" },
    { 7200., "02\\uh\\d00\\um\\d" }, { 0., NULL }
  };
  static const number_t around_zero[] = {
    { 3600., "01\\uh\\d00\\um\\d" }, { 2400., "40\\um\\d" }, { 1200., "20\\um\\d" },
    { 0., MINUS "00\\uh\\d00\\um\\d" }, { -1200., "20\\um\\d" }, { -2400., "40\\um\\d" },
    { -3600., MINUS "01\\uh\\d00\\um\\d" }, { 0., NULL }
  };
  /* up to five minutes there are seconds in the labels */
  static const number_t seconds[] = {
    { 0., "00\\uh\\d00\\um\\d00\\us\\d" }, { 30., "30\\us\\d" }, { 60., "01\\um\\d00\\us\\d" },
    { 90., "30\\us\\d" }, { 120., "02\\um\\d00\\us\\d" }, { 150., "30\\us\\d" },
    { 180., "03\\um\\d00\\us\\d" }, { 210., "30\\us\\d" }, { 240., "04\\um\\d00\\us\\d" },
    { 270., "30\\us\\d" }, { 300., "05\\um\\d00\\us\\d" }, { 0., NULL }
  };
  /* labels of every ten minutes with little space between them, and with too little */
  static const number_t ten_minutes[] = {
    { 0., "00\\uh\\d00\\um\\d" }, { 600., "10\\um\\d" }, { 1200., "20\\um\\d" },
    { 1800., "30\\um\\d" }, { 2400., "40\\um\\d" }, { 3000., "50\\um\\d" },
    { 3600., "01\\uh\\d00\\um\\d" }, { 0., NULL }
  };
  static const number_t quarters[] = {
    { 0., "00\\uh\\d00\\um\\d" }, { 900., "15\\um\\d" }, { 1800., "30\\um\\d" },
    { 2700., "45\\um\\d" }, { 3600., "01\\uh\\d00\\um\\d" }, { 0., NULL }
  };
  static const time_axis_t axes[] = {
    { "YD", 0., 324000., 0., degrees, "00\\u\\(2729)\\d", 0., 0 },
    { "YH", 0., 0.05, 0., hundredths, "00.\\b\\us\\d00", 0., 0 },
    { "YH", 0., 0.05, 0.01, hundredths, "00.\\b\\us\\d00", 0., 0 },
    { "YH", 0., 1.2, 0., fifths, "00.\\b\\us\\d0", 0., 0 },
    { "YH", 0., 7200., 0., from_zero, "00\\um\\d", 0., 0 },
    { "YH", 3600., -3600., 0., around_zero, "00\\um\\d", 0., 0 },
    { "H", 0., 300., 0., seconds, "00\\us\\d", 0., 0 },
    { "H", 0., 3600., 0., ten_minutes, "00\\um\\d", 1.25, 0 },
    { "H", 0., 3600., 0., quarters, "00\\um\\d", 1., 0 },
    /* an interval that is as long as the axis, or less than a millisecond */
    { "YH", 0., 7200., 7200., from_zero, "00\\um\\d", 0., 0 },
    { "YH", 0., 0.05, 0.0005, hundredths, "00.\\b\\us\\d00", 0., 0 },
  };
  int style, i, direction;

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      for (i = 0; i < (int) (sizeof (axes) / sizeof (axes[0])); i++)
        /* upright labels are never too long for the space between two ticks */
        for (direction = 0; direction < (axes[i].fit > 0. ? 2 : 3); direction++)
          CHECK (times_are_right (&axes[i], direction > 0, direction == 2));
    }
}

/* An axis whose limits are decimal numbers, or whole minutes, hours or days. In single precision
 * they are a little more or less, and the axis still has the labels and the ticks at its ends,
 * and no more than eight intervals. */
static void
check_decimal_limits (void)
{
  /* 0.9 / 0.1 is 9, and 0.899999976 / 0.1 is less */
  static const number_t nine_tenths[] = {
    { 0., "00\\uh\\d00\\um\\d00.\\b\\us\\d0" }, { 0.2, "00.\\b\\us\\d2" },
    { 0.4, "00.\\b\\us\\d4" }, { 0.6, "00.\\b\\us\\d6" }, { 0.8, "00.\\b\\us\\d8" }, { 0., NULL }
  };
  /* the limit is 0.400000006 */
  static const number_t from_four_tenths[] = {
    { 0.4, "00\\uh\\d00\\um\\d00.\\b\\us\\d4" }, { 0.6, "00.\\b\\us\\d6" },
    { 0.8, "00.\\b\\us\\d8" }, { 1., "01.\\b\\us\\d0" }, { 1.2, "01.\\b\\us\\d2" },
    { 1.4, "01.\\b\\us\\d4" }, { 1.6, "01.\\b\\us\\d6" }, { 1.8, "01.\\b\\us\\d8" }, { 0., NULL }
  };
  /* the limit is 999.599976 */
  static const number_t to_six_tenths[] = {
    { 999., "00\\uh\\d16\\um\\d39.\\b\\us\\d0" }, { 999.1, "39.\\b\\us\\d1" },
    { 999.2, "39.\\b\\us\\d2" }, { 999.3, "39.\\b\\us\\d3" }, { 999.4, "39.\\b\\us\\d4" },
    { 999.5, "39.\\b\\us\\d5" }, { 999.6, "39.\\b\\us\\d6" }, { 0., NULL }
  };
  /* the interval is 0.200000003 */
  static const number_t before_zero[] = {
    { -59., MINUS "00\\uh\\d00\\um\\d59.\\b\\us\\d0" }, { -58.8, "58.\\b\\us\\d8" },
    { -58.6, "58.\\b\\us\\d6" }, { -58.4, "58.\\b\\us\\d4" }, { -58.2, "58.\\b\\us\\d2" },
    { -58., "58.\\b\\us\\d0" }, { 0., NULL }
  };
  /* 0.6 / 0.2 is 2.9999999999999996 in double precision */
  static const number_t around_zero[] = {
    { -0.6, MINUS "00\\uh\\d00\\um\\d00.\\b\\us\\d6" }, { -0.4, "00.\\b\\us\\d4" },
    { -0.2, "00.\\b\\us\\d2" }, { 0., "00\\uh\\d00\\um\\d00.\\b\\us\\d0" },
    { 0.2, "00.\\b\\us\\d2" }, { 0.4, "00.\\b\\us\\d4" }, { 0.6, "00.\\b\\us\\d6" }, { 0., NULL }
  };
  /* numbers in single precision are 0.0078 from each other here, so that they tell these labels
   * apart, and the limits are 100000.297 and 100000.898 */
  static const number_t day[] = {
    { 100000.3, "27\\uh\\d46\\um\\d40.\\b\\us\\d3" }, { 100000.4, "40.\\b\\us\\d4" },
    { 100000.5, "40.\\b\\us\\d5" }, { 100000.6, "40.\\b\\us\\d6" },
    { 100000.7, "40.\\b\\us\\d7" }, { 100000.8, "40.\\b\\us\\d8" },
    { 100000.9, "40.\\b\\us\\d9" }, { 0., NULL }
  };
  /* here they are 0.031 from each other, and the limits are 300000.3125 and 300000.8125 */
  static const number_t half_week[] = {
    { 300000.3, "83\\uh\\d20\\um\\d00.\\b\\us\\d3" }, { 300000.4, "00.\\b\\us\\d4" },
    { 300000.5, "00.\\b\\us\\d5" }, { 300000.6, "00.\\b\\us\\d6" },
    { 300000.7, "00.\\b\\us\\d7" }, { 300000.8, "00.\\b\\us\\d8" }, { 0., NULL }
  };
  /* here they are 0.0625 from each other, so that 566831.1 would be on the limit 566831.125, */
  static const number_t week[] = {
    { 566831.6, "157\\uh\\d27\\um\\d11.\\b\\us\\d6" }, { 566831.5, "11.\\b\\us\\d5" },
    { 566831.4, "11.\\b\\us\\d4" }, { 566831.3, "11.\\b\\us\\d3" },
    { 566831.2, "11.\\b\\us\\d2" }, { 0., NULL }
  };
  /* here 0.5, */
  static const number_t month[] = {
    { 4194304., "1165\\uh\\d05\\um\\d04.\\b\\us\\d0" }, { 4194304.2, "04.\\b\\us\\d2" },
    { 4194304.4, "04.\\b\\us\\d4" }, { 4194304.6, "04.\\b\\us\\d6" },
    { 4194304.8, "04.\\b\\us\\d8" }, { 4194305., "05.\\b\\us\\d0" }, { 0., NULL }
  };
  /* here 128, in Unix time, */
  static const number_t year[] = {
    { 1766793600., "00\\uh\\d00\\um\\d00\\us\\d" }, { 1766793602., "02\\us\\d" },
    { 1766793604., "04\\us\\d" }, { 1766793606., "06\\us\\d" }, { 1766793608., "08\\us\\d" },
    { 1766793610., "10\\us\\d" }, { 0., NULL }
  };
  /* and here 512, in modified Julian date, where a second has a number above that of an int */
  static const number_t century[] = {
    { 5184000000., "00\\uh\\d00\\um\\d00\\us\\d" }, { 5184000001., "01\\us\\d" },
    { 5184000002., "02\\us\\d" }, { 5184000003., "03\\us\\d" }, { 5184000004., "04\\us\\d" },
    { 5184000005., "05\\us\\d" }, { 0., NULL }
  };
  /* numbers in single precision are 0.00098 from each other here, and the limits are 10000.00293
   * and 10000.00586 */
  static const number_t thousandths[] = {
    { 10000.003, "02\\uh\\d46\\um\\d40.\\b\\us\\d003" }, { 10000.004, "40.\\b\\us\\d004" },
    { 10000.005, "40.\\b\\us\\d005" }, { 10000.006, "40.\\b\\us\\d006" }, { 0., NULL }
  };
  /* here 0.0078, and they are 70000.3594 and 70000.4375 */
  static const number_t hundredths[] = {
    { 70000.36, "19\\uh\\d26\\um\\d40.\\b\\us\\d36" }, { 70000.38, "40.\\b\\us\\d38" },
    { 70000.4, "40.\\b\\us\\d40" }, { 70000.42, "40.\\b\\us\\d42" },
    { 70000.44, "40.\\b\\us\\d44" }, { 0., NULL }
  };
  /* and both limits are exact, but 100000.12 is not on one of them */
  static const number_t from_a_quarter[] = {
    { 100000.24, "27\\uh\\d46\\um\\d40.\\b\\us\\d24" }, { 100000.22, "40.\\b\\us\\d22" },
    { 100000.2, "40.\\b\\us\\d20" }, { 100000.18, "40.\\b\\us\\d18" },
    { 100000.16, "40.\\b\\us\\d16" }, { 100000.14, "40.\\b\\us\\d14" }, { 0., NULL }
  };
  /* From here on single precision does not have every second. Here the numbers are 8 from each
   * other, and the limits are 75204896 and 75206096, */
  static const number_t five_minutes[] = {
    { 75204900., "20890\\uh\\d15\\um\\d" }, { 75205200., "20\\um\\d" },
    { 75205500., "25\\um\\d" }, { 75205800., "30\\um\\d" }, { 75206100., "35\\um\\d" }, { 0., NULL }
  };
  /* or 75204896 and 75205136, with seconds in the labels, as the axis is shorter, */
  static const number_t half_minutes[] = {
    { 75204900., "20890\\uh\\d15\\um\\d00\\us\\d" }, { 75204930., "30\\us\\d" },
    { 75204960., "16\\um\\d00\\us\\d" }, { 75204990., "30\\us\\d" },
    { 75205020., "17\\um\\d00\\us\\d" }, { 75205050., "30\\us\\d" },
    { 75205080., "18\\um\\d00\\us\\d" }, { 75205110., "30\\us\\d" },
    { 75205140., "19\\um\\d00\\us\\d" }, { 0., NULL }
  };
  /* here 16, and the limits are 176424832 and 176427712, */
  static const number_t six_minutes[] = {
    { 176424840., "49006\\uh\\d54\\um\\d" }, { 176425200., "49007\\uh\\d00\\um\\d" },
    { 176425560., "06\\um\\d" }, { 176425920., "12\\um\\d" }, { 176426280., "18\\um\\d" },
    { 176426640., "24\\um\\d" }, { 176427000., "30\\um\\d" }, { 176427360., "36\\um\\d" },
    { 176427720., "42\\um\\d" }, { 0., NULL }
  };
  /* here 32, and the limits are 495946816 and 495918016, */
  static const number_t hours[] = {
    { 495946800., "137763\\uh\\d" }, { 495943200., "137762\\uh\\d" },
    { 495939600., "137761\\uh\\d" }, { 495936000., "137760\\uh\\d" },
    { 495932400., "137759\\uh\\d" }, { 495928800., "137758\\uh\\d" },
    { 495925200., "137757\\uh\\d" }, { 495921600., "137756\\uh\\d" },
    { 495918000., "137755\\uh\\d" }, { 0., NULL }
  };
  /* and here 256, and the limits are 2200176128 and 2200521728 */
  static const number_t days[] = {
    { 2200176000., "25465\\ud\\d" }, { 2200262400., "25466\\ud\\d" },
    { 2200348800., "25467\\ud\\d" }, { 2200435200., "25468\\ud\\d" },
    { 2200521600., "25469\\ud\\d" }, { 0., NULL }
  };
  /* In double precision the limit 75204896 is what it says, though it is the number in single
   * precision for 75204900 */
  static const number_t before_a_minute[] = {
    { 75204660., "20890\\uh\\d11\\um\\d" }, { 75204720., "12\\um\\d" },
    { 75204780., "13\\um\\d" }, { 75204840., "14\\um\\d" }, { 0., NULL }
  };
  /* and a sixteenth of a second is exact in single precision, but 78956.06 is not that limit */
  static const number_t from_a_sixteenth[] = {
    { 78956.08, "21\\uh\\d55\\um\\d56.\\b\\us\\d08" }, { 78956.1, "56.\\b\\us\\d10" },
    { 78956.12, "56.\\b\\us\\d12" }, { 78956.14, "56.\\b\\us\\d14" },
    { 78956.16, "56.\\b\\us\\d16" }, { 78956.18, "56.\\b\\us\\d18" }, { 0., NULL }
  };
  static const struct
  {
    time_axis_t axis;
    int in_single;
    int without_ticks; /* PGBOX counts them from zero, and an int does not hold their number */
  } axes[] = {
    { { "YH", 0., 0.9, 0., nine_tenths, "00.\\b\\us\\d0", 0., 0 }, 1 },
    { { "YH", 0.4, 1.8, 0., from_four_tenths, "00.\\b\\us\\d4", 0., 0 }, 1 },
    { { "YH", 0.4, 1.8, 0.2, from_four_tenths, "00.\\b\\us\\d4", 0., 0 }, 1 },
    { { "YH", 999., 999.6, 0., to_six_tenths, "39.\\b\\us\\d0", 0., 0 }, 1 },
    { { "YH", -59., -58., 0.2, before_zero, "59.\\b\\us\\d0", 0., 0 }, 1 },
    { { "YH", -0.6, 0.6, 0., around_zero, "00.\\b\\us\\d6", 0., 0 }, 1 },
    { { "YH", 100000.3, 100000.9, 0., day, "40.\\b\\us\\d3", 0., 0 }, 1 },
    { { "YH", 300000.3, 300000.8, 0., half_week, "00.\\b\\us\\d3", 0., 0 }, 1 },
    { { "YH", 566831.625, 566831.125, 0., week, "11.\\b\\us\\d6", 0., 0 }, 1 },
    { { "YH", 4194304., 4194305., 0., month, "04.\\b\\us\\d0", 0., 0 }, 1 },
    { { "YHX", 1766793600., 1766793610., 0., year, "00\\us\\d", 0., 0 }, 0 },
    { { "YHX", 5184000000., 5184000005., 0., century, "00\\us\\d", 0., 0 }, 0, 1 },
    { { "YH", 10000.003, 10000.006, 0., thousandths, "40.\\b\\us\\d003", 0., 0 }, 1 },
    { { "YH", 70000.36, 70000.44, 0.02, hundredths, "40.\\b\\us\\d36", 0., 0 }, 1 },
    { { "YH", 100000.25, 100000.125, 0., from_a_quarter, "40.\\b\\us\\d24", 0., 0 }, 1 },
    { { "YH", 75204900., 75206100., 300., five_minutes, "15\\um\\d", 0., 0 }, 1 },
    { { "YH", 75204900., 75205140., 0., half_minutes, "00\\us\\d", 0., 0 }, 1 },
    { { "YH", 176424840., 176427720., 0., six_minutes, "54\\um\\d", 0., 0 }, 1 },
    { { "YH", 495946800., 495918000., 3600., hours, "137763\\uh\\d", 0., 0 }, 1 },
    { { "H", 2200176000., 2200521600., 86400., days, "25465\\ud\\d", 0., 0 }, 1 },
    { { "YH", 75204656., 75204896., 60., before_a_minute, "11\\um\\d", 0., 0 }, 0 },
    { { "YH", 78956.0625, 78956.1875, 0., from_a_sixteenth, "56.\\b\\us\\d08", 0., 0 }, 0 },
  };
  int style, i, in_double, direction;

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      for (i = 0; i < (int) (sizeof (axes) / sizeof (axes[0])); i++)
        for (in_double = axes[i].in_single ? 0 : 1; in_double < 2; in_double++)
          {
            time_axis_t axis = axes[i].axis;

            axis.in_double = in_double;
            for (direction = 0; direction < 3; direction++)
              CHECK (times_are_right (&axis, direction > 0, direction == 2));
            CHECK (axes[i].without_ticks || time_ticks_are_right (styles[style], &axis));
          }
    }
}

/* Close the page, and return the characters that are drawn on it one after the other, which the
 * caller frees */
static char *
get_characters (void)
{
  giza_drawing_t *list = close_page ();
  char *characters = calloc (1, 1);
  size_t size = 1;
  int i, k;

  for (i = 0; i < list->nsteps; i++)
    for (k = 0; characters && k < list->steps[i].npieces; k++)
      {
        const char *text = list->steps[i].text + list->steps[i].pieces[k].start;

        characters = realloc (characters, size + strlen (text));
        if (characters)
          strcpy (characters + size - 1, text);
        size += strlen (text);
      }
  _giza_drawing_destroy (list);
  return characters;
}

/* Whether the numbers of an axis along x or y are drawn with these characters. A character that
 * the font does not have, such as a minus sign, has the same replacement in them as in other
 * text. */
static int
has_characters (void (*draw_axis) (int vertical, const axis_t *axis), int vertical,
                const axis_t *axis, const char *expected)
{
  char *characters, *wanted;
  int good;

  open_page (vertical, axis);
  start_list ();
  draw_axis (vertical, axis);
  characters = get_characters ();

  open_page (vertical, axis);
  start_list ();
  cpgmtxt ("B", 1., 0.5, 0.5, expected);
  wanted = get_characters ();

  good = characters && wanted && strcmp (characters, wanted) == 0;
  if (!good)
    fprintf (stderr, "%s axis, options %s, from %g to %g: '%s' and not '%s'\n",
             vertical ? "y" : "x", axis->options, axis->first, axis->last,
             characters ? characters : "", wanted ? wanted : "");
  free (characters);
  free (wanted);
  return good;
}

/* The numbers of PGBOX, or of PGTBOX with option Z */
static void
draw_numbers_of_box (int vertical, const axis_t *axis)
{
  draw_box (vertical, axis, axis->options, 0);
}

static void
draw_numbers_of_axis (int vertical, const axis_t *axis)
{
  cpgaxis (axis->options, vertical ? 0. : axis->first, vertical ? axis->first : 0.,
           vertical ? 0. : axis->last, vertical ? axis->last : 0., axis->first, axis->last,
           axis->interval, 0, 0., 0., 0., 0.5, 0.);
}

/* A negative number has a minus sign and not a hyphen, which is shorter in most fonts. The
 * characters are the same in both page styles, which write a superscript differently. */
static void
check_minus_signs (void)
{
  static const struct
  {
    axis_t axis;
    const char *characters;
  } boxes[] = {
    { { "N", -5., 5., 5., NULL }, MINUS "5" "0" "5" },
    { { "N", -0.5, 0.5, 0.5, NULL }, MINUS "0.5" "0" "0.5" },
    { { "N2", -200., 200., 200., NULL }, MINUS "2\u00d7" "102" "0" "2\u00d7" "102" },
    { { "N2", -2.e-5, 2.e-5, 2.e-5, NULL },
      MINUS "2\u00d7" "10" MINUS "5" "0" "2\u00d7" "10" MINUS "5" },
    { { "N", -2.e7, 0., 2.e7, NULL }, MINUS "2\u00d7" "107" "0" },
    { { "NL", -6.1, -2.9, 0., NULL },
      "10" MINUS "6" "10" MINUS "5" "10" MINUS "4" "10" MINUS "3" },
    /* with the numbers between powers of ten */
    { { "NLS", -4.2, -3.6, 0., NULL }, "10" MINUS "4" "2\u00d7" "10" MINUS "4" },
    { { "NL2", 3.9, 7.1, 0., NULL }, "104" "105" "106" "107" }
  };
  static const struct
  {
    axis_t axis;
    const char *characters;
  } times[] = {
    { { "NZYH", -7200., 7200., 7200., NULL }, MINUS "02h" "00h" "02h" },
    { { "NZYHO", -7200., 7200., 7200., NULL }, MINUS "2h" "0h" "2h" },
    /* only a label with the first field has a sign. The zero has it if the time gets negative
     * there. */
    { { "NZYH", 1800., -1800., 1800., NULL }, "00h30m" MINUS "00h00m" "30m" },
    { { "NZYH", -0.5, 0.5, 0.5, NULL }, MINUS "00h00m00.s5" "00h00m00.s0" "00.s5" },
    { { "NZH", -172800., 172800., 172800., NULL }, MINUS "2d" "0d" "2d" },
    { { "NZH", -172800., -86400., 43200., NULL }, MINUS "2d00h" MINUS "1d00h" "12h" },
    { { "NZYH", 0., 14400., 7200., NULL }, "00h" "02h" "04h" }
  };
  int style, vertical, i;

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      for (vertical = 0; vertical < 2; vertical++)
        {
          for (i = 0; i < (int) (sizeof (boxes) / sizeof (boxes[0])); i++)
            {
              CHECK (has_characters (draw_numbers_of_box, vertical, &boxes[i].axis,
                                     boxes[i].characters));
              CHECK (has_characters (draw_numbers_of_axis, vertical, &boxes[i].axis,
                                     boxes[i].characters));
            }
          for (i = 0; i < (int) (sizeof (times) / sizeof (times[0])); i++)
            CHECK (has_characters (draw_numbers_of_box, vertical, &times[i].axis,
                                   times[i].characters));
        }
    }
}

/* A minus sign is longer than a hyphen, which stays if the array is too small */
static void
check_room_for_signs (void)
{
  static const struct
  {
    const char *label;
    int size; /* of the array */
    const char *expected;
  } labels[] = {
    { "-10", 4, "-10" }, { "-10", 5, "-10" }, { "-10", 6, MINUS "10" },
    { "-1.2\\x10\\u-5\\d", 18, MINUS "1.2\\x10\\u-5\\d" },
    { "-1.2\\x10\\u-5\\d", 19, MINUS "1.2\\x10\\u" MINUS "5\\d" },
    { "10^{-5}", 100, "10^{" MINUS "5}" }, { "-", 4, MINUS }, { "10", 100, "10" }, { "", 1, "" }
  };
  int i;

  for (i = 0; i < (int) (sizeof (labels) / sizeof (labels[0])); i++)
    {
      char *label = malloc ((size_t) labels[i].size);

      CHECK (label != NULL);
      if (!label)
        return;
      strcpy (label, labels[i].label);
      _giza_put_minus_signs (label, labels[i].size);
      CHECK (strcmp (label, labels[i].expected) == 0);
      free (label);
    }
}

/* Upright labels of PGTBOX at the right are as far from the frame as the first label is long,
 * with a minus sign if another label has one, as they end at the same place */
static void
check_longest_time (void)
{
  static const axis_t axis = { "Z", 3600., -3600., 3600., NULL };
  static const struct { double place; const char *text; } labels[] = {
    { 0., "01\\uh\\d" }, { 0.5, MINUS "00\\uh\\d" }, { 1., MINUS "01\\uh\\d" }
  };
  giza_drawing_t *lists[2];
  float length, width, height;
  int style, i;

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      open_page (1, &axis);
      start_list ();
      draw_box (1, &axis, "MZYHV", 0);
      lists[0] = close_page ();

      open_page (1, &axis);
      start_list ();
      cpglen (0, " " MINUS "01\\uh\\d", &length, &height);
      cpgqcs (0, &width, &height);
      for (i = 0; i < 3; i++)
        cpgmtxt ("RV", length / width, labels[i].place, 1., labels[i].text);
      lists[1] = close_page ();

      CHECK (same_texts (lists[0], lists[1]));
      _giza_drawing_destroy (lists[0]);
      _giza_drawing_destroy (lists[1]);
    }
}

/* The list of a box of PGTBOX with an interval and a number of parts of it on both axes, of
 * which one goes from first to last and the other back */
static giza_drawing_t *
draw_time_box (double first, double last, double interval, int nsub)
{
  CHECK (cpgopen ("a.png/PNG") > 0);
  cpgsvp (0.2, 0.8, 0.2, 0.8);
  cpgswin (first, last, last, first);
  start_list ();
  cpgtbox ("BCTSNZYH", interval, nsub, "BCTSNZYDV", interval, nsub);
  return close_page ();
}

/* Whether the box with an interval and a number of parts of it is the one with 0 and another
 * number, for which PGTBOX chooses the interval */
static int
is_chosen (double first, double last, double interval, int nsub, int other_nsub)
{
  giza_drawing_t *list = draw_time_box (first, last, interval, nsub);
  giza_drawing_t *chosen = draw_time_box (first, last, 0., other_nsub);
  int step, same = chosen->nsteps > 10 && list->nsteps == chosen->nsteps;

  for (step = 0; same && step < list->nsteps; step++)
    same = _giza_same_step (&list->steps[step], &chosen->steps[step]);
  if (!same)
    fprintf (stderr, "%g to %g is not the same with an interval of %g\n", first, last, interval);
  _giza_drawing_destroy (list);
  _giza_drawing_destroy (chosen);
  return same;
}

/* If an interval is not shorter than the axis, or shorter than a millisecond, PGTBOX chooses
 * one, and the number of its parts if that is 0. The numbers are compared in single precision,
 * in which 1.1 - 0.1 is 1, and an axis from 0.1 to 300.1 has 5 minutes. */
static void
check_choice (void)
{
  static const struct { double first, last, interval; } wrong[] = {
    { -4., 20., 24. }, { -4., 20., -24. }, { -4., 20., 30. }, { -4., 20., 1.e6 },
    { -4., 20., 0.0005 }, { -4., 20., -0.0005 },
    { 0.1, 1.1, 1. }, { 0.7, 2.7, 2. }, { 1.1, 0.1, 1. }
  };
  giza_drawing_t *list;
  int style, i;

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      for (i = 0; i < (int) (sizeof (wrong) / sizeof (wrong[0])); i++)
        {
          CHECK (is_chosen (wrong[i].first, wrong[i].last, wrong[i].interval, 0, 0));
          CHECK (is_chosen (wrong[i].first, wrong[i].last, wrong[i].interval, 3, 3));
        }
      CHECK (is_chosen (0.1, 300.1, 30., 3, 0));
      CHECK (is_chosen (0.3, 18000.3, 1800., 3, 0));

      /* an axis of a millisecond is long enough for labels */
      list = draw_time_box (0.0001, 0.0011, 0., 0);
      for (i = 0; i < list->nsteps && list->steps[i].kind != GIZA_STEP_TEXT; i++)
        ;
      CHECK (i < list->nsteps);
      _giza_drawing_destroy (list);

      /* this one is longer than the largest number in single precision */
      list = draw_time_box (-3.e38, 3.e38, 0., 0);
      CHECK (list->nsteps > 0);
      _giza_drawing_destroy (list);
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
  check_ends ();
  check_lines ();
  check_narrow_windows ();
  check_automatic_interval ();
  check_times ();
  check_decimal_limits ();
  check_minus_signs ();
  check_room_for_signs ();
  check_longest_time ();
  check_choice ();
  return failures != 0;
}
