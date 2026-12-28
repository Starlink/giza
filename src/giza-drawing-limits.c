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
 * What the list in a file can have.
 *
 * A file can be from anybody, and a list of a few bytes could keep cairo busy for hours or
 * fill the memory: with a line of a million inches in dashes of a thousandth, or with a
 * matrix that is almost singular, for which cairo looks for the end of a line in units in
 * which it is 1e300 long. So a step has to be sound, which is one that giza could have
 * written, and what it takes to draw all of them has to be in proportion to the length of
 * the list. That is estimated here in bytes, which are those of the memory that cairo takes
 * for one step after the other, or stand for the time of something else that it does. What is
 * in memory at the same time is estimated too, and has a limit that no list can go beyond.
 *
 * The same rules apply when a list is written, so that each one can be read. A page that
 * breaks them is written without a list.
 */

#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-pgplot-text-private.h"
#include "giza-set-font-private.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The largest and smallest scale of a matrix, and the least that the smaller side of what
 * it makes of a square is of the larger one. With less cairo cannot invert it and get the
 * same matrix again when it inverts the result, which it relies on. */
#define MAX_SCALE 1.e15
#define MIN_SCALE 1.e-15
#define MIN_ASPECT 1.e-9

/* The largest font for most text, and for text with characters from U+F000 up. An image of a
 * character with the pixels of a recording can have 32767 on a side. With more, cairo has an
 * error and then frees memory twice when it completes a PDF file. Most characters are up to
 * 3.4 times as wide or high as the font, and some of the last ones about 8 times. */
#define MAX_FONT 8000.
#define MAX_FONT_OF_LAST 3500.

/* The first byte in UTF-8 of the characters from U+F000 up is this or more, and no other is */
#define FIRST_BYTE_OF_LAST 0xef

/* How much the sides of a font can differ by rounding, relative to its size */
#define FONT_ERROR 1.e-6

/* Pixels for a unit of the device, along an axis. There are 100 to the inch in an image of a
 * page, and 300 in a bitmap that is in an SVG file. */
#define FINENESS 0.1
#define FINENESS_OF_BITMAP 0.3

/* How much less a pixel of a character takes than one of an image */
#define PIXEL_OF_CHARACTER 0.0625

/* The bytes of memory that cairo takes for a point and for a pixel. The time goes with them.
 * For lines and text it is about a second for 1e9. For images that a file has to have as
 * compressed pixels it is more, up to ten times that for a continued one of noise. */
#define BYTES_PER_POINT 220.
#define BYTES_PER_PIXEL 8.

/* The time for each row of pixels that is crossed by an edge of the area which a path paints.
 * It is longer if there are many edges in a row, as cairo sorts them, up to that of the second
 * one. This only counts for bitmaps. A PDF or SVG file has the path instead, and on the pixels
 * of a window a line through many samples also takes long when a program draws it. */
#define BYTES_PER_CROSSING 25.
#define MAX_BYTES_PER_CROSSING 1000.
#define BYTES_PER_EDGE_IN_ROW 0.05

/* The time for a pixel of a bitmap that has the color of a path or of the paper */
#define BYTES_PER_PAINTED_PIXEL 1.

/* The bytes for a character that is drawn for the first time with a font. In a PDF or SVG
 * file each has an outline, for which cairo also makes an image of it that has the pixels
 * of the recording. That takes these bytes for the square of a unit of the device in the box
 * around the font. */
#define BYTES_PER_OUTLINE 13000.
#define BYTES_PER_AREA_OF_OUTLINE 2.

/* When an image is made larger, cairo calculates a filter for it each time that it draws it
 * on pixels. The time for that goes with the square of how many of them a pixel of the image
 * has along each axis, up to 127. This is for each axis. */
#define BYTES_PER_FILTER 500.
#define MAX_ENLARGEMENT 127.

/* To find a pixel of an image that is repeated, pixman goes back by one repetition after the
 * other. This is for each of those that cover the area along an axis, and for each pixel of
 * the image and of the page in that area. */
#define BYTES_PER_REPETITION 3.

/* An SVG file cannot have an image that is continued beyond its sides, unless it is repeated.
 * Instead it has a bitmap of each rectangle in the area where such images are painted, for
 * which all steps that reach into it are drawn again. If the page is painted in parts only
 * those of the same part are, but this counts all. This is what each bitmap takes for itself,
 * and for each step in it. */
#define BYTES_PER_BITMAP 1.e6
#define BYTES_PER_STEP_IN_BITMAP 1000.
#define MAX_BITMAPS 1000

/* The longest side of a bitmap, with not quite the 32767 pixels that cairo can have. After a
 * longer one another of those images ends the program. */
#define MAX_SIDE_OF_BITMAP 1.e5

/* A PDF file has an image of the whole area where one is padded. Cairo rounds that outwards to
 * the units of a recording, which are less than this, and cannot have more pixels on a side.
 * With more it has an error, and then frees memory twice when it completes the file. */
