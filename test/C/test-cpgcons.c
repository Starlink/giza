/* giza - a scientific plotting library built on cairo
 *
 * cpgcont chooses the line style if the number of levels is positive, and
 * dashes the contours at negative levels. cpgcons and cpgconb always draw in
 * the current line style.
 *
 * As in PGPLOT, the contours of cpgcons and cpgconb go straight from side to side
 * of a cell. If a level crosses all four sides of a cell, the elements beside the
 * cell decide which of its corners are connected. cpgcont goes through the center
 * of the cell, and there the mean of the corners decides.
 */
#include <cpgplot.h>
#include <giza.h>
#include "check.h"
#include "drawn-lines.h"

#define N 20

/* What cpgconb leaves out. It is below all of the levels */
#define BLANK -1000.f

static float data[N * N];
static const float tr[6] = { 0., 1., 0., 0., 0., 1. };
static const float level = -5.;

/* Draw a contour at a negative level, with the current line style solid, and
 * return the number of dashed lines */
static int
count_dashed (const char *routine)
{
  char name[80], device[90];
  char *svg;
  int dashed;

  snprintf (name, sizeof (name), "test-cpgcons-%s.svg", routine);
  snprintf (device, sizeof (device), "%s/svg", name);
  CHECK (cpgopen (device) > 0);
  cpgenv (0., N, 0., N, 1, 0);
  cpgsls (1);
  if (strcmp (routine, "cpgcont") == 0)
    cpgcont (data, N, N, 1, N, 1, N, &level, 1, tr);
  else if (strcmp (routine, "cpgcons") == 0)
    cpgcons (data, N, N, 1, N, 1, N, &level, 1, tr);
  else
    cpgconb (data, N, N, 1, N, 1, N, &level, 1, tr, -1000.);
  cpgclos ();

  svg = slurp (name);
  CHECK (svg != NULL);
  dashed = count (svg, "stroke-dasharray");
  free (svg);
  return dashed;
}

typedef enum { CPGCONT, CPGCONS, CPGCONB } routine_t;

static const char *const names[] = { "cpgcont", "cpgcons", "cpgconb" };

/* The elements of an array that are contoured, from 1 on */
typedef struct
{
  int i1, i2, j1, j2;
} range_t;

/* What a routine has drawn, in world coordinates, which are also the numbers of
 * the elements */
static piece_t pieces[MOST_PIECES];
static int npieces, nlines, nclosed;

/* Adds a piece of a line cell by cell. Cairo makes one piece of those that go on in
 * the same direction */
static void
add_pieces (piece_t p)
{
  while (npieces < MOST_PIECES)
    {
      const double dx = p.x2 - p.x1, dy = p.y2 - p.y1;
      const double column = dx > 0. ? floor (p.x1 + 1.001) : ceil (p.x1 - 1.001);
      const double row = dy > 0. ? floor (p.y1 + 1.001) : ceil (p.y1 - 1.001);
      const double tx = fabs (dx) > 1.e-3 ? (column - p.x1) / dx : 1.;
      const double ty = fabs (dy) > 1.e-3 ? (row - p.y1) / dy : 1.;
      const double t = fmin (tx, ty);
      piece_t *piece = &pieces[npieces++];

      *piece = p;
      if (t > 0.999)
        return;
      piece->x2 = p.x1 = p.x1 + t * dx;
      piece->y2 = p.y1 = p.y1 + t * dy;
    }
  CHECK (npieces < MOST_PIECES);
}

