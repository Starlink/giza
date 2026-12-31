/* giza - a scientific plotting library built on cairo
 *
 * This library is free software; and you are welcome to redistribute
 * it under the terms of the GNU Lesser General Public License
 * (LGPL, see COPYING.LESSER file for details) and the provision that
 * this notice remains intact. If you modify this file, please
 * note section 2 of the LGPLv3 states that:
 *
 *  a) The work must carry prominent notices stating that you modified
 *  it, and giving a relevant date.
 *
 * This software is distributed "AS IS", with ABSOLUTELY NO WARRANTY.
 * See the LGPL for specific language governing rights and limitations.
 *
 * The Original code is the giza plotting library.
 */

/*
 * Joins the pieces of a contour into lines.
 *
 * Contouring looks at each triangle of the grid, or each cell, on its own. A
 * contour that crosses a triangle does so in one straight piece, between two of
 * its sides, and one that crosses a cell in one or two, which have no side in
 * common. Each side has a key, and pieces are joined where their keys are equal.
 * Coordinates cannot be used for this: two triangles or cells that share a side
 * calculate where the contour crosses it from the same numbers in a different
 * order, and the results can differ in the last bit.
 *
 * A side belongs to at most two of them, and so at most two pieces meet at a
 * point. A point with one piece is the end of an open line, which is at the edge
 * of the grid or of blanked data. When the open lines have been followed, the
 * points that remain are on closed lines.
 */

#include "giza-private.h"
#include "giza-contour-trace-private.h"
#include "giza-stroke-private.h"
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* A place where a contour crosses the side of a triangle or a cell */
typedef struct
{
  long key;
  double x;
  double y;
  int neighbor[2]; /* the points at the other end of the pieces that end here */
  int npieces;     /* number of those pieces, 1 or 2 */
  int used;        /* true if a line that contains the point has been returned */
} giza_trace_point_t;

struct giza_trace
{
  giza_trace_point_t *points;
  int npoints;
  int maxpoints;
  int *table;    /* hash table from key to index in points; -1 if empty */
  int tablebits; /* the table has 2^tablebits entries, at least half of them empty */
  int *line;     /* the points of the current line; room for all of them */
  int start;     /* where to look for the start of the next line */
  int closing;   /* 0 while open lines remain, 1 for closed lines, 2 for none */
};

/**
 * Finds the entry of the hash table for a key: either the one that holds the
 * key, or the empty one where it belongs
 */
static size_t
_giza_trace_find (const giza_trace_t *t, long key)
{
  const size_t mask = ((size_t) 1 << t->tablebits) - 1;
  /* The top bits of the product depend on all of the bits of the key, so
   * points in the same column of the grid are spread over the table */
  size_t entry = (size_t) (((uint64_t) key * UINT64_C (0x9E3779B97F4A7C15))
                           >> (64 - t->tablebits));

  while (t->table[entry] >= 0 && t->points[t->table[entry]].key != key)
    entry = (entry + 1) & mask;

  return entry;
}

/**
 * Makes a hash table of 2^bits entries for the current points.
 * Returns 0 if successful
 */
static int
_giza_trace_resize_table (giza_trace_t *t, int bits)
{
  const size_t size = (size_t) 1 << bits;
  int *table = malloc (size * sizeof (*table));
  int i;

  if (!table)
    return 1;

  memset (table, -1, size * sizeof (*table));
  free (t->table);
  t->table = table;
  t->tablebits = bits;

  for (i = 0; i < t->npoints; i++)
    t->table[_giza_trace_find (t, t->points[i].key)] = i;

  return 0;
}

/**
 * Makes room for a number of points, and for a line that consists of all of
 * them. Returns 0 if successful
 */
static int
_giza_trace_reserve (giza_trace_t *t, int maxpoints)
{
  giza_trace_point_t *points;
  int *line;

  points = realloc (t->points, (size_t) maxpoints * sizeof (*points));
  if (!points)
    return 1;
  t->points = points;

  line = realloc (t->line, (size_t) maxpoints * sizeof (*line));
  if (!line)
    return 1;
  t->line = line;

  t->maxpoints = maxpoints;
  return 0;
}

/**
 * Finds the point with a key, adding it at (x, y) if it is not there yet.
 * Returns the index of the point, or -1 if there is no memory for it
 */
static int
_giza_trace_point (giza_trace_t *t, long key, double x, double y)
{
  size_t entry = _giza_trace_find (t, key);
  giza_trace_point_t *point;

  if (t->table[entry] >= 0)
    return t->table[entry];

  if (t->npoints == t->maxpoints
      && (t->maxpoints > INT_MAX / 2
          || _giza_trace_reserve (t, 2 * t->maxpoints)))
    return -1;

  if ((size_t) t->npoints >= ((size_t) 1 << t->tablebits) / 2)
    {
      if (_giza_trace_resize_table (t, t->tablebits + 1))
        return -1;
      entry = _giza_trace_find (t, key);
    }

  point = &t->points[t->npoints];
  point->key = key;
  point->x = x;
  point->y = y;
  point->npieces = 0;
  point->used = 0;
  t->table[entry] = t->npoints;

  return t->npoints++;
}