#define UNIT_OF_RECORDING 1.
#define MAX_SIDE_OF_PADDED 32760.

/* The largest page with bitmaps. When cairo looks for the steps that reach into one, it has
 * areas as integers of 32 bits, in the square of a unit of a recording. With 2^31 or more it
 * goes on until there is no memory. */
#define MAX_PAGE_WITH_BITMAPS 1.6e9

/* The time for a mark on a PDF page goes with the number of rectangles in the area that all
 * marks before it cover, in whole points. This is for each of them. On a page of a usual size
 * they join, so that there are few: up to one for this area, in the square of a unit of the
 * device. An SVG page with many marks is painted in parts and does not take that time, but has
 * the same rule. */
#define BYTES_PER_RECTANGLE 2.5
#define AREA_PER_RECTANGLE 1.e6

/* The largest side of most characters, relative to the font */
#define SIDE_OF_CHARACTER 3.4

/* How many of these bytes any list can take, and how many more for each byte of its pages. A
 * circle takes about 12 of its bytes, and 30000 of these. */
#define MAX_BYTES 8.e8
#define MAX_BYTES_PER_BYTE 4000.

/* The memory that a list can have at any time, while it is read or drawn. The program that
 * drew the page had about as much, so a long list can have more than a short one, but none
 * can have more than the last of these. */
#define MAX_MEMORY 7.e8
#define MAX_MEMORY_PER_BYTE 400.
#define MAX_MEMORY_OF_ANY 2.e9

/* What there is as long as the list: its bytes and those of the file that has it, in several
 * forms; its records, and a byte of those that have points; an element of data in the path of
 * its own that a step has; and the pixels of pictures, with color indices */
#define MEMORY_PER_BYTE 4.
#define MEMORY_PER_RECORD 250.
#define MEMORY_PER_BYTE_OF_POINTS 16.
#define MEMORY_PER_ELEMENT 16.
#define MEMORY_PER_PIXEL 6.

/* What there is until a page is written: what cairo has and writes for each line, for any
 * other path or image, for an element of data in a path, and for a piece of text; for the
 * square of a unit of the device in bitmaps; and for each pixel of an image that is repeated
 * or continued, which a PDF file has. The estimate for a page of marks is up to 1.3 times
 * what it takes. */
#define MEMORY_PER_DRAWN_LINE 2900.
#define MEMORY_PER_DRAWN 1900.
#define MEMORY_PER_DRAWN_ELEMENT 40.
#define MEMORY_PER_DRAWN_PIECE 1100.
#define MEMORY_PER_AREA_OF_BITMAPS 0.5
#define MEMORY_PER_CONTINUED_PIXEL 4.

/* The pixels of pictures as text, which an SVG file has them as: 4 characters for the 3 bytes
 * of a pixel of noise, twice */
#define MEMORY_PER_PIXEL_AS_TEXT 8.

/* What there is while a picture is read, for each pixel */
#define MEMORY_PER_PIXEL_READ 4.

/* How much of the bytes for a solid line there is at the same time, which is not all of them
 * as few of its corners are as round as an end */
#define MEMORY_OF_SOLID_LINE 0.6

/*************************************************************
 *
 *  Sound steps
 *
 *************************************************************/

/* The most that a matrix can make a distance longer, or up to 1.4 times that */
static double
_giza_scale (const cairo_matrix_t *matrix)
{
  return hypot (hypot (matrix->xx, matrix->yx), hypot (matrix->xy, matrix->yy));
}

/* Whether cairo can use a matrix, and its inverse */
static int
_giza_is_sound_matrix (const cairo_matrix_t *matrix)
{
  const double scale = _giza_scale (matrix);
  const double area = fabs (matrix->xx * matrix->yy - matrix->yx * matrix->xy);

  return scale >= MIN_SCALE && scale <= MAX_SCALE && area >= MIN_ASPECT * scale * scale
    && fabs (matrix->x0) <= MAX_SCALE && fabs (matrix->y0) <= MAX_SCALE;
}

/* Whether a font has the same size in both directions, at any angle, and is not too large
 * for some text. A character can have no size. */
static int
_giza_is_sound_font (const cairo_matrix_t *matrix, const giza_step_t *step)
{
  const double size = hypot (matrix->xx, matrix->yx);
  const size_t length = _giza_text_size (step);
  size_t i = 0;

  while (i < length && (unsigned char) step->text[i] < FIRST_BYTE_OF_LAST)
    i++;
  return size <= (i < length ? MAX_FONT_OF_LAST : MAX_FONT)
    && fabs (matrix->xx - matrix->yy) <= FONT_ERROR * size
    && fabs (matrix->yx + matrix->xy) <= FONT_ERROR * size
    && matrix->x0 == 0. && matrix->y0 == 0. && (size == 0. || size >= MIN_SCALE);
}

/* Whether each piece of some text is in UTF-8. Cairo draws nothing more after one that is
 * not. */