/* Draws a contour of an array of ni by nj elements */
static void
draw (routine_t routine, const float *a, int ni, int nj, range_t r, float value, int nc)
{
  static const float corner[2] = { 0.f, 0.f }, up[2] = { 0.f, 0.1f };
  piece_t found[MOST_PIECES];
  int step, first, i, n;

  /* a line somewhere else, as the list joins one that goes on from the last */
  cpgline (2, corner, up);
  first = Dev[id].drawing->nsteps;

  if (routine == CPGCONT)
    cpgcont (a, ni, nj, r.i1, r.i2, r.j1, r.j2, &value, nc, tr);
  else if (routine == CPGCONS)
    cpgcons (a, ni, nj, r.i1, r.i2, r.j1, r.j2, &value, nc, tr);
  else
    cpgconb (a, ni, nj, r.i1, r.i2, r.j1, r.j2, &value, nc, tr, BLANK);

  n = get_pieces (first, found);
  npieces = 0;
  for (i = 0; i < n; i++)
    add_pieces (found[i]);
  nlines = nclosed = 0;
  for (step = first; step < Dev[id].drawing->nsteps; step++)
    {
      const giza_step_t *line = &Dev[id].drawing->steps[step];

      if (line->kind != GIZA_STEP_LINE || !line->path)
        continue;
      nlines++;
      for (i = 0; i < line->path->cairo.num_data; i += line->path->cairo.data[i].header.length)
        nclosed += line->path->cairo.data[i].header.type == CAIRO_PATH_CLOSE_PATH;
    }
}

static int
is_near (double x1, double y1, double x2, double y2)
{
  return fabs (x1 - x2) < 1.e-3 && fabs (y1 - y2) < 1.e-3;
}

/* How often a piece between two points is drawn, in either direction */
static int
count_pieces (double x1, double y1, double x2, double y2)
{
  int i, n = 0;

  for (i = 0; i < npieces; i++)
    {
      const piece_t *p = &pieces[i];

      n += (is_near (p->x1, p->y1, x1, y1) && is_near (p->x2, p->y2, x2, y2))
        || (is_near (p->x1, p->y1, x2, y2) && is_near (p->x2, p->y2, x1, y1));
    }
  return n;
}

/* Four by four elements, where a level crosses all sides of the cell in the middle */
typedef struct
{
  /* The elements beside the cell, which are high (h), equal to the level (e), low
   * (l) or blank (b): two on the left from the bottom up, two below from the left,
   * two above, and two on the right */
  const char *beside;
  range_t range;
  char connected; /* the high corners (h) or the low ones (l) */
} saddle_t;

static const saddle_t saddles[] = {
  /* the low corners are connected if fewer than four of the eight are low */
  { "hhhhhhhh", { 1, 4, 1, 4 }, 'l' },
  { "lhhhhhhh", { 1, 4, 1, 4 }, 'l' },
  { "lllhhhhh", { 1, 4, 1, 4 }, 'l' },
  { "hhhhhlll", { 1, 4, 1, 4 }, 'l' },
  { "hlhlhlhh", { 1, 4, 1, 4 }, 'l' },
  { "hlhlhlhl", { 1, 4, 1, 4 }, 'h' },
  { "llllhhhh", { 1, 4, 1, 4 }, 'h' },
  { "hhhhllll", { 1, 4, 1, 4 }, 'h' },
  { "llhhhhll", { 1, 4, 1, 4 }, 'h' },
  { "llllllll", { 1, 4, 1, 4 }, 'h' },
  /* one at the level is not low */
  { "eeeehhhh", { 1, 4, 1, 4 }, 'l' },
  { "lelellhh", { 1, 4, 1, 4 }, 'h' },
  /* Those outside the range do not count, although they are in the array. There
   * are six at its left, lower, upper and right edge */
  { "lllhhhhl", { 2, 4, 1, 4 }, 'l' },
  { "hhlhhlhl", { 2, 4, 1, 4 }, 'h' },
  { "lhllhhlh", { 1, 4, 2, 4 }, 'l' },
  { "lhhhlhlh", { 1, 4, 2, 4 }, 'h' },
  { "lhhhllhl", { 1, 4, 1, 3 }, 'l' },
  { "lhlhhhhl", { 1, 4, 1, 3 }, 'h' },
  { "hlhhhlll", { 1, 3, 1, 4 }, 'l' },
  { "hlhlhlhh", { 1, 3, 1, 4 }, 'h' },
  /* four at its corners */
  { "llllhhlh", { 2, 4, 2, 4 }, 'l' },
  { "hhhhlhlh", { 2, 4, 2, 4 }, 'h' },
  { "lhhhllll", { 1, 3, 1, 3 }, 'l' },
  { "lhhlhhhh", { 1, 3, 1, 3 }, 'h' },
  /* four or two between two edges, and none */
  { "hhllllhh", { 1, 4, 2, 3 }, 'l' },
  { "hlhhhhhl", { 1, 4, 2, 3 }, 'h' },
  { "llhhhhll", { 2, 3, 1, 4 }, 'l' },
  { "hhhhlhhh", { 2, 3, 2, 4 }, 'h' },
  { "hhhhhhhh", { 2, 3, 2, 3 }, 'h' },
  /* Blank ones do not count, and half of an odd number is rounded down */
  { "bllhhhhh", { 1, 4, 1, 4 }, 'l' },
  { "blllhhhh", { 1, 4, 1, 4 }, 'h' },
  { "hbhbhhbb", { 1, 4, 1, 4 }, 'l' },
  { "hbhbllbb", { 1, 4, 1, 4 }, 'h' },
  { "hbbbbbbb", { 1, 4, 1, 4 }, 'h' },
  { "bbbbbbbb", { 1, 4, 1, 4 }, 'h' },
  { "bhlhhhlh", { 2, 4, 2, 4 }, 'l' }
};

