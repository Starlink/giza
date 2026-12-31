/* giza - a scientific plotting library built on cairo
 *
 * The position of the pen in PGPLOT's interface. Every routine that draws leaves the pen
 * somewhere, PGQPOS returns that place and PGDRAW goes on from there. The places are those of
 * PGPLOT's own routines, which the names of files refer to.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-tick-private.h"

#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-pen-position.dir"

/* The window and the viewport */
#define XMAX 10.f
#define YMAX 8.f
#define VP_LOW 0.2f
#define VP_HIGH 0.8f

/* Where the pen is before each routine */
#define XSTART 1.5f
#define YSTART 6.5f

/* A place that is not checked */
#define ANY NAN

typedef struct
{
  float x, y;
} place_t;

/* Draws something, and returns the world coordinates where PGPLOT leaves the pen */
typedef place_t (*routine_t) (void);

typedef struct
{
  const char *name;
  routine_t draw;
} case_t;

static const case_t *current;   /* what is checked */
static const char *device;

static place_t
place (double x, double y)
{
  const place_t p = { (float) x, (float) y };

  return p;
}

static place_t
start (void)
{
  return place (XSTART, YSTART);
}

static int
is_pgplot_page (void)
{
  return Dev[id].page.units_per_inch > 0.;
}

/* The size of the current panel, from the edges of the surface */
static void
get_page (float *width, float *height)
{
  float x1, y1;

  cpgqvsz (3, &x1, width, &y1, height);
}

/* A place on the current panel, in fractions of its size, in world coordinates */
static place_t
from_page (double x, double y)
{
  float v1, v2, v3, v4, w1, w2, w3, w4;

  cpgqvp (0, &v1, &v2, &v3, &v4);
  cpgqwin (&w1, &w2, &w3, &w4);
  return place (w1 + (x - v1) / (v2 - v1) * ((double) w2 - w1),
                w3 + (y - v3) / (v4 - v3) * ((double) w4 - w3));
}

/* World coordinates as fractions of the size of the current panel */
static place_t
on_page (place_t p)
{
  float v1, v2, v3, v4, w1, w2, w3, w4;

  cpgqvp (0, &v1, &v2, &v3, &v4);
  cpgqwin (&w1, &w2, &w3, &w4);
  return place (v1 + (p.x - w1) / (w2 - w1) * ((double) v2 - v1),
                v3 + (p.y - w3) / (w4 - w3) * ((double) v4 - v3));
}

/* The length of a text along both axes, and the size of characters */
static place_t
length_of (const char *text)
{
  place_t length;

  cpglen (4, text, &length.x, &length.y);
  return length;
}

static place_t
character_size (void)
{
  place_t size;

  cpgqcs (4, &size.x, &size.y);
  return size;
}

/* The length of a major tick of PGBOX along both axes */
static place_t
tick_length (void)
{
  const place_t size = character_size ();
  double unused, height;

  giza_get_character_size (GIZA_UNITS_DEVICE, &unused, &height);
  return place (_giza_major_tick_length () / height * size.x,
                _giza_major_tick_length () / height * size.y);
}

/* pgmove.f, pgdraw.f */
static place_t
move (void)
{
  cpgmove (2.f, 3.f);
  return place (2., 3.);
}

static place_t
move_and_draw (void)
{
  cpgmove (2.f, 3.f);
  cpgdraw (4.f, 5.f);
  cpgdraw (7.f, 4.5f);
  return place (7., 4.5);
}

/* pgline.f: the last point */
static place_t
line (void)
{
  const float x[3] = { 1.f, 3.f, 6.f }, y[3] = { 1.f, 4.f, 2.f };

  cpgline (3, x, y);
  return place (6., 2.);
}

static place_t
line_to_outside (void)
{
  const float x[2] = { 1.f, 11.f }, y[2] = { 1.f, 9.f };

  cpgline (2, x, y);
  return place (11., 9.);
}

static place_t
line_of_one_point (void)
{
  const float x[1] = { 5.f }, y[1] = { 5.f };

  cpgline (1, x, y);
  return start ();
}

/* grtext.f: the end of the text on its baseline */
static place_t
text (void)
{
  cpgtext (2.f, 3.f, "abc");
  return place (2. + length_of ("abc").x, 3.);
}

static place_t
text_upwards (void)
{
  cpgptxt (2.f, 3.f, 90.f, 0.f, "abc");
  return place (2., 3. + length_of ("abc").y);
}

static place_t
text_to_the_right (void)
{
  cpgptxt (8.f, 6.f, 0.f, 1.f, "abc");
  return place (8., 6.);
}

static place_t
slanted_text (void)
{
  cpgptxt (5.f, 4.f, 30.f, 1.f, "abc def");
  return place (5., 4.);
}

static place_t
text_and_superscript (void)
{
  cpgptxt (5.f, 4.f, 30.f, 1.f, "x\\u2");
  return place (5., 4.);
}

static place_t
text_with_background (void)
{
  cpgstbg (0);
  cpgptxt (5.f, 4.f, 0.f, 1.f, "abc");
  cpgstbg (-1);
  return place (5., 4.);
}

/* The height of text that is so many characters above the viewport. On Giza's own page it is half
 * a character lower. */
static double
above (double characters)
{
  return YMAX + (characters - (is_pgplot_page () ? 0. : 0.5)) * character_size ().y;
}