static int
_giza_is_sound_text (const giza_step_t *step)
{
  int i, j, size;

  for (i = 0; i < step->npieces; i++)
    for (j = 0; j < step->pieces[i].length; j += size)
      {
        size = _giza_utf8_size (step->text + step->pieces[i].start + j);
        if (size == 0)
          return 0;
      }
  return 1;
}

static int
_giza_is_identity (const cairo_matrix_t *matrix)
{
  return matrix->xx == 1. && matrix->yx == 0. && matrix->xy == 0. && matrix->yy == 1.
    && matrix->x0 == 0. && matrix->y0 == 0.;
}

/**
 * Whether a coordinate is one that cairo can have, which is so if it is not further from 0
 * than 2^23 units of a recording
 */
int
_giza_is_sound_place (double x)
{
  return fabs (x) <= 8388608. / GIZA_RECORDED_PER_UNIT;
}

/**
 * Whether a page has a size that a device can have
 */
int
_giza_is_sound_page (double width, double height)
{
  return 1000. * width >= 0.5 && 1000. * height >= 0.5
    && _giza_is_sound_place (1000. * width) && _giza_is_sound_place (1000. * height);
}

/**
 * Whether a step is one that giza writes: lines and text have the units of the device, cairo
 * can use the font and the matrix of an image, and everything is painted over what is there
 */
int
_giza_is_sound_step (const giza_step_t *step)
{
  const giza_step_pen_t *pen = step->pen;
  int i;

  if (pen->op != CAIRO_OPERATOR_OVER || !_giza_is_sound_place (pen->clip.x1)
      || !_giza_is_sound_place (pen->clip.y1) || !_giza_is_sound_place (pen->clip.x2)
      || !_giza_is_sound_place (pen->clip.y2))
    return 0;
  for (i = 0; i < step->npieces; i++)
    if (!_giza_is_sound_place (step->pieces[i].x) || !_giza_is_sound_place (step->pieces[i].y))
      return 0;

  switch (step->kind)
    {
    case GIZA_STEP_LINE:
      return _giza_is_identity (&pen->matrix);
    case GIZA_STEP_TEXT:
      /* the size and the angle are in the font */
      return _giza_is_identity (&pen->matrix)
        && _giza_is_sound_font (&step->font->matrix, step) && _giza_is_sound_text (step);
    case GIZA_STEP_IMAGE:
      return _giza_is_sound_matrix (&pen->matrix);
    case GIZA_STEP_FILL:
    case GIZA_STEP_CLEAR:
      break;                   /* these do not use the matrix */
    }
  return 1;
}

/*************************************************************
 *
 *  What steps take
 *
 *************************************************************/

/* How many bytes a list can take whose pages have some number of bytes */
static double
_giza_most_bytes (size_t length)
{
  return MAX_BYTES + MAX_BYTES_PER_BYTE * (double) length;
}

/* The same for the memory that it can have at any time */
static double
_giza_most_memory (size_t length)
{
  return MIN (MAX_MEMORY + MAX_MEMORY_PER_BYTE * (double) length, MAX_MEMORY_OF_ANY);
}

/* Whether that is known and what has been added is more, so that nothing more has to be */
static int
_giza_is_over (const giza_costs_t *costs)
{
  return costs->limit > 0. && costs->bytes + costs->bytes_in_svg > costs->limit;
}

/* The area that is in two boxes. It can be inside out if there is none. */
static giza_box_t
_giza_common_box (const giza_box_t *a, const giza_box_t *b)
{
  const giza_box_t box = {
    MAX (a->x1, b->x1), MAX (a->y1, b->y1), MIN (a->x2, b->x2), MIN (a->y2, b->y2)
  };

  return box;
}

static double
_giza_area (const giza_box_t *box)
{
  return MAX (0., box->x2 - box->x1) * MAX (0., box->y2 - box->y1);
}

/* The box around the points of a path. It is inside out if there are none. */
static giza_box_t
_giza_path_box (const cairo_path_t *path)
{
  giza_box_t box = { HUGE_VAL, HUGE_VAL, -HUGE_VAL, -HUGE_VAL };
  int i, j;

  for (i = 0; i < path->num_data; i += path->data[i].header.length)
    for (j = 1; j < path->data[i].header.length; j++)
      {
        const cairo_path_data_t *data = &path->data[i + j];

        box.x1 = MIN (box.x1, data->point.x);
        box.y1 = MIN (box.y1, data->point.y);
        box.x2 = MAX (box.x2, data->point.x);
        box.y2 = MAX (box.y2, data->point.y);
      }
  return box;
}