/* Whether a contour cuts off a corner of the middle cell, at a distance from it on
 * both sides, once. Either it is straight, or it goes through the middle between
 * the corner and the center */
static int
is_cut_off (int i, int j, double distance, int is_straight)
{
  const double x = i == 2 ? i + distance : i - distance;
  const double y = j == 2 ? j + distance : j - distance;

  if (is_straight)
    return count_pieces (x, j, i, y) == 1;
  return count_pieces (x, j, x, y) == 1 && count_pieces (x, y, i, y) == 1
    && count_pieces (x, j, i, y) == 0;
}

/* The corners of the cell in the middle are 0 and 4, with the lower left one low
 * if it is rising, so that their mean is 2. The array has ni columns, 4 or 5 */
static void
check_saddle (const saddle_t *saddle, float value, int rising, int ni)
{
  static const int columns[8] = { 0, 0, 1, 2, 1, 2, 3, 3 };
  static const int rows[8] = { 1, 2, 0, 0, 3, 3, 1, 2 };
  const int has_blank = strchr (saddle->beside, 'b') != NULL;
  float a[5 * 4];
  int k, routine;

  /* The corners and the fifth column never count: they are such that they would
   * matter */
  for (k = 0; k < 5 * 4; k++)
    a[k] = saddle->connected == 'l' ? 0.f : 4.f;
  for (k = 0; k < 8; k++)
    a[ni * rows[k] + columns[k]] = saddle->beside[k] == 'h' ? 4.f
      : saddle->beside[k] == 'e' ? value : saddle->beside[k] == 'l' ? 0.f : BLANK;
  a[ni * 1 + 1] = a[ni * 2 + 2] = rising ? 0.f : 4.f;
  a[ni * 1 + 2] = a[ni * 2 + 1] = rising ? 4.f : 0.f;

  for (routine = CPGCONT; routine <= CPGCONB; routine++)
    {
      const int before = failures;
      /* the contour is around the corners that are not connected */
      const int cuts_low = routine == CPGCONT ? value < 2.f : saddle->connected == 'h';
      const double distance = (cuts_low ? value : 4. - value) / 4.;
      const int row = cuts_low == rising ? 2 : 3;

      if (has_blank && routine != CPGCONB)
        continue;
      draw (routine, a, ni, 4, saddle->range, value, 1);
      CHECK (is_cut_off (2, row, distance, routine != CPGCONT));
      CHECK (is_cut_off (3, 5 - row, distance, routine != CPGCONT));
      if (failures > before)
        fprintf (stderr, "%s at %g beside %s, %d to %d and %d to %d, %s, %d columns\n",
                 names[routine], value, saddle->beside, saddle->range.i1, saddle->range.i2,
                 saddle->range.j1, saddle->range.j2, rising ? "rising" : "falling", ni);
    }
}