/* pgptxt.f, pgmtxt.f: nothing is drawn */
static place_t
blank_text (void)
{
  cpgtext (2.f, 3.f, " ");
  cpgstbg (0);
  cpgtext (2.f, 3.f, "");
  cpgstbg (-1);
  cpgmtxt ("T", 1.f, 0.5f, 0.5f, " ");
  return start ();
}

static place_t
margin_text (void)
{
  cpgmtxt ("T", 1.f, 0.7f, 1.f, "title");
  return place (7., above (1.));
}

/* pglab.f: at the top, below, and at the left */
static place_t
labels (void)
{
  cpglab ("x axis", "y axis", "title");
  return place (ANY, 0.5 * YMAX + 0.5 * length_of ("y axis").y);
}

static place_t
two_labels (void)
{
  cpglab ("x axis", "", "title");
  return place (0.5 * XMAX + 0.5 * length_of ("x axis").x, -3.2 * character_size ().y
                + (is_pgplot_page () ? 0. : 0.2 * character_size ().y));
}

static place_t
one_label (void)
{
  cpglab ("", " ", "title");
  return place (0.5 * XMAX + 0.5 * length_of ("title").x, above (2.));
}

/* psdriv.f draws the first 32 symbols by itself, and grmker.f then leaves the pen where it was.
 * PDF and SVG files are like those of PostScript. */
static int
draws_symbols (void)
{
  return strstr (device, "/PNG") == NULL;
}

/* grmker.f and grdot1.f: the last point, also if it is not drawn as it is outside */
static place_t
points_with (int symbol)
{
  const float x[3] = { 2.f, 5.f, 4.f }, y[3] = { 2.f, 3.f, 5.f };

  cpgpt (3, x, y, symbol);
  return symbol >= 0 && symbol < 32 && draws_symbols () ? start () : place (4., 5.);
}

static place_t
points (void)
{
  return points_with (4);
}

static place_t
filled_points (void)
{
  return points_with (17);
}

static place_t
dots (void)
{
  return points_with (-1);
}

static place_t
polygons (void)
{
  return points_with (-4);
}

static place_t
letters (void)
{
  return points_with ('A');
}

static place_t
point_outside (void)
{
  cpgpt1 (12.f, 3.f, 2);
  return draws_symbols () ? start () : place (12., 3.);
}

static place_t
no_points (void)
{
  const float x[1] = { 2.f }, y[1] = { 2.f };

  cpgpt (0, x, y, 2);
  return start ();
}

/* pgpnts.f: the last point has the first symbol, as it has none of its own. Where the driver draws
 * that one, the pen is at the second point. */
static place_t
different_points (void)
{
  const float x[3] = { 2.f, 5.f, 4.f }, y[3] = { 2.f, 3.f, 5.f };
  const int symbols[2] = { 3, 2281 };

  cpgpnts (3, x, y, symbols, 2);
  return draws_symbols () ? place (5., 3.) : place (4., 5.);
}

/* pgrect.f: the first corner. With hatching it is where the last line of pghtch.f ends:
 * the lines are at multiples of their distance from the origin of the window. */
static place_t
rectangle (void)
{
  cpgrect (6.f, 3.f, 5.f, 2.f);
  return place (6., 5.);
}

static place_t
hollow_rectangle (void)
{
  cpgsfs (2);
  return rectangle ();
}

/* The distance between lines along both axes, for a spacing of 1 */
static place_t
hatch_distance (void)
{
  float width, height, v1, v2, v3, v4;
  double distance;

  get_page (&width, &height);
  cpgqvp (3, &v1, &v2, &v3, &v4);
  distance = 0.01 * fmin (width, height);
  return place (distance / (v2 - v1) * XMAX, distance / (v4 - v3) * YMAX);
}

static place_t
hatched_rectangle (void)
{
  const double distance = 5. * hatch_distance ().y;

  cpgsfs (3);
  cpgshs (0.f, 5.f, 0.f);
  cpgrect (3.f, 6.f, 2.f, 5.f);
  return place (3., floor (5. / distance) * distance);
}

static place_t
crosshatched_rectangle (void)
{
  const double distance = 5. * hatch_distance ().x;

  cpgsfs (4);
  cpgshs (0.f, 5.f, 0.f);
  cpgrect (3.f, 6.f, 2.f, 5.f);
  return place (ceil (3. / distance) * distance, 2.);
}

/* pgpoly.f: the first point, whatever the fill style is */
static place_t
polygon_with (int fill)
{
  const float x[4] = { 3.f, 6.f, 7.f, 2.f }, y[4] = { 2.f, 1.f, 5.f, 4.f };

  cpgsfs (fill);
  cpgpoly (4, x, y);
  return place (3., 2.);
}

static place_t
polygon (void)
{
  return polygon_with (1);
}

static place_t
hollow_polygon (void)
{
  return polygon_with (2);
}

static place_t
hatched_polygon (void)
{
  return polygon_with (3);
}

/* pgcirc.f: the first point, which is not at an angle of 0. The circle has 72 points, or as
 * many as its radius has units if that is less, but not less than 8. */
static place_t
circle_with (double radius, double angle)
{
  cpgcirc (5.f, 4.f, (float) radius);
  return place (5. + radius * cos (angle / 57.3), 4. + radius * sin (angle / 57.3));
}