/* The part of a page that a step can change. That of text is where its characters can be. */
static giza_box_t
_giza_painted_box (const giza_costs_t *costs, const giza_step_t *step)
{
  const giza_box_t page = { 0., 0., costs->width, costs->height };
  giza_box_t box = step->pen->clip;
  int i;

  if (step->kind == GIZA_STEP_CLEAR)
    return page;

  if (step->kind == GIZA_STEP_LINE || step->kind == GIZA_STEP_FILL)
    {
      const double reach = step->kind == GIZA_STEP_LINE ? _giza_pen_radius (step->pen) : 0.;
      giza_box_t path = _giza_path_box (&step->path->cairo);

      path.x1 -= reach;
      path.y1 -= reach;
      path.x2 += reach;
      path.y2 += reach;
      box = _giza_common_box (&box, &path);
    }
  if (step->kind == GIZA_STEP_TEXT)
    {
      const cairo_matrix_t *matrix = &step->font->matrix;
      const double size = hypot (matrix->xx, matrix->yx);
      giza_box_t text = { HUGE_VAL, HUGE_VAL, -HUGE_VAL, -HUGE_VAL };

      for (i = 0; i < step->npieces; i++)
        {
          const giza_step_piece_t *piece = &step->pieces[i];
          const double reach = size * SIDE_OF_CHARACTER * (piece->length + 1);

          text.x1 = MIN (text.x1, piece->x - reach);
          text.y1 = MIN (text.y1, piece->y - reach);
          text.x2 = MAX (text.x2, piece->x + reach);
          text.y2 = MAX (text.y2, piece->y + reach);
        }
      box = _giza_common_box (&box, &text);
    }
  return _giza_common_box (&box, &page);
}

/* The points of each line that a curve is made of, one on each side */
#define POINTS_PER_LINE_OF_CURVE 2.

/* The points of a line for each of its corners and ends, which are round. The wider it is,
 * the more there are. */
static double
_giza_points_of_corner (double line_width)
{
  return 2. + 2. * sqrt (line_width);
}

/* What cairo makes of a path: its lines, the points of the area that is painted, how far all
 * edges of that go up or down on the page, and its size if it is that of lines, in the units
 * of the device */
typedef struct
{
  double nlines, points, height, size;
} giza_area_t;

/* Finds that for the lines of a path which are drawn with a pen, or for the area inside of
 * them if that is NULL */
static giza_area_t
_giza_find_area (const giza_costs_t *costs, const cairo_path_t *path,
                 const giza_step_pen_t *pen)
{
  const double corner = pen ? _giza_points_of_corner (pen->line_width) : 1.;
  const double end = pen ? 4. * MIN (pen->line_width, costs->height) : 0.;
  const double nsides = pen ? 2. : 1.;
  giza_area_t area = { 0., 0., 0., 0. };
  double x = 0., y = 0., start_x = 0., start_y = 0., period = 0.;
  int i, j;

  for (i = 0; pen && i < pen->ndashes; i++)
    period += pen->dashes[i];

  for (i = 0; i < path->num_data; i += path->data[i].header.length)
    {
      const cairo_path_data_t *data = &path->data[i];
      const int n = data->header.type == CAIRO_PATH_CURVE_TO
        ? _giza_lines_of_curve (x, y, &data[1]) : 1;
      double length = 0., height = 0., npieces = 0.;

      if (data->header.type == CAIRO_PATH_CLOSE_PATH)
        {
          length = hypot (start_x - x, start_y - y);
          height = MIN (fabs (start_y - y), costs->height);
          x = start_x;
          y = start_y;
        }
      for (j = 1; j < data->header.length; j++)
        {
          length += hypot (data[j].point.x - x, data[j].point.y - y);
          height += MIN (fabs (data[j].point.y - y), costs->height);
          x = data[j].point.x;
          y = data[j].point.y;
        }
      if (data->header.type == CAIRO_PATH_MOVE_TO)
        {
          length = height = 0.;
          start_x = x;
          start_y = y;
        }

      /* also those beyond the page: cairo looks for the limits of all of them */
      if (period > 0.)
        npieces = 0.5 * pen->ndashes * length / period;
      area.nlines += n;
      /* a curve turns a little at each of its lines, and about as much as a corner in all */
      area.points += (1. + npieces) * corner + (n - 1) * POINTS_PER_LINE_OF_CURVE;
      area.height += nsides * height + (1. + npieces) * end;
      if (pen)
        area.size += (MIN (length, costs->width + costs->height) + pen->line_width)
          * pen->line_width;
    }
  return area;
}

/* Characters are only looked for in so many places of the table. So the time does not depend
 * on which they are. */
#define MAX_TRIES 64

/* Where a character of a font is in the table, or where it goes, or NULL if there is no place
 * for it */
static uint64_t *
_giza_find_drawn (uint64_t *drawn, size_t size, uint64_t key)
{
  size_t i = (size_t) (key * UINT64_C (0x9e3779b97f4a7c15) >> 32) & (size - 1);
  int n;

  for (n = 0; n < MAX_TRIES; n++, i = (i + 1) & (size - 1))
    if (drawn[i] == 0 || drawn[i] == key)
      return &drawn[i];
  return NULL;
}

/* Whether a character is drawn for the first time with a font, from now on not any more. One
 * that has no place in the table always is. Returns -1 without memory. */