/* The contour at 1 in one cell, where some corners have that value. They count as
 * high. The corners are the lower left and right one, then the upper ones */
static void
check_equal_values (void)
{
  static const struct
  {
    float corners[4];
    int n;         /* how often the piece is drawn */
    piece_t piece;
  } cells[] = {
    { { 1.f, 1.f, 1.f, 1.f }, 0, { 0., 0., 0., 0. } },
    { { 1.f, 2.f, 2.f, 1.f }, 0, { 0., 0., 0., 0. } },
    /* a contour around one point has no length */
    { { 1.f, 0.f, 0.f, 0.f }, 0, { 0., 0., 0., 0. } },
    { { 0.f, 0.f, 1.f, 0.f }, 0, { 0., 0., 0., 0. } },
    { { 0.f, 1.f, 1.f, 1.f }, 1, { 2., 1., 1., 2. } },
    { { 1.f, 1.f, 0.f, 0.f }, 1, { 1., 1., 2., 1. } },
    { { 0.f, 0.f, 1.f, 1.f }, 1, { 1., 2., 2., 2. } },
    { { 1.f, 2.f, 0.f, 0.f }, 1, { 1., 1., 2., 1.5 } },
    /* two corners at the level, which are connected on both sides */
    { { 1.f, 0.f, 0.f, 1.f }, 2, { 1., 1., 2., 2. } },
    { { 0.f, 1.f, 1.f, 0.f }, 2, { 2., 1., 1., 2. } }
  };
  /* from the corner at the level to both sides of the higher one */
  static const float two[4] = { 1.f, 0.f, 0.f, 3.f };
  static const range_t all = { 1, 2, 1, 2 };
  size_t k;
  int routine;

  for (routine = CPGCONS; routine <= CPGCONB; routine++)
    {
      for (k = 0; k < sizeof (cells) / sizeof (cells[0]); k++)
        {
          const piece_t *p = &cells[k].piece;
          const int before = failures;

          draw (routine, cells[k].corners, 2, 2, all, 1.f, 1);
          CHECK (npieces == cells[k].n);
          CHECK (count_pieces (p->x1, p->y1, p->x2, p->y2) == cells[k].n);
          if (failures > before)
            fprintf (stderr, "%s, cell %d\n", names[routine], (int) k);
        }

      draw (routine, two, 2, 2, all, 1.f, 1);
      CHECK (npieces == 2);
      CHECK (count_pieces (1., 1., 2., 4. / 3.) == 1);
      CHECK (count_pieces (1., 1., 4. / 3., 2.) == 1);
    }
}

/* The pieces are joined, so that a loop is one line. It is open where a corner of a
 * cell has no value */
