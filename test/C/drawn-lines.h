/* giza - a scientific plotting library built on cairo
 *
 * The lines in the list that is kept of what is drawn, for tests that compare them with those
 * of PGPLOT.
 */
#ifndef GIZA_TEST_DRAWN_LINES_H
#define GIZA_TEST_DRAWN_LINES_H

#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-transforms-private.h"

#include <math.h>
#include <stdio.h>

#define MOST_PIECES 100

/* A straight piece of a line, in world coordinates */
typedef struct
{
  double x1, y1, x2, y2;
} piece_t;

/* The pieces of the lines from a step of the list on, in the order in which they are drawn,
 * without those that have no length. Returns their number, which is at most MOST_PIECES. */
static inline int
get_pieces (int step, piece_t *pieces)
{
  double x = 0., y = 0., xstart = 0., ystart = 0.;
  int i, n = 0;

  for (; step < Dev[id].drawing->nsteps; step++)
    {
      const giza_step_t *line = &Dev[id].drawing->steps[step];

      if (line->kind != GIZA_STEP_LINE || !line->path)
        continue;
      for (i = 0; i < line->path->cairo.num_data; i += line->path->cairo.data[i].header.length)
        {
          const cairo_path_data_t *part = &line->path->cairo.data[i];
          double xnew = xstart, ynew = ystart;

          if (part->header.type != CAIRO_PATH_CLOSE_PATH)
            {
              xnew = part[1].point.x;
              ynew = part[1].point.y;
              _giza_set_trans (GIZA_TRANS_WORLD);
              cairo_device_to_user (Dev[id].context, &xnew, &ynew);
              _giza_set_trans (GIZA_TRANS_IDEN);
            }
          if (part->header.type == CAIRO_PATH_MOVE_TO)
            {
              xstart = xnew;
              ystart = ynew;
            }
          else if (n < MOST_PIECES && (fabs (xnew - x) > 1.e-6 || fabs (ynew - y) > 1.e-6))
            pieces[n++] = (piece_t) { x, y, xnew, ynew };
          x = xnew;
          y = ynew;
        }
    }
  return n;
}

/* Whether the pieces from a step on are these, in this order, to a thousandth. If they are not
 * it writes them. */
static inline int
are_pieces (int step, const piece_t *expected, int nexpected)
{
  piece_t found[MOST_PIECES];
  const int n = get_pieces (step, found);
  int i, same = n == nexpected;

  for (i = 0; i < n && same; i++)
    same = fabs (found[i].x1 - expected[i].x1) < 1.e-3
      && fabs (found[i].y1 - expected[i].y1) < 1.e-3
      && fabs (found[i].x2 - expected[i].x2) < 1.e-3
      && fabs (found[i].y2 - expected[i].y2) < 1.e-3;
  if (!same)
    for (i = 0; i < n; i++)
      fprintf (stderr, "%d of %d: from %g %g to %g %g\n", i + 1, nexpected, found[i].x1,
               found[i].y1, found[i].x2, found[i].y2);
  return same;
}

#endif