static int
_giza_is_first (giza_costs_t *costs, uint32_t font, uint32_t character)
{
  const uint64_t key = ((uint64_t) font + 1) << 32 | character;
  uint64_t *place;
  size_t i;

  if (2 * costs->ndrawn >= costs->size)
    {
      const size_t size = costs->size > 0 ? 2 * costs->size : 256;
      uint64_t *drawn = calloc (size, sizeof (*drawn));

      if (!drawn)
        return -1;
      for (i = 0; i < costs->size; i++)
        {
          const uint64_t old = costs->drawn[i];

          place = old != 0 ? _giza_find_drawn (drawn, size, old) : NULL;
          if (place)
            *place = old;
        }
      free (costs->drawn);
      costs->drawn = drawn;
      costs->size = size;
    }

  place = _giza_find_drawn (costs->drawn, costs->size, key);
  if (place && *place == key)
    return 0;
  if (place)
    {
      *place = key;
      costs->ndrawn++;
    }
  return 1;
}

/* The pixels in the square of a unit of the device */
static double
_giza_pixels_per_area (const giza_costs_t *costs)
{
  const double fineness = costs->is_bitmap ? FINENESS_OF_BITMAP : FINENESS;

  return fineness * fineness;
}

/* Adds what text takes, up to the limit. Returns 0, or GIZA_SAVED_NO_MEMORY. */
static int
_giza_add_text_costs (giza_costs_t *costs, const giza_step_t *step, uint32_t font)
{
  const cairo_matrix_t *matrix = &step->font->matrix;
  const double area = (fabs (matrix->xx) + fabs (matrix->xy))
    * (fabs (matrix->yx) + fabs (matrix->yy));
  const double npixels = area * _giza_pixels_per_area (costs);
  const double drawn = (1. + npixels * PIXEL_OF_CHARACTER) * BYTES_PER_PIXEL;
  const double outline = BYTES_PER_OUTLINE + area * BYTES_PER_AREA_OF_OUTLINE;
  int i;

  for (i = 0; i < step->npieces; i++)
    {
      const char *text = step->text + step->pieces[i].start;
      const char *end = text + step->pieces[i].length;

      while (text < end)
        {
          const int size = _giza_utf8_size (text);
          uint32_t character = 0;
          int is_first;

          memcpy (&character, text, (size_t) size);
          text += size;
          is_first = _giza_is_first (costs, font, character);
          if (is_first < 0)
            return GIZA_SAVED_NO_MEMORY;
          costs->bytes += drawn + is_first * outline;
          costs->page += is_first * outline;
          if (_giza_is_over (costs))
            return 0;
        }
    }
  return 0;
}

/* On how many pixels one of an image is painted along an axis of its own, from its area and
 * the length of its side along the other one */
static double
_giza_enlargement (const giza_costs_t *costs, double area, double side)
{
  return MIN (area / side * sqrt (_giza_pixels_per_area (costs)), MAX_ENLARGEMENT);
}

/* Adds what an image takes: its pixels, and those that it is painted on. One that is
 * repeated or extended beyond its sides can take as many as the page has in its units, and
 * a PDF file has them until it is written. */
static void
_giza_add_image_costs (giza_costs_t *costs, const giza_step_t *step)
{
  const giza_box_t *clip = &step->pen->clip;
  const cairo_matrix_t *matrix = &step->pen->matrix;
  const int columns = cairo_image_surface_get_width (step->image->pixels);
  const int rows = cairo_image_surface_get_height (step->image->pixels);
  const double npixels = (double) columns * rows;
  const double width = MAX (0., MIN (clip->x2, costs->width) - MAX (clip->x1, 0.));
  const double height = MAX (0., MIN (clip->y2, costs->height) - MAX (clip->y1, 0.));
  const double area = fabs (matrix->xx * matrix->yy - matrix->yx * matrix->xy);
  const double density = _giza_pixels_per_area (costs);
  double memory = BYTES_PER_PIXEL;
  double n;

  if (step->image->extend == CAIRO_EXTEND_NONE)
    n = npixels + density * MIN (width * height, npixels * area);
  else
    {
      /* the pixels of the image that would cover the area, along each of its axes */
      const double w = width + 2. * UNIT_OF_RECORDING, h = height + 2. * UNIT_OF_RECORDING;
      const double x = (fabs (matrix->yy) * w + fabs (matrix->xy) * h) / area;
      const double y = (fabs (matrix->yx) * w + fabs (matrix->xx) * h) / area;
      const double painted = density * width * height + x * y;

      n = 4. * npixels + painted;
      /* one copy stays with the page */
      memory = MEMORY_PER_CONTINUED_PIXEL;
      costs->page += n * memory;
      if (step->image->extend == CAIRO_EXTEND_REPEAT)
        costs->bytes += painted * (x / columns + y / rows) * BYTES_PER_REPETITION;
      if (step->image->extend == CAIRO_EXTEND_PAD && MAX (x, y) > MAX_SIDE_OF_PADDED)
        costs->bytes = HUGE_VAL;
    }
  costs->bytes += n * BYTES_PER_PIXEL;
  costs->step = MAX (costs->step, n * memory);

  if (step->image->filter == CAIRO_FILTER_BEST)
    {
      const double x = _giza_enlargement (costs, area, hypot (matrix->xy, matrix->yy));
      const double y = _giza_enlargement (costs, area, hypot (matrix->xx, matrix->yx));

      costs->bytes += (x * x + y * y) * BYTES_PER_FILTER;
    }
}