static void
check_loops (void)
{
  static const range_t all = { 1, 5, 1, 5 };
  float a[25] = { 0.f };
  int routine, nc;

  a[5 * 2 + 2] = 1.f;
  for (routine = CPGCONS; routine <= CPGCONB; routine++)
    for (nc = -1; nc <= 1; nc += 2)
      {
        draw (routine, a, 5, 5, all, 0.5f, nc);
        CHECK (nlines == 1 && nclosed == 1 && npieces == 4);
        CHECK (count_pieces (3.5, 3., 3., 3.5) == 1);
        CHECK (count_pieces (3., 3.5, 2.5, 3.) == 1);
        CHECK (count_pieces (2.5, 3., 3., 2.5) == 1);
        CHECK (count_pieces (3., 2.5, 3.5, 3.) == 1);
        draw (routine, a, 5, 5, all, 0.5f, 0);
        CHECK (nlines == 0);
      }

  a[5 * 3 + 3] = BLANK;
  draw (CPGCONS, a, 5, 5, all, 0.5f, 1);
  CHECK (nlines == 1 && nclosed == 1 && npieces == 4);
  draw (CPGCONB, a, 5, 5, all, 0.5f, 1);
  CHECK (nlines == 1 && nclosed == 0 && npieces == 3);
  CHECK (count_pieces (3.5, 3., 3., 3.5) == 0);

  a[5 * 3 + 3] = NAN;
  draw (CPGCONS, a, 5, 5, all, 0.5f, 1);
  CHECK (nlines == 1 && nclosed == 0 && npieces == 3);
  CHECK (count_pieces (3.5, 3., 3., 3.5) == 0);
  a[5 * 3 + 3] = -INFINITY;
  draw (CPGCONB, a, 5, 5, all, 0.5f, 1);
  CHECK (nlines == 1 && nclosed == 0 && npieces == 3);

  /* Two elements that touch at a corner, above the mean of the cell between them.
   * As all around them is low, they are in one loop, but not for cpgcont */
  a[5 * 3 + 3] = 1.f;
  draw (CPGCONS, a, 5, 5, all, 0.75f, 1);
  CHECK (nlines == 1 && nclosed == 1 && npieces == 8);
  draw (CPGCONB, a, 5, 5, all, 0.75f, 1);
  CHECK (nlines == 1 && nclosed == 1 && npieces == 8);
  draw (CPGCONT, a, 5, 5, all, 0.75f, 1);
  CHECK (nlines == 2 && nclosed == 2);
}

/* A range that is not inside the array, or has no cells, draws nothing */
static void
check_ranges (void)
{
  static const range_t ranges[] = {
    { 0, 4, 1, 4 }, { 1, 5, 1, 4 }, { 2, 2, 1, 4 }, { 3, 2, 1, 4 },
    { 1, 4, 0, 4 }, { 1, 4, 1, 5 }, { 1, 4, 3, 3 }, { 1, 4, 4, 1 }
  };
  /* stripes, with a contour between every two columns, also around the array */
  float stripes[6 * 4];
  size_t k;
  int routine;

  for (k = 0; k < 6 * 4; k++)
    stripes[k] = k % 2;

  for (routine = CPGCONS; routine <= CPGCONB; routine++)
    for (k = 0; k < sizeof (ranges) / sizeof (ranges[0]); k++)
      {
        draw (routine, stripes + 4, 4, 4, ranges[k], 0.5f, 1);
        CHECK (nlines == 0);
      }
}

static void
check_cells (void)
{
  giza_drawing_t *list = NULL;
  size_t k;
  int value, rising, ni;

  CHECK (cpgopen ("test-cpgcons-cells.svg/SVG") > 0);
  /* PGPLOT's pages have a list, and Giza's own get one */
  if (!Dev[id].drawing)
    list = Dev[id].drawing = _giza_drawing_create (0);
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 6., 0., 6.);

  for (k = 0; k < sizeof (saddles) / sizeof (saddles[0]); k++)
    for (value = 1; value <= 3; value += 2)
      for (rising = 0; rising <= 1; rising++)
        for (ni = 4; ni <= 5; ni++)
          check_saddle (&saddles[k], value, rising, ni);
  check_equal_values ();
  check_loops ();
  check_ranges ();

  if (list)
    {
      Dev[id].drawing = NULL;
      _giza_drawing_destroy (list);
    }
  cpgclos ();
}

int
main (void)
{
  int i;

  for (i = 0; i < N * N; i++)
    data[i] = -(i % N);

  CHECK (count_dashed ("cpgcont") == 1);
  CHECK (count_dashed ("cpgcons") == 0);
  CHECK (count_dashed ("cpgconb") == 0);

  check_cells ();

  return failures != 0;
}
