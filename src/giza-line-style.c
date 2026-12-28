/* giza - a scientific plotting library built on cairo
 *
 * Copyright (c) 2010      James Wetter and Daniel Price
 * Copyright (c) 2010-2012 Daniel Price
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
 *
 * Contributor(s):
 *      James Wetter <wetter.j@gmail.com>
 *      Daniel Price <daniel.price@monash.edu> (main contact)
 */

#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-transforms-private.h"
#include "giza-io-private.h"
#include "giza-line-style-private.h"
#include <giza.h>
#include <math.h>
#include <stddef.h>

/**
 * Settings: giza_set_line_style
 *
 * Synopsis: Sets the current line style.
 *
 * Input:
 *  -ls :- the new line style
 *
 * Line Styles:
 *  -GIZA_LS_SOLID            :- solid
 *  -GIZA_LS_LONG_DASH        :- long dash
 *  -GIZA_LS_SHORT_DASH       :- short dash
 *  -GIZA_LS_DOT              :- dot
 *  -GIZA_LS_DASH_DOT         :- dash dot
 *  -GIZA_LS_DASH_DOT_DOT_DOT :- dash dot dot dot
 *
 * On a device with GIZA_PAGE_STYLE_PGPLOT the dashes go on from one line to the next, as
 * in PGPLOT. They start again when this function is called, also with the same style.
 */
void
giza_set_line_style (int ls)
{
  if (!_giza_check_device_ready ("giza_set_line_style"))
    return;

  Dev[id].dash = 0;
  Dev[id].dash_offset = 0.;
  _giza_change_line_style (ls);
}

/**
 * Sets the line style of the current device. The next line does not start with a new
 * dash, but goes on in the pattern where the last one stopped.
 */
void
_giza_change_line_style (int ls)
{
  _giza_set_line_style (ls, Dev[id].context);
  Dev[id].ls = ls;
}

/**
 * Lets the next line start with a new dash. On PGPLOT's pages this has to be called
 * where PGPLOT calls GRSLS, also if that sets the style that a line has already. Lines
 * in Giza's own style always start with a new dash.
 */
void
_giza_restart_dashes (void)
{
  if (Dev[id].page.units_per_inch <= 0.)
    return;

  Dev[id].dash = 0;
  Dev[id].dash_offset = 0.;
  _giza_set_line_style ((int) Dev[id].ls, Dev[id].context);
}

/**
 * Settings: giza_get_line_style
 *
 * Synopsis: Query the current line style.
 *
 * Input:
 *  -ls :- gets set to the current line style
 */
void
giza_get_line_style (int *ls)
{
  if (!_giza_check_device_ready ("giza_get_line_style"))
    {
      *ls = GIZA_LS_SOLID;
      return;
    }
  *ls = Dev[id].ls;
}

/* Giza's names for PGPLOT's line styles, which are numbered from 1. The last is
 * not one of PGPLOT's. */
static const int pgplotStyles[] = {
  GIZA_LS_SOLID, GIZA_LS_SHORT_DASH, GIZA_LS_DASH_DOT, GIZA_LS_DOT,
  GIZA_LS_DASH_DOT_DOT_DOT, GIZA_LS_LONG_DASH
};
#define N_PGPLOT_STYLES ((int) (sizeof (pgplotStyles) / sizeof (pgplotStyles[0])))

/**
 * Sets the line style by the number that it has in PGPLOT, on one of PGPLOT's
 * pages, where as in grsls.f an unknown one becomes 1. In Giza's own style the
 * number is Giza's.
 */
void
_giza_set_pgplot_line_style (int ls)
{
  if (!_giza_check_device_ready ("giza_set_line_style"))
    return;

  if (Dev[id].page.units_per_inch > 0.)
    {
      if (ls < 1 || ls > N_PGPLOT_STYLES)
        {
          _giza_warning ("giza_set_line_style", "Invalid line style, using solid");
          ls = 1;
        }
      ls = pgplotStyles[ls - 1];
    }
  giza_set_line_style (ls);
}

/**
 * The reverse of _giza_set_pgplot_line_style
 */
void
_giza_get_pgplot_line_style (int *ls)
{
  int i;

  giza_get_line_style (ls);
  if (Dev[id].page.units_per_inch <= 0.)
    return;

  for (i = 0; i < N_PGPLOT_STYLES; i++)
    if (pgplotStyles[i] == *ls)
      {
        *ls = i + 1;
        return;
      }
}

/**
 * Gets the lengths of the dashes and gaps of PGPLOT's pages, and returns the number of
 * them, which is 0 for a solid line. They are those of grsls.f, in 1/1000 of the height
 * of the page, and are longer in thicker lines as in grlin1.f. The ends of the
 * line, which are round, are added to each mark and taken from each gap.
 */
static int
_giza_get_pgplot_dashes (int ls, double dashes[GIZA_MAX_DASHES])
{
  static const double shortDash[] = { 10., 10. };
  static const double dashDot[] = { 8., 6., 1., 6. };
  static const double dot[] = { 1., 6. };
  static const double dashDots[] = { 8., 6., 1., 6., 1., 6., 1., 6. };
  /* not one of PGPLOT's */
  static const double longDash[] = { 20., 10. };

  const double *pattern = NULL;
  double lw, scale;
  int i, n = 0;

  switch (ls)
    {
    case GIZA_LS_SHORT_DASH:
      pattern = shortDash;
      n = 2;
      break;
    case GIZA_LS_DASH_DOT:
      pattern = dashDot;
      n = 4;
      break;
    case GIZA_LS_DOT:
      pattern = dot;
      n = 2;
      break;
    case GIZA_LS_DASH_DOT_DOT_DOT:
      pattern = dashDots;
      n = 8;
      break;
    case GIZA_LS_LONG_DASH:
      pattern = longDash;
      n = 2;
      break;
    default:
      _giza_warning ("giza_set_line_style", "Invalid line style, using solid");
      break;
    case GIZA_LS_SOLID:
      break;
    }

  /* PGPLOT has no line widths less than 1 */
  giza_get_line_width (&lw);
  scale = Dev[id].height / 1000. * sqrt (MAX (lw, 1.));
  for (i = 0; i < n; i++)
    dashes[i] = pattern[i] * scale;
  return n;
}