/**
 * Returns an empty trace for contours of a grid of sizex by sizey points, or
 * NULL if there is no memory for it
 */
giza_trace_t *
_giza_trace_new (int sizex, int sizey)
{
  /* enough for a line that crosses the grid a few times; it grows if needed */
  const size_t expected = 8 * ((size_t) sizex + (size_t) sizey);
  const int maxpoints = expected < 1 << 20 ? (int) expected : 1 << 20;
  int bits = 4;
  giza_trace_t *t = calloc (1, sizeof (*t));

  if (!t)
    return NULL;

  while (1 << bits < 2 * maxpoints)
    bits++;

  if (_giza_trace_reserve (t, maxpoints) || _giza_trace_resize_table (t, bits))
    {
      _giza_trace_free (t);
      return NULL;
    }

  return t;
}

/**
 * Adds a piece of a contour from (x1, y1) to (x2, y2).
 *
 * key1 and key2 identify the sides that the ends lie on. They
 * are different, and no more than two pieces have a key in common.
 *
 * Returns 0 if successful, or 1 if there is no memory for the piece
 */
int
_giza_trace_add (giza_trace_t *t, long key1, double x1, double y1,
                 long key2, double x2, double y2)
{
  const int i1 = _giza_trace_point (t, key1, x1, y1);
  const int i2 = _giza_trace_point (t, key2, x2, y2);
  giza_trace_point_t *point1, *point2;

  if (i1 < 0 || i2 < 0)
    return 1;

  point1 = &t->points[i1];
  point2 = &t->points[i2];
  point1->neighbor[point1->npieces++] = i2;
  point2->neighbor[point2->npieces++] = i1;

  return 0;
}

/**
 * Follows a line from a point, which is one of its ends if it is open, and puts
 * its points in t->line.
 *
 * Points at the same place as the one before are left out. They are found where
 * the data are equal to the contour level at a grid point, because the contour
 * crosses all of the sides that meet there at that point.
 *
 * Returns the number of points, which is 1 if the line has no length
 */
static int
_giza_trace_follow (giza_trace_t *t, int i, int closed)
{
  const giza_trace_point_t *first = &t->points[i], *last = NULL;
  int n = 0;

  while (i >= 0)
    {
      giza_trace_point_t *point = &t->points[i];
      int k;

      point->used = 1;
      if (!last || point->x != last->x || point->y != last->y)
        {
          t->line[n++] = i;
          last = point;
        }

      i = -1;
      for (k = 0; k < point->npieces; k++)
        if (!t->points[point->neighbor[k]].used)
          i = point->neighbor[k];
    }

  /* the first point of a closed line also comes after the last one */
  if (closed && n > 1 && last->x == first->x && last->y == first->y)
    n--;

  return n;
}

/**
 * Takes the next line out of the trace: first the open lines, then the closed
 * ones. Lines that have no length are left out. Nothing can be added to the
 * trace after this until it is cleared.
 *
 * closed is set to 1 if the line returns to its first point, which is not
 * repeated at its end.
 *
 * Returns the number of points in the line, or 0 if there are no more lines
 */
int
_giza_trace_next_line (giza_trace_t *t, int *closed)
{
  for (; t->closing < 2; t->closing++, t->start = 0)
    {
      *closed = t->closing;
      while (t->start < t->npoints)
        {
          const int i = t->start++;

          if (!t->points[i].used && (t->closing || t->points[i].npieces == 1))
            {
              const int n = _giza_trace_follow (t, i, t->closing);
              if (n > 1)
                return n;
            }
        }
    }

  return 0;
}

/**
 * Gets the coordinates of point i, from 0, of the line that
 * _giza_trace_next_line returned last
 */
void
_giza_trace_get_point (const giza_trace_t *t, int i, double *x, double *y)
{
  const giza_trace_point_t *point = &t->points[t->line[i]];

  *x = point->x;
  *y = point->y;
}

/**
 * Empties the trace so that another contour can be added
 */
void
_giza_trace_clear (giza_trace_t *t)
{
  memset (t->table, -1, ((size_t) 1 << t->tablebits) * sizeof (*t->table));
  t->npoints = 0;
  t->start = 0;
  t->closing = 0;
}

/**
 * Strokes each line in the trace as one path on the current device, with its line
 * style and width, then empties the trace
 */
void
_giza_trace_stroke (giza_trace_t *t)
{
  int closed, i, n;

  while ((n = _giza_trace_next_line (t, &closed)) > 0)
    {
      for (i = 0; i < n; i++)
        {
          double x, y;

          _giza_trace_get_point (t, i, &x, &y);
          if (i == 0)
            cairo_move_to (Dev[id].context, x, y);
          else
            cairo_line_to (Dev[id].context, x, y);
        }
      if (closed)
        cairo_close_path (Dev[id].context);
      _giza_stroke ();
    }

  _giza_trace_clear (t);
}

/**
 * Releases the memory of a trace, which can be NULL
 */
void
_giza_trace_free (giza_trace_t *t)
{
  if (!t)
    return;

  free (t->points);
  free (t->table);
  free (t->line);
  free (t);
}