/**
 * Starts with a list whose pages have some number of bytes. It is not known while a list is
 * written.
 */
void
_giza_start_costs (giza_costs_t *costs, size_t length)
{
  memset (costs, 0, sizeof (*costs));
  costs->limit = _giza_most_bytes (length);
}

/**
 * Starts with a page, whose size is in inches
 */
void
_giza_start_page_costs (giza_costs_t *costs, double width, double height)
{
  costs->width = 1000. * width;
  costs->height = 1000. * height;
}

/* Whether an image is continued in a way that an SVG file cannot have */
static int
_giza_is_continued (const giza_step_t *step)
{
  return step->kind == GIZA_STEP_IMAGE && step->image->extend != CAIRO_EXTEND_NONE
    && step->image->extend != CAIRO_EXTEND_REPEAT;
}

/* The area of a page that has bitmaps in an SVG file. It is NULL if there are none, and has an
 * error if there is no memory. No list can have as many of its rectangles as MAX_BITMAPS, and
 * then there can be more. */
static cairo_region_t *
_giza_find_bitmaps (const giza_costs_t *costs, const giza_drawing_t *drawing)
{
  cairo_region_t *region = NULL;
  int i;

  for (i = 0; i < drawing->nsteps; i++)
    if (_giza_is_continued (&drawing->steps[i]))
      {
        const giza_box_t box = _giza_painted_box (costs, &drawing->steps[i]);

        if (_giza_area (&box) > 0.)
          {
            const int x = (int) floor (box.x1), y = (int) floor (box.y1);
            const cairo_rectangle_int_t extents = {
              x, y, (int) ceil (box.x2) - x, (int) ceil (box.y2) - y
            };

            if (!region)
              region = cairo_region_create ();
            if (cairo_region_union_rectangle (region, &extents) != CAIRO_STATUS_SUCCESS
                || cairo_region_num_rectangles (region) >= MAX_BITMAPS)
              break;
          }
      }
  return region;
}

/* Adds what a step takes for the bitmaps that it reaches into, for each of which it is drawn
 * again. Returns 0, or GIZA_SAVED_NO_MEMORY. */
static int
_giza_add_step_in_bitmaps (giza_costs_t *costs, const giza_step_t *step,
                           const giza_box_t *bitmaps, int n)
{
  const giza_box_t box = _giza_painted_box (costs, step);
  giza_costs_t again;
  int i, error = 0;

  memset (&again, 0, sizeof (again));
  again.width = costs->width;
  again.height = costs->height;
  again.is_bitmap = 1;
  again.limit = costs->limit;
  for (i = 0; i < n && !error; i++)
    {
      const giza_box_t common = _giza_common_box (&box, &bitmaps[i]);

      if (_giza_area (&common) == 0.)
        continue;
      if (again.bytes == 0.)
        {
          error = _giza_add_step_costs (&again, step, 0);
          again.bytes += BYTES_PER_STEP_IN_BITMAP;
        }
      costs->bytes_in_svg += again.bytes;
    }
  _giza_free_costs (&again);
  return error;
}

/* Adds what a page takes in an SVG file because of images that are continued beyond their
 * sides, up to the limit, and finds the area of the bitmaps. Returns 0, or
 * GIZA_SAVED_NO_MEMORY. */
static int
_giza_add_bitmap_costs (giza_costs_t *costs, const giza_drawing_t *drawing, double *area)
{
  cairo_region_t *region = _giza_find_bitmaps (costs, drawing);
  const int n = region ? cairo_region_num_rectangles (region) : 0;
  int error = region && cairo_region_status (region) ? GIZA_SAVED_NO_MEMORY : 0;
  int too_much = n >= MAX_BITMAPS || costs->width * costs->height > MAX_PAGE_WITH_BITMAPS;
  giza_box_t *bitmaps = n > 0 ? malloc ((size_t) n * sizeof (*bitmaps)) : NULL;
  int i;

  if (n > 0 && !bitmaps)
    error = GIZA_SAVED_NO_MEMORY;
  for (i = 0; i < n && !error; i++)
    {
      cairo_rectangle_int_t extents;

      cairo_region_get_rectangle (region, i, &extents);
      bitmaps[i].x1 = extents.x;
      bitmaps[i].y1 = extents.y;
      bitmaps[i].x2 = (double) extents.x + extents.width;
      bitmaps[i].y2 = (double) extents.y + extents.height;
      *area += _giza_area (&bitmaps[i]);
      costs->bytes_in_svg += BYTES_PER_BITMAP;
      too_much |= MAX (extents.width, extents.height) > MAX_SIDE_OF_BITMAP;
    }
  if (n > 0 && too_much)
    costs->bytes_in_svg = HUGE_VAL;
  else
    for (i = 0; i < drawing->nsteps && n > 0 && !error && !_giza_is_over (costs); i++)
      error = _giza_add_step_in_bitmaps (costs, &drawing->steps[i], bitmaps, n);

  free (bitmaps);
  cairo_region_destroy (region);
  return error;
}