/* The radius of a circle that has so many units along the axis on which it has more */
static double
radius_of (double units)
{
  float v1, v2, v3, v4;

  cpgqvp (3, &v1, &v2, &v3, &v4);
  return units / fmax ((v2 - v1) / XMAX, (v4 - v3) / YMAX);
}

static place_t
circle (void)
{
  return circle_with (radius_of (75.), 5.);
}

static place_t
hollow_circle (void)
{
  cpgsfs (2);
  return circle_with (radius_of (75.), 5.);
}

static place_t
small_circle (void)
{
  return circle_with (radius_of (20.), 360. / 20.);
}

static place_t
tiny_circle (void)
{
  return circle_with (radius_of (4.), 45.);
}

/* pgcirc.f gives one with a negative radius 8 points, the first of which is on the other side */
static place_t
negative_circle (void)
{
  return circle_with (-radius_of (75.), 45.);
}

/* pgarro.f: the head */
static place_t
arrow (void)
{
  cpgarro (2.f, 2.f, 6.f, 5.f);
  return place (6., 5.);
}

static place_t
arrow_without_length (void)
{
  cpgarro (6.f, 5.f, 6.f, 5.f);
  return place (6., 5.);
}

static place_t
vectors (void)
{
  const float a[4] = { 1.f, 1.f, 1.f, 1.f }, b[4] = { 0.f, 0.5f, 1.f, 0.5f };
  const float tr[6] = { 0.f, 2.f, 0.f, 0.f, 0.f, 2.f };

  cpgvect (a, b, 2, 2, 1, 2, 1, 2, 1.f, 1, tr, -1.f);
  return place (5., 4.5);
}

/* pgerrb.f, pgerrx.f and pgerry.f: from the lower to the upper end, and then along the
 * terminal there */
static place_t
error_bar (int direction, float terminal)
{
  const float x[2] = { 2.f, 5.f }, y[2] = { 3.f, 4.f }, e[2] = { 1.f, 1.5f };
  float xend = 5.f, yend = 4.f;

  cpgerrb (direction, 2, x, y, e, terminal);
  if (direction % 2 == 1)
    xend += direction == 3 ? -1.5f : 1.5f;
  else
    yend += direction == 4 ? -1.5f : 1.5f;
  if (terminal > 0.f)
    return direction % 2 == 1 ? place (xend, ANY) : place (ANY, yend);
  return place (xend, yend);
}

static place_t
error_bar_1 (void)
{
  return error_bar (1, 0.f);
}

static place_t
error_bar_2 (void)
{
  return error_bar (2, 0.f);
}

static place_t
error_bar_3 (void)
{
  return error_bar (3, 0.f);
}

static place_t
error_bar_4 (void)
{
  return error_bar (4, 0.f);
}

static place_t
error_bar_5 (void)
{
  return error_bar (5, 0.f);
}

static place_t
error_bar_6 (void)
{
  return error_bar (6, 0.f);
}

static place_t
error_bar_with_ends (void)
{
  return error_bar (5, 1.f);
}

static place_t
single_error_bar (void)
{
  cpgerr1 (6, 5.f, 4.f, 1.f, 0.f);
  return place (5., 5.);
}

static place_t
error_bars_x (void)
{
  const float x1[2] = { 2.f, 3.f }, x2[2] = { 5.f, 6.f }, y[2] = { 3.f, 4.f };

  cpgerrx (2, x1, x2, y, 0.f);
  return place (6., 4.);
}

static place_t
error_bars_y (void)
{
  const float x[2] = { 5.f, 6.f }, y1[2] = { 3.f, 2.f }, y2[2] = { 4.f, 5.f };

  cpgerry (2, x, y1, y2, 0.f);
  return place (6., 5.);
}

/* pgbin.f, pghist.f */
static const float data_x[4] = { 1.f, 2.f, 3.f, 4.f }, data_y[4] = { 3.f, 5.f, 2.f, 4.f };

static place_t
bins (void)
{
  cpgbin (4, data_x, data_y, 1);
  return place (4.5, 4.);
}

static place_t
histogram (int flag, int fill)
{
  const float data[5] = { 1.f, 1.5f, 3.f, 3.f, 5.f };

  /* four bins from 0 to 8 with 2, 2, 1 and no values */
  cpgsfs (fill);
  cpghist (5, data, 0.f, 8.f, 4, flag);
  return place (8., 0.);
}

static place_t
histogram_of_lines (void)
{
  return histogram (1, 1);
}

static place_t
histogram_of_areas (void)
{
  histogram (3, 1);
  return place (4., 0.);
}

static place_t
histogram_of_tops (void)
{
  return histogram (5, 2);
}

/* the even options call PGENV first, which leaves the pen elsewhere */
static place_t
histogram_of_lines_on_page (void)
{
  cpgask (0);
  return histogram (0, 1);
}

static place_t
histogram_of_areas_on_page (void)
{
  cpgask (0);
  histogram (2, 1);
  return place (4., 0.);
}

static place_t
histogram_of_tops_on_page (void)
{
  cpgask (0);
  return histogram (4, 1);
}

/* pgbox.f: the frame, then the grid, ticks and numbers of the x axis, and those of the y axis.
 * Ticks begin at the lower side, and end at the top or right one. */