/* Sets the dashes of PGPLOT's pages. On the context of the current device the next line
 * goes on in the pattern where the last one stopped. */
static void
_giza_set_pgplot_dashes (int ls, cairo_t *ct)
{
  double dashes[GIZA_MAX_DASHES], offset = 0.;
  const int n = _giza_get_pgplot_dashes (ls, dashes);
  int i;

  if (n > 0 && ct == Dev[id].context)
    {
      offset = Dev[id].dash_offset;
      for (i = 0; i < Dev[id].dash; i++)
        offset += dashes[i];
    }
  _giza_set_cairo_dashes (ct, dashes, n, offset);
}

/**
 * Moves the place in the pattern by the length of a line that has been drawn with it on
 * one of PGPLOT's pages, as grlin1.f does. In a line that has become thinner the place
 * can be beyond the end of the dash or gap. It is then as far into what follows.
 */
void
_giza_advance_dashes (double length)
{
  double dashes[GIZA_MAX_DASHES], left;
  const int n = _giza_get_pgplot_dashes ((int) Dev[id].ls, dashes);

  if (n == 0)
    return;

  left = dashes[Dev[id].dash] - Dev[id].dash_offset;
  while (length > left)
    {
      length -= left;
      Dev[id].dash = (Dev[id].dash + 1) % n;
      Dev[id].dash_offset = 0.;
      left = dashes[Dev[id].dash];
    }
  Dev[id].dash_offset += length;
}

void
_giza_set_line_style (int ls, cairo_t *ct)
{
  if (Dev[id].page.units_per_inch > 0.)
    {
      _giza_set_pgplot_dashes (ls, ct);
      return;
    }

  double longDash, shortDash, shortSpace, lw, dot;

  /* This number of mm is taken as a number of pixels or points */
  giza_get_character_size (GIZA_UNITS_MM, &longDash, &shortDash);
  longDash = 0.5 * longDash;
  shortDash = 0.5 * longDash;

  /* a dot is as long as the line is thick */
  giza_get_line_width (&lw);
  dot = _giza_line_thickness (lw);

  shortSpace = 0.5 * shortDash;

  double _giza_dashes[8];
  int _giza_n;
  double _giza_dash_offset = 0.;

  switch (ls)
    {
    case GIZA_LS_LONG_DASH:
      _giza_n = 2;
      _giza_dashes[0] = longDash;
      _giza_dashes[1] = shortSpace;
      _giza_dash_offset = 0.375 * longDash;
      break;
    case GIZA_LS_SHORT_DASH:
      _giza_n = 2;
      _giza_dashes[0] = shortDash;
      _giza_dashes[1] = shortSpace;
      _giza_dash_offset = 0.5 * shortDash;
      break;
    case GIZA_LS_DOT:
      _giza_n = 2;
      _giza_dashes[0] = dot;
      _giza_dashes[1] = Dev[id].deviceUnitsPermm * lw;
      break;
    case GIZA_LS_DASH_DOT:
      _giza_n = 4;
      _giza_dashes[0] = longDash; /* dash */
      _giza_dashes[1] = Dev[id].deviceUnitsPermm * lw; /* space */
      _giza_dashes[2] = dot;
      _giza_dashes[3] = Dev[id].deviceUnitsPermm * lw; /* space */
      _giza_dash_offset = 0.5 * longDash;
      break;
    case GIZA_LS_DASH_DOT_DOT_DOT:
      _giza_n = 8;
      _giza_dashes[0] = longDash; /* dash */
      _giza_dashes[1] = Dev[id].deviceUnitsPermm * lw; /* space */
      _giza_dashes[2] = dot;
      _giza_dashes[3] = Dev[id].deviceUnitsPermm * lw; /* space */
      _giza_dashes[4] = dot;
      _giza_dashes[5] = Dev[id].deviceUnitsPermm * lw; /* space */
      _giza_dashes[6] = dot;
      _giza_dashes[7] = Dev[id].deviceUnitsPermm * lw; /* space */
      _giza_dash_offset = 0.75 * longDash;
      break;
    default:
      _giza_warning ("giza_set_line_style", "Invalid line style, using solid");
      /* fall through */
    case GIZA_LS_SOLID:
      _giza_n= 0;
      break;
    }

  _giza_set_cairo_dashes (ct, _giza_dashes, _giza_n, _giza_dash_offset);
}

void
_giza_set_cairo_dashes (cairo_t *ct, const double *_giza_dashes, int _giza_n, double _giza_dash_offset)
{
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_IDEN);

  cairo_set_dash (ct, _giza_dashes, _giza_n, _giza_dash_offset);

  _giza_set_trans (oldTrans);
}

void
_giza_init_line_style (void)
{
  Dev[id].ls = GIZA_LS_SOLID;
  Dev[id].dash = 0;
  Dev[id].dash_offset = 0.;
}