/* The bytes for the rectangles that cover the marks of a page. There is one more with each
 * mark, up to the most that there can be. */
static double
_giza_covered_bytes (const giza_costs_t *costs, const giza_drawing_t *drawing)
{
  const double most = costs->width * costs->height / AREA_PER_RECTANGLE;
  double nmarks = 0., few;
  int i;

  for (i = 0; i < drawing->nsteps; i++)
    nmarks += _giza_count_marks (&drawing->steps[i]);
  few = MIN (nmarks, most);
  return (0.5 * few * few + (nmarks - few) * most) * BYTES_PER_RECTANGLE;
}

/**
 * Ends with a page, all of whose steps have been added, and are sound. The drawing is NULL if
 * no list can have the page. The costs stay. Returns 0, or GIZA_SAVED_NO_MEMORY.
 */
int
_giza_end_page_costs (giza_costs_t *costs, const giza_drawing_t *drawing)
{
  double area = 0.;
  const int error = drawing ? _giza_add_bitmap_costs (costs, drawing, &area) : 0;

  if (drawing)
    costs->bytes += _giza_covered_bytes (costs, drawing);
  costs->most = MAX (costs->most, costs->page + costs->step);
  costs->most_in_svg = MAX (costs->most_in_svg, costs->page + costs->step
                            + costs->page_in_svg + area * MEMORY_PER_AREA_OF_BITMAPS);
  costs->page = costs->page_in_svg = costs->step = 0.;
  free (costs->drawn);
  costs->drawn = NULL;
  costs->ndrawn = costs->size = 0;
  return error;
}

/**
 * Frees what the costs have, which then are those of no page
 */
void
_giza_free_costs (giza_costs_t *costs)
{
  int i;

  free (costs->drawn);
  for (i = 0; i < costs->nfaces; i++)
    free (costs->faces[i].family);
  memset (costs, 0, sizeof (*costs));
}

static int
_giza_same_face (const giza_step_font_t *font, const char *family, int slant, int weight)
{
  return strcmp (font->family, family) == 0 && (int) font->slant == slant
    && (int) font->weight == weight;
}

/* Whether a font is drawn with outlines in one color. Any other is an image, which cairo makes
 * for each step again, and with all pixels of a PDF or SVG page. That takes up to 260 bytes
 * for the square of a unit of the device. It takes some milliseconds to find out, and a
 * program has few faces, so it is kept for the last ones. */
static int
_giza_may_have_outlines (const giza_step_font_t *font)
{
  static struct
  {
    char family[100];
    int slant, weight, has_outlines;
  } last[8];
  static int next;
  const int n = sizeof (last) / sizeof (last[0]);
  int i, has_outlines;

  for (i = 0; i < n && font->family[0]; i++)
    if (_giza_same_face (font, last[i].family, last[i].slant, last[i].weight))
      return last[i].has_outlines;

  has_outlines = _giza_has_outlines (font->family, font->slant, font->weight);
  if (strlen (font->family) < sizeof (last[0].family))
    {
      strcpy (last[next].family, font->family);
      last[next].slant = (int) font->slant;
      last[next].weight = (int) font->weight;
      last[next].has_outlines = has_outlines;
      next = (next + 1) % n;
    }
  return has_outlines;
}

/**
 * Adds a font. There can be many that differ only in their size and angle, but not many
 * faces: each has to be looked for on the system, and giza keeps it. Returns 0,
 * GIZA_SAVED_TOO_MUCH or GIZA_SAVED_FONT_FILE if a list cannot have the font, or
 * GIZA_SAVED_NO_MEMORY.
 */
int
_giza_add_font_costs (giza_costs_t *costs, const giza_step_font_t *font)
{
  giza_face_t *face;
  int i;

  if (font->from_file)
    return GIZA_SAVED_FONT_FILE;
  for (i = 0; i < costs->nfaces; i++)
    if (_giza_same_face (font, costs->faces[i].family, (int) costs->faces[i].slant,
                         (int) costs->faces[i].weight))
      return 0;
  if (costs->nfaces == GIZA_MAX_FACES || !_giza_may_have_outlines (font))
    return GIZA_SAVED_TOO_MUCH;

  face = &costs->faces[costs->nfaces];
  face->family = strdup (font->family);
  if (!face->family)
    return GIZA_SAVED_NO_MEMORY;
  face->slant = font->slant;
  face->weight = font->weight;
  costs->nfaces++;
  return 0;
}

/**
 * Adds what it takes to have an image, whether it is drawn or not
 */