static place_t
frame (void)
{
  cpgbox ("BC", 0.f, 0, "BC", 0.f, 0);
  return place (0., 0.);
}

static place_t
frame_without_left (void)
{
  cpgbox ("BC", 0.f, 0, "C", 0.f, 0);
  return place (0., YMAX);
}

static place_t
no_box (void)
{
  float x[4], y[4];

  cpgqtxt (2.f, 3.f, 0.f, 0.f, "abc", x, y);
  cpgbox ("", 0.f, 0, "", 0.f, 0);
  return start ();
}

static place_t
box_with_axes (void)
{
  cpgswin (-5.f, 5.f, -4.f, 4.f);
  cpgbox ("ABC", 0.f, 0, "ABC", 0.f, 0);
  return place (0., 4.);
}

static place_t
box_with_ticks (void)
{
  cpgbox ("BCST", 2.f, 2, "BCST", 2.f, 2);
  return place (XMAX, YMAX);
}

static place_t
box_with_x_ticks (void)
{
  cpgbox ("BCST", 4.f, 4, "BC", 0.f, 0);
  return place (10., YMAX);
}

static place_t
box_with_lower_ticks (void)
{
  cpgbox ("BST", 4.f, 4, "BC", 0.f, 0);
  return place (10., 0.5 * tick_length ().y);
}

static place_t
box_with_left_ticks (void)
{
  cpgbox ("BC", 0.f, 0, "BCST", 0.f, 0);
  cpgbox ("BC", 0.f, 0, "BIT", 4.f, 0);
  return place (-tick_length ().x, 8.);
}

static place_t
box_with_grid (void)
{
  cpgbox ("BCGT", 4.f, 0, "", 0.f, 0);
  cpgbox ("GT", 4.f, 0, "", 0.f, 0);
  return place (8., YMAX);
}

static place_t
box_with_ticks_on_axes (void)
{
  cpgswin (-5.f, 5.f, -4.f, 4.f);
  cpgbox ("AST", 2.f, 2, "AST", 2.f, 2);
  return place (tick_length ().x, 4.);
}

static place_t
box_with_numbers (void)
{
  cpgbox ("BCNST", 2.f, 2, "BCNST", 2.f, 2);
  return place (-0.7 * character_size ().x, 8. + 0.5 * length_of ("8").y);
}

static place_t
box_with_x_numbers (void)
{
  cpgbox ("BCNST", 2.f, 2, "BC", 0.f, 0);
  return place (10. + 0.5 * length_of ("10").x, -1.2 * character_size ().y);
}

static place_t
box_with_upright_numbers (void)
{
  cpgbox ("BC", 0.f, 0, "BCMSTV", 2.f, 2);
  return place (10. + 0.7 * character_size ().x + length_of ("8").x, ANY);
}

static place_t
reversed_box (void)
{
  cpgswin (10.f, 1.f, 8.f, 1.f);
  cpgbox ("BCNST", 2.f, 2, "BCST", 2.f, 2);
  return place (1., 1.);
}

static place_t
reversed_box_with_numbers (void)
{
  cpgswin (10.f, 1.f, 8.f, 1.f);
  cpgbox ("BCNST", 2.f, 2, "BC", 0.f, 0);
  /* the text goes to lower values */
  return place (2. - 0.5 * length_of ("2").x, ANY);
}

static place_t
logarithmic_box (void)
{
  cpgswin (0.f, 2.5f, 0.f, 3.8f);
  cpgbox ("BCLST", 0.f, 0, "BCLST", 0.f, 0);
  return place (2.5, 3. + log10 (6.));
}

/* within a power of ten the ticks go on from 2 to 9 also if the window is reversed */
static place_t
reversed_logarithmic_box (void)
{
  cpgswin (2.5f, 0.f, 3.8f, 0.2f);
  cpgbox ("BCLST", 0.f, 0, "BCLST", 0.f, 0);
  return place (0., log10 (9.));
}

static place_t
reversed_logarithmic_box_to_a_power (void)
{
  cpgswin (2.5f, 0.f, 3.8f, 1.f);
  cpgbox ("BCLST", 0.f, 0, "BCLST", 0.f, 0);
  return place (0., 1.);
}

/* pgenv.f, pgwedg.f */
static place_t
environment (void)
{
  cpgask (0);
  cpgenv (1.f, 9.f, 2.f, 7.f, 0, -1);
  return place (1., 2.);
}

static place_t
wedge (void)
{
  cpgwedg ("BI", 1.f, 3.f, 0.f, 1.f, "units");
  return place (XMAX, ANY);
}

/* pgtick.f, pgaxis.f and pgaxlg.f: each tick and then its number, by increasing values */
static place_t
tick (void)
{
  cpgtick (2.f, 2.f, 8.f, 2.f, 0.5f, 1.f, 1.f, 1.f, 0.f, "");
  return place (5., 2. + character_size ().y);
}

static place_t
tick_with_number (void)
{
  cpgtick (2.f, 2.f, 8.f, 2.f, 0.5f, 1.f, 1.f, 1.f, 0.f, "abc");
  return place (5. + 0.5 * length_of ("abc").x, 2. - 2. * character_size ().y);
}

static place_t
axis (void)
{
  cpgaxis ("N", 2.f, 2.f, 8.f, 2.f, 0.f, 10.f, 2.f, 2, 0.5f, 0.2f, 0.5f, 0.5f, 0.f);
  return place (8. + 0.5 * length_of ("10").x, 2. - 1.5 * character_size ().y);
}

static place_t
axis_to_minor_tick (void)
{
  cpgaxis ("N", 2.f, 2.f, 8.f, 2.f, 0.f, 9.f, 2.f, 2, 0.5f, 0.2f, 0.5f, 0.5f, 0.f);
  return place (8., 2. + 0.25 * character_size ().y);
}

static place_t
logarithmic_axis (void)
{
  cpgaxis ("NL", 2.f, 2.f, 8.f, 2.f, 0.f, 2.f, 1.f, 1, 0.5f, 0.2f, 0.5f, 0.5f, 0.f);
  return place (2. + 6. * (1. + log10 (9.)) / 2., 2. + 0.25 * character_size ().y);
}

static place_t
logarithmic_axis_to_number (void)
{
  cpgaxis ("NL", 2.f, 2.f, 8.f, 2.f, 0.f, 1.75f, 1.f, 1, 0.5f, 0.2f, 0.5f, 0.5f, 0.f);
  return place (2. + 6. * (1. + log10 (5.)) / 1.75 + 0.5 * length_of ("50").x,
                2. - 1.5 * character_size ().y);
}

/* pgconf.f: the first point of the last cell with something in it, from its upper left
 * corner. All of these cells are filled in the first one, and in the second one the last cell
 * from halfway down its left side. */
static place_t
filled_contour (void)
{
  const float a[9] = { 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f };
  const float tr[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };

  cpgconf (a, 3, 3, 1, 3, 1, 3, 0.f, 2.f, tr);
  return place (2., 3.);
}

static place_t
filled_part_of_cell (void)
{
  const float a[4] = { 1.f, 1.f, 5.f, 5.f };
  const float tr[6] = { 0.f, 2.f, 0.f, 0.f, 0.f, 2.f };

  cpgconf (a, 2, 2, 1, 2, 1, 2, 0.f, 3.f, tr);
  return place (2., 3.);
}

/* pgcl.f: the pen follows the contour also where its label is */
static place_t
labelled_contour (void)
{
  const float a[4] = { 0.f, 2.f, 0.f, 2.f };
  const float tr[6] = { -4.f, 6.f, 0.f, -4.f, 0.f, 6.f };

  cpgconl (a, 2, 2, 1, 2, 1, 2, 1.f, tr, "abc", 1, 1);
  return place (5., ANY);
}

/* Routines that do not move the pen on the page */
static place_t
after_viewport (void)
{
  const place_t before = on_page (start ());

  cpgsvp (0.15f, 0.7f, 0.3f, 0.9f);
  return from_page (before.x, before.y);
}

static place_t
after_standard_viewport (void)
{
  const place_t before = on_page (start ());

  cpgvstd ();
  return from_page (before.x, before.y);
}

static place_t
after_window (void)
{
  const place_t before = on_page (start ());

  cpgswin (-3.f, 9.5f, 9.f, -1.f);
  return from_page (before.x, before.y);
}

static place_t
after_adjusted_window (void)
{
  const place_t before = on_page (start ());

  cpgwnad (0.f, 10.f, 0.f, 9.f);
  return from_page (before.x, before.y);
}

static place_t
line_and_viewport (void)
{
  const place_t before = on_page (line ());

  cpgsvp (0.15f, 0.7f, 0.3f, 0.9f);
  return from_page (before.x, before.y);
}

static place_t
after_page (void)
{
  cpgask (0);
  cpgpage ();
  return start ();
}

static place_t
line_and_page (void)
{
  const place_t end = line ();

  cpgask (0);
  cpgpage ();
  return end;
}

/* the panels are at the left and at the right, and the pen is in the right one */
static place_t
after_panel (void)
{
  place_t before;

  cpgask (0);
  cpgsubp (2, 1);
  cpgpanl (2, 1);
  before = on_page (line ());
  cpgpanl (1, 1);
  return from_page (before.x + 1., before.y);
}

static place_t
after_settings (void)
{
  float x[4], y[4], length;

  line ();
  cpgsave ();
  cpgsci (2);
  cpgsch (2.f);
  cpgsls (2);
  cpgslw (3);
  cpgscf (2);
  cpgsclp (0);
  cpgqtxt (3.f, 3.f, 0.f, 0.f, "abc", x, y);
  cpglen (4, "abc", &length, &length);
  cpgunsa ();
  return place (6., 2.);
}

static place_t
after_images (void)
{
  const float a[4] = { 0.f, 1.f, 2.f, 3.f }, tr[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };
  const int indices[4] = { 1, 2, 3, 4 };

  line ();
  cpggray (a, 2, 2, 1, 2, 1, 2, 3.f, 0.f, tr);
  cpgimag (a, 2, 2, 1, 2, 1, 2, 3.f, 0.f, tr);
  cpgpixl (indices, 2, 2, 1, 2, 1, 2, 5.f, 7.f, 5.f, 7.f);
  return place (6., 2.);
}

static place_t
after_flush (void)
{
  cpgbbuf ();
  line ();
  cpgebuf ();
  cpgupdt ();
  return place (6., 2.);
}

/* a line that is clipped, and then the pen without clipping */
static place_t
after_clipping (void)
{
  const place_t end = line_to_outside ();

  cpgsclp (0);
  return end;
}