void
_giza_add_picture_costs (giza_costs_t *costs, int width, int height)
{
  const double n = (double) width * height;

  costs->bytes += n * BYTES_PER_PIXEL;
  costs->kept += n * MEMORY_PER_PIXEL;
  costs->page_in_svg += n * MEMORY_PER_PIXEL_AS_TEXT;
  costs->step = MAX (costs->step, n * MEMORY_PER_PIXEL_READ);
}

/**
 * Adds what it takes to have a record that is not a picture. One that has points, which is
 * a path or a text, has more for each byte of its contents. While it is read it can have
 * twice as much memory.
 */
void
_giza_add_record_costs (giza_costs_t *costs, size_t length, int has_points)
{
  const double memory = MEMORY_PER_RECORD
    + (has_points ? MEMORY_PER_BYTE_OF_POINTS * (double) length : 0.);

  costs->kept += memory;
  costs->step = MAX (costs->step, memory);
}

/* Adds the memory for a path that a step has, and for drawing it. A short one can be its own. */
static void
_giza_add_path_memory (giza_costs_t *costs, const cairo_path_t *path, double drawn)
{
  costs->kept += MIN (path->num_data, GIZA_MAX_SHAPE) * MEMORY_PER_ELEMENT;
  costs->page += drawn + path->num_data * MEMORY_PER_DRAWN_ELEMENT;
}

/* Adds what the area takes that a step paints with a path, of which some part is there at the
 * same time */
static void
_giza_add_area_costs (giza_costs_t *costs, const giza_step_t *step, const giza_area_t *area,
                      double part)
{
  const double memory = area->points * BYTES_PER_POINT;

  costs->bytes += memory;
  costs->step = MAX (costs->step, part * memory);
  if (costs->is_bitmap)
    {
      const giza_box_t box = _giza_painted_box (costs, step);
      const double nedges = area->height / MAX (box.y2 - box.y1, 1. / FINENESS_OF_BITMAP);
      double size = _giza_area (&box);

      if (step->kind == GIZA_STEP_LINE && !step->outline)
        size = MIN (size, area->size);
      costs->bytes += area->height * FINENESS_OF_BITMAP
        * MIN (BYTES_PER_CROSSING + nedges * BYTES_PER_EDGE_IN_ROW, MAX_BYTES_PER_CROSSING)
        + size * _giza_pixels_per_area (costs) * BYTES_PER_PAINTED_PIXEL;
    }
}

/**
 * Adds what it takes to draw a step, which has to be sound. If it is text, its font has a
 * number that no other font of the page has. Returns 0, or GIZA_SAVED_NO_MEMORY.
 */
int
_giza_add_step_costs (giza_costs_t *costs, const giza_step_t *step, uint32_t font)
{
  giza_area_t area, outline;

  switch (step->kind)
    {
    case GIZA_STEP_LINE:
      area = _giza_find_area (costs, &step->path->cairo, step->pen);
      _giza_add_path_memory (costs, &step->path->cairo, MEMORY_PER_DRAWN_LINE);
      if (step->outline)
        {
          outline = _giza_find_area (costs, &step->outline->cairo, NULL);
          _giza_add_path_memory (costs, &step->outline->cairo, MEMORY_PER_DRAWN);
          /* each line can cross each side */
          area.points += outline.points + area.nlines * outline.nlines;
          area.height += outline.height;
        }
      _giza_add_area_costs (costs, step, &area, step->pen->ndashes == 0 && !step->outline
                            ? MEMORY_OF_SOLID_LINE : 1.);
      break;
    case GIZA_STEP_FILL:
      area = _giza_find_area (costs, &step->path->cairo, NULL);
      _giza_add_path_memory (costs, &step->path->cairo, MEMORY_PER_DRAWN);
      _giza_add_area_costs (costs, step, &area, 1.);
      break;
    case GIZA_STEP_TEXT:
      costs->page += step->npieces * MEMORY_PER_DRAWN_PIECE;
      return _giza_add_text_costs (costs, step, font);
    case GIZA_STEP_IMAGE:
      _giza_add_image_costs (costs, step);
      costs->page += MEMORY_PER_DRAWN;
      break;
    case GIZA_STEP_CLEAR:
      costs->page += MEMORY_PER_DRAWN;
      if (costs->is_bitmap)
        costs->bytes += costs->width * costs->height * _giza_pixels_per_area (costs)
          * BYTES_PER_PAINTED_PIXEL;
      break;
    }
  return 0;
}

/**
 * Whether a list whose pages have some number of bytes can have what has been added up. An
 * SVG file takes more than others.
 */
int
_giza_costs_are_fine (const giza_costs_t *costs, int is_svg, size_t length)
{
  const double bytes = costs->bytes + (is_svg ? costs->bytes_in_svg : 0.);
  const double most = MAX (is_svg ? costs->most_in_svg : costs->most,
                           costs->page + costs->step + (is_svg ? costs->page_in_svg : 0.));

  return bytes <= _giza_most_bytes (length)
    && MEMORY_PER_BYTE * (double) length + costs->kept + most <= _giza_most_memory (length);
}