static place_t
after_other_device (void)
{
  int this_one, other;
  const float x[2] = { 1.f, 2.f }, y[2] = { 3.f, 7.f };

  line ();
  cpgqid (&this_one);
  other = cpgopen ("other.svg/SVG");
  CHECK (other > 0);
  cpgswin (0.f, 10.f, 0.f, 10.f);
  cpgline (2, x, y);
  cpgslct (this_one);
  cpgupdt ();
  cpgslct (other);
  cpgdraw (5.f, 5.f);
  cpgclos ();
  cpgslct (this_one);
  return place (6., 2.);
}

/* pgeras.f: the lower left corner of the panel */
static place_t
erase (void)
{
  cpgeras ();
  return from_page (0., 0.);
}

static place_t
erase_panel (void)
{
  cpgask (0);
  cpgsubp (2, 2);
  cpgpanl (2, 1);
  cpgeras ();
  return from_page (0., 0.);
}

static const case_t cases[] = {
  { "PGMOVE", move },
  { "PGMOVE and PGDRAW", move_and_draw },
  { "PGLINE", line },
  { "PGLINE to a place outside", line_to_outside },
  { "PGLINE with one point", line_of_one_point },
  { "PGTEXT", text },
  { "PGPTXT upwards", text_upwards },
  { "PGPTXT to the right", text_to_the_right },
  { "PGPTXT at an angle", slanted_text },
  { "PGPTXT with a superscript", text_and_superscript },
  { "PGPTXT with a background", text_with_background },
  { "PGTEXT with nothing", blank_text },
  { "PGMTXT", margin_text },
  { "PGLAB", labels },
  { "PGLAB with two labels", two_labels },
  { "PGLAB with a title", one_label },
  { "PGPT", points },
  { "PGPT, filled symbols", filled_points },
  { "PGPT, dots", dots },
  { "PGPT, polygons", polygons },
  { "PGPT, letters", letters },
  { "PGPT1 outside", point_outside },
  { "PGPT without points", no_points },
  { "PGPNTS", different_points },
  { "PGRECT", rectangle },
  { "PGRECT, hollow", hollow_rectangle },
  { "PGRECT, hatched", hatched_rectangle },
  { "PGRECT, crosshatched", crosshatched_rectangle },
  { "PGPOLY", polygon },
  { "PGPOLY, hollow", hollow_polygon },
  { "PGPOLY, hatched", hatched_polygon },
  { "PGCIRC", circle },
  { "PGCIRC, hollow", hollow_circle },
  { "PGCIRC, small", small_circle },
  { "PGCIRC, tiny", tiny_circle },
  { "PGCIRC, negative", negative_circle },
  { "PGARRO", arrow },
  { "PGARRO without length", arrow_without_length },
  { "PGVECT", vectors },
  { "PGERRB 1", error_bar_1 },
  { "PGERRB 2", error_bar_2 },
  { "PGERRB 3", error_bar_3 },
  { "PGERRB 4", error_bar_4 },
  { "PGERRB 5", error_bar_5 },
  { "PGERRB 6", error_bar_6 },
  { "PGERRB with terminals", error_bar_with_ends },
  { "PGERR1", single_error_bar },
  { "PGERRX", error_bars_x },
  { "PGERRY", error_bars_y },
  { "PGBIN", bins },
  { "PGHIST 0", histogram_of_lines_on_page },
  { "PGHIST 1", histogram_of_lines },
  { "PGHIST 2", histogram_of_areas_on_page },
  { "PGHIST 3", histogram_of_areas },
  { "PGHIST 4", histogram_of_tops_on_page },
  { "PGHIST 5", histogram_of_tops },
  { "PGBOX, frame", frame },
  { "PGBOX, three sides", frame_without_left },
  { "PGBOX with nothing", no_box },
  { "PGBOX, axes", box_with_axes },
  { "PGBOX, ticks", box_with_ticks },
  { "PGBOX, ticks of x", box_with_x_ticks },
  { "PGBOX, ticks at the bottom", box_with_lower_ticks },
  { "PGBOX, ticks at the left", box_with_left_ticks },
  { "PGBOX, grid", box_with_grid },
  { "PGBOX, ticks on axes", box_with_ticks_on_axes },
  { "PGBOX, numbers", box_with_numbers },
  { "PGBOX, numbers of x", box_with_x_numbers },
  { "PGBOX, upright numbers", box_with_upright_numbers },
  { "PGBOX, reversed", reversed_box },
  { "PGBOX, reversed with numbers", reversed_box_with_numbers },
  { "PGBOX, logarithmic", logarithmic_box },
  { "PGBOX, logarithmic and reversed", reversed_logarithmic_box },
  { "PGBOX, reversed to a power of ten", reversed_logarithmic_box_to_a_power },
  { "PGENV", environment },
  { "PGWEDG", wedge },
  { "PGTICK", tick },
  { "PGTICK with a number", tick_with_number },
  { "PGAXIS", axis },
  { "PGAXIS, last tick is minor", axis_to_minor_tick },
  { "PGAXIS, logarithmic", logarithmic_axis },
  { "PGAXIS, logarithmic to a number", logarithmic_axis_to_number },
  { "PGCONF", filled_contour },
  { "PGCONF, part of a cell", filled_part_of_cell },
  { "PGCONL", labelled_contour },
  { "PGSVP", after_viewport },
  { "PGVSTD", after_standard_viewport },
  { "PGSWIN", after_window },
  { "PGWNAD", after_adjusted_window },
  { "PGLINE and PGSVP", line_and_viewport },
  { "PGPAGE", after_page },
  { "PGLINE and PGPAGE", line_and_page },
  { "PGPANL", after_panel },
  { "settings", after_settings },
  { "images", after_images },
  { "PGUPDT", after_flush },
  { "PGSCLP", after_clipping },
  { "PGSLCT", after_other_device },
  { "PGERAS", erase },
  { "PGERAS of a panel", erase_panel },
};

#define NCASES ((int) (sizeof (cases) / sizeof (cases[0])))

/* Reports a check that failed, with the names of the device, the page style and the case */
static void
expect (int condition, const char *what)
{
  if (condition)
    return;
  fprintf (stderr, "%s, %s page, %s: %s\n", device, is_pgplot_page () ? "PGPLOT's" : "Giza's",
           current->name, what);
  failures++;
}

/* Whether the pen is at a place. The tolerance is a twentieth of a pixel or so. */
static void
check_pen (place_t expected)
{
  const double tolerance = 2.e-3;
  float x = -99.f, y = -99.f;
  char what[128];

  cpgqpos (&x, &y);
  snprintf (what, sizeof (what), "the pen is at %g, %g and not %g, %g", x, y, expected.x,
            expected.y);
  expect ((isnan (expected.x) || fabs (x - expected.x) < tolerance)
          && (isnan (expected.y) || fabs (y - expected.y) < tolerance), what);
}

/* Opens the device with the pen at its first place */
static void
open_page (void)
{
  CHECK (cpgopen (device) > 0);
  cpgpap (3.f, 0.75f);
  cpgsvp (VP_LOW, VP_HIGH, VP_LOW, VP_HIGH);
  cpgswin (0.f, XMAX, 0.f, YMAX);
  cpgmove (XSTART, YSTART);
}

/* What is on the current page, on a clear image. The caller frees it. */
static cairo_surface_t *
make_image (void)
{
  cairo_surface_t *image = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, 1000, 750);
  cairo_t *context = cairo_create (image);

  cairo_scale (context, 1000. / Dev[id].width, 750. / Dev[id].height);
  if (Dev[id].drawing)
    _giza_drawing_replay (Dev[id].drawing, context);
  else
    {
      cairo_set_source_surface (context, Dev[id].surface, 0., 0.);
      cairo_pattern_set_filter (cairo_get_source (context), CAIRO_FILTER_NEAREST);
      cairo_paint (context);
    }
  CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
  cairo_destroy (context);
  cairo_surface_flush (image);
  return image;
}

/* The number of pixels of two images that are not the same. The places that are compared are
 * calculated in different ways, so that smooth edges can differ a little. */
static int
count_different (cairo_surface_t *one, cairo_surface_t *other)
{
  const unsigned char *a = cairo_image_surface_get_data (one);
  const unsigned char *b = cairo_image_surface_get_data (other);
  const int size = 750 * cairo_image_surface_get_stride (one);
  int i, n = 0;

  for (i = 0; i < size; i += 4)
    if (abs (a[i] - b[i]) > 40 || abs (a[i + 1] - b[i + 1]) > 40
        || abs (a[i + 2] - b[i + 2]) > 40 || abs (a[i + 3] - b[i + 3]) > 40)
      n++;
  return n;
}

/* What PGDRAW draws after a routine has to be what it draws if PGMOVE is called between them,
 * and that has to be something. If not all of the place is known it is where PGQPOS says. */
static void
check_line (const case_t *c)
{
  cairo_surface_t *images[3];
  int i;

  for (i = 0; i < 3; i++)
    {
      place_t expected, to;

      open_page ();
      expected = c->draw ();
      if (isnan (expected.x) || isnan (expected.y))
        cpgqpos (&expected.x, &expected.y);
      to = from_page (0.75, 0.25);
      cpgsci (1);
      cpgsls (1);
      cpgslw (3);
      if (i == 1)
        cpgmove (expected.x, expected.y);
      if (i < 2)
        cpgdraw (to.x, to.y);
      images[i] = make_image ();
      if (i == 2)
        {
          char what[128];
          const int nwrong = count_different (images[0], images[1]);
          const int nline = count_different (images[1], images[2]);

          snprintf (what, sizeof (what), "PGDRAW: %d pixels differ, and the line has %d", nwrong,
                    nline);
          expect (nwrong == 0 && nline > 50, what);
        }
      cpgclos ();
    }
  for (i = 0; i < 3; i++)
    cairo_surface_destroy (images[i]);
}

/* The attributes of the three parts of a line */
static void
set_color (int part)
{
  cpgsci (part + 1);
}

static void
set_width (int part)
{
  static const int widths[3] = { 2, 12, 5 };

  cpgslw (widths[part]);
}

static void
set_style (int part)
{
  static const int styles[3] = { 1, 2, 4 };

  cpgslw (3);
  cpgsls (styles[part]);
}

/* A line of three parts with other attributes that PGDRAW joins, the same as three lines, and the
 * line without a change of the attributes. What is waiting to be drawn has to be drawn with the
 * attributes from before the change, and PGDRAW has to go on from its end. */
static void
check_change (const char *name, void (*set) (int part))
{
  static const float x[4] = { 1.f, 3.f, 6.f, 8.f }, y[4] = { 1.f, 6.f, 2.f, 5.f };
  const case_t change = { name, NULL };
  cairo_surface_t *images[3];
  char what[128];
  int i, part, nwrong, nchanged;

  current = &change;
  for (i = 0; i < 3; i++)
    {
      open_page ();
      set (0);
      cpgline (2, x, y);
      for (part = 1; part < 3; part++)
        {
          if (i < 2)
            set (part);
          check_pen (place (x[part], y[part]));
          if (i == 1)
            {
              cpgupdt ();
              cpgline (2, x + part, y + part);
            }
          else
            cpgdraw (x[part + 1], y[part + 1]);
        }
      check_pen (place (x[3], y[3]));
      images[i] = make_image ();
      if (i == 2)
        {
          nwrong = count_different (images[0], images[1]);
          nchanged = count_different (images[0], images[2]);
          snprintf (what, sizeof (what), "%d pixels are not as in single lines, and %d are "
                    "not as without a change", nwrong, nchanged);
          expect (nwrong == 0 && nchanged > 50, what);
        }
      cpgclos ();
    }
  for (i = 0; i < 3; i++)
    cairo_surface_destroy (images[i]);
}

static void
check_device (const char *name)
{
  int i;

  device = name;
  for (i = 0; i < NCASES; i++)
    {
      current = &cases[i];
      open_page ();
      check_pen (current->draw ());
      cpgclos ();
      check_line (current);
    }
  check_change ("PGSCI between joined lines", set_color);
  check_change ("PGSLW between joined lines", set_width);
  check_change ("PGSLS between joined lines", set_style);
}

/* gropen.f: the lower left corner of the page, also for the panels */
static void
check_open (const char *name)
{
  static const case_t open_case = { "PGOPEN", NULL }, begin_case = { "PGBEG", NULL };
  place_t corner;

  device = name;
  current = &open_case;
  CHECK (cpgopen (device) > 0);
  check_pen (from_page (0., 0.));
  cpgpap (4.f, 1.5f);
  check_pen (from_page (0., 0.));
  cpgclos ();

  current = &begin_case;
  CHECK (cpgbeg (0, device, 2, 2) == 1);
  cpgask (0);
  cpgpanl (1, 2);
  corner = from_page (0., 0.);
  check_pen (corner);
  cpgend ();
}

/* Only where the pen is after symbols, for devices that cannot show what PGDRAW draws */
static void
check_symbols (const char *name)
{
  static const case_t symbol_cases[] = {
    { "PGPT", points }, { "PGPT, filled symbols", filled_points }, { "PGPT, dots", dots },
    { "PGPT, polygons", polygons }, { "PGPT, letters", letters }, { "PGPT1 outside", point_outside }
  };
  int i;

  device = name;
  for (i = 0; i < 6; i++)
    {
      current = &symbol_cases[i];
      open_page ();
      check_pen (current->draw ());
      cpgclos ();
    }
}

/* PGMOVE and PGDRAW do not break up a line: in an SVG file of PGPLOT's page it is one path. So
 * is one that goes on where another line has ended. */
static void
check_joined (void)
{
  const float x[3] = { 1.f, 3.f, 6.f }, y[3] = { 1.f, 4.f, 2.f };
  char *text;

  CHECK (cpgopen ("joined.svg/SVG") > 0);
  cpgswin (0.f, 10.f, 0.f, 10.f);
  cpgline (3, x, y);
  cpgdraw (7.f, 7.f);
  cpgupdt ();
  cpgdraw (8.f, 3.f);
  cpgclos ();
  text = slurp ("joined.svg");
  CHECK (count (text, "stroke-width") == 1);
  free (text);
}

/* The interface of Giza keeps its own position, which a line ends */
static void
check_own_interface (void)
{
  const double x[2] = { 1., 3. }, y[2] = { 1., 1. };
  double xpt = -1., ypt = -1., xzero, yzero;
  float xpen, ypen;

  CHECK (giza_open_device ("/PNG", "own") > 0);
  giza_set_window (0., 10., 0., 10.);
  giza_get_current_point (&xzero, &yzero);
  giza_line (2, x, y);
  giza_get_current_point (&xpt, &ypt);
  CHECK (xpt == xzero && ypt == yzero);
  giza_move (4., 5.);
  giza_get_current_point (&xpt, &ypt);
  CHECK (fabs (xpt - 4.) < 0.01 && fabs (ypt - 5.) < 0.01);
  cpgqpos (&xpen, &ypen);
  CHECK (fabs (xpen - 4.) < 1.e-4 && fabs (ypen - 5.) < 1.e-4);
  giza_close_device ();
}

int
main (void)
{
  static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };
  int i;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return EXIT_FAILURE;
    }

  for (i = 0; i < 2; i++)
    {
      giza_set_page_style (styles[i]);
      check_open ("pen.png/PNG");
      check_open ("pen.svg/SVG");
      check_device ("pen.png/PNG");
      check_device ("pen.svg/SVG");
      check_device ("pen.pdf/PDF");
      check_symbols ("pen.ps/PS");
      check_symbols ("/NULL");
      check_own_interface ();
    }
  check_joined ();

  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
