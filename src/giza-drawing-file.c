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
 * The list of steps that a PDF or SVG file carries. What cairo has written cannot be
 * added to, but a program that has the list can add steps to it and write the whole file
 * again. A list that has been read is as good as the one that was written: each number
 * and each pixel is the same.
 *
 * The bytes of a list
 * -------------------
 *
 * An integer of 32 bits has its lowest byte first. So has a real number, which is an IEEE
 * number of 64 bits. An integer without a given size has up to 32 bits, in groups of 7
 * with the lowest first: each is a byte, to which 128 is added if another one follows. A
 * signed integer n is written as the integer 2 n, or -2 n - 1 if it is negative.
 *
 *   "GIZADRAW"
 *   version             32 bits: 2 if there is a record 10 or a line inside of a path by the
 *                       even-odd rule, which version 1 does not have, and otherwise 1
 *   length              32 bits: the number of bytes that follow the checksum
 *   checksum            32 bits: FNV-1a of those bytes
 *   number of pages     32 bits: at least 1
 *
 * Then for each page
 *
 *   width, height       real, in inches
 *   hole removed        1 byte: 1 if the page counts as drawn on without any step
 *   number of records   32 bits
 *
 * and for each record its type in 1 byte, the length of its contents as an integer, and
 * the contents. Records 1 to 4 are what steps are made of. A later record refers to one by
 * its number, an integer: how many records of the same type are before it on the page. The
 * enumerations of cairo have a byte each, with cairo's values.
 *
 *   1 pen       color index, signed; red, green, blue, alpha, real; operator, ends and
 *               corners of lines; clip as x1, y1, x2, y2, matrix as xx, yx, xy, yy, x0,
 *               y0, line width, miter limit, real; the number of dashes in 1 byte, their
 *               lengths, and how far into the first of them a line starts, real
 *   2 font      slant, weight; matrix, real; the name of the family up to the end, which is
 *               never taken for that of a file
 *   3 path      its form in 1 byte; the first point, unless it is a shape; elements up to
 *               the end
 *   4 picture   width, height, integers; extend, filter; 1 byte that is not 0 if some of
 *               its pixels are transparent by themselves; its form in 1 byte; pixels
 *   5 line      pen; path; 1 byte that is not 0 if the path follows that it is drawn inside
 *               of: 1 for the winding rule, and 2 for the even-odd rule
 *   6 fill      pen; path, which is filled by the winding rule
 *   7 text      pen; font; the number of pieces, an integer; the form of the points in 1
 *               byte; for each piece the point where it starts, and its number of bytes, an
 *               integer; the characters of all the pieces in UTF-8 up to the end
 *   8 image     pen; picture
 *   9 clear     pen
 *  10 area      pen; path, which is filled by the even-odd rule
 *
 * Points are in the units of the device, 1/1000 inch. Those of a path or a text are where
 * cairo has them, which is in whole numbers of 1/256 of the units of a recording, of which
 * there are 1152 to the inch. A point has one of these forms:
 *
 *   0 shape     such whole numbers; the difference from the point before it as two signed
 *               integers. The first point is not in the path. Each step that has it gives
 *               the point after the number of the path. So markers share one path. As each
 *               step then gets a path of its own, one with more than GIZA_MAX_SHAPE elements
 *               of cairo_path_data_t is not a shape.
 *   1 placed    the same, but the first point is there, as its difference from 0, 0
 *   2 real      two real numbers, if a point is not in such a place
 *
 * An element of a path is that of cairo. Elements of the same type t that follow each
 * other are the integer 4 n + t, where n is their number, and their points. An element
 * that closes the path is always by itself. The first element is a move, and only its
 * point is given.
 *
 * The pixels of a picture have one of these forms:
 *
 *   0 raw       32 bits for each: alpha, red, green, blue, with blue the lowest
 *   1 table     the number of entries less 1 in 1 byte; for each its color index, an
 *               integer, and its pixel as above; a gray PNG file with the entry of each
 *               pixel. This is for up to 256 color indices with one color each.
 *   2 opaque    a PNG file with red, green and blue; alpha is 255
 *   3 clear     the length of the first of two PNG files, an integer; one with red, green
 *               and blue, and a gray one with alpha. These are the bytes of cairo's
 *               pixels: cairo itself divides them by alpha for a PNG file and multiplies
 *               them again, which does not return all of them.
 *
 * A PNG file has 8 bits for each color, no interlacing, and only the chunks that it needs.
 *
 * A list is not read if it has steps that giza does not write, or that could take too much
 * to draw. The rules for this are in giza-drawing-limits.c, and a page that they do not
 * allow is not written either.
 *
 * How the list is put into a file and found again is in giza-drawing-container.c.
 */

#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-drivers-private.h"
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SIGNATURE "GIZADRAW"
#define VERSION 2

/* The least number of bytes of a page and of a record */
#define MIN_PAGE 21
#define MIN_RECORD 2

typedef enum {
  RECORD_PEN = 1,
  RECORD_FONT = 2,
  RECORD_PATH = 3,
  RECORD_PICTURE = 4,
  RECORD_LINE = 5,
  RECORD_FILL = 6,
  RECORD_TEXT = 7,
  RECORD_IMAGE = 8,
  RECORD_CLEAR = 9,
  RECORD_AREA = 10
} giza_record_t;

/* The number of types that later records can refer to, which are the first ones */
#define N_SHARED 4

enum { POINTS_SHAPE = 0, POINTS_PLACED = 1, POINTS_REAL = 2 };
enum { INSIDE_NOTHING = 0, INSIDE_WINDING = 1, INSIDE_EVEN_ODD = 2 };
enum { PIXELS_RAW = 0, PIXELS_TABLE = 1, PIXELS_OPAQUE = 2, PIXELS_CLEAR = 3 };

/* The largest width and height of an image of cairo */
#define MAX_PIXELS 32767

/* Deflate, with which a PNG file is compressed, makes data no smaller than this */
#define MAX_COMPRESSION 1032

/* Points of each type of element in a path */
static const int points_of[] = { 1, 1, 3, 0 };

/**
 * FNV-1a of some bytes, with the checksum of what is before them
 */
uint32_t
_giza_checksum (uint32_t sum, const unsigned char *data, size_t length)
{
  size_t i;

  for (i = 0; i < length; i++)
    sum = (sum ^ data[i]) * UINT32_C (16777619);
  return sum;
}

/* A coordinate from the whole number of cairo's units that it is, as cairo calculates it */
static double
_giza_from_place (int32_t place)
{
  return place / 256. * (1. / GIZA_RECORDED_PER_UNIT);
}

/* Finds that number. Returns 0 if there is none that gives the same coordinate. */
static int
_giza_find_place (double x, int32_t *place)
{
  const double nearest = round (x * GIZA_RECORDED_PER_UNIT * 256.);

  if (!(fabs (nearest) < 2147483648.))
    return 0;
  *place = (int32_t) nearest;
  return _giza_from_place (*place) == x;
}

/*************************************************************
 *
 *  Writing bytes
 *
 *************************************************************/

/* Gets memory for more bytes. Returns 0 if there is none. */
int
_giza_reserve (giza_bytes_t *bytes, size_t length)
{
  if (!bytes->failed && length > bytes->size - bytes->length)
    {
      const size_t needed = length <= SIZE_MAX - bytes->length ? bytes->length + length : 0;
      const size_t size = MAX (needed, bytes->size + bytes->size / 2);
      unsigned char *longer = needed > 0 ? realloc (bytes->data, size) : NULL;

      if (longer)
        {
          bytes->data = longer;
          bytes->size = size;
        }
      else
        bytes->failed = 1;
    }
  return !bytes->failed;
}

void
_giza_put_bytes (giza_bytes_t *bytes, const void *data, size_t length)
{
  if (length > 0 && _giza_reserve (bytes, length))
    {
      memcpy (bytes->data + bytes->length, data, length);
      bytes->length += length;
    }
}

void
_giza_put_byte (giza_bytes_t *bytes, int value)
{
  const unsigned char byte = (unsigned char) value;

  _giza_put_bytes (bytes, &byte, 1);
}

void
_giza_set_32 (unsigned char *data, uint32_t value)
{
  int i;

  for (i = 0; i < 4; i++)
    data[i] = (unsigned char) (value >> (8 * i));
}

void
_giza_put_32 (giza_bytes_t *bytes, uint32_t value)
{
  unsigned char data[4];

  _giza_set_32 (data, value);
  _giza_put_bytes (bytes, data, sizeof (data));
}

static void
_giza_put_integer (giza_bytes_t *bytes, size_t value)
{
  if (value > UINT32_MAX)
    {
      bytes->failed = 1;
      return;
    }
  for (; value >= 128; value >>= 7)
    _giza_put_byte (bytes, (int) (value & 127) | 128);
  _giza_put_byte (bytes, (int) value);
}

static void
_giza_put_signed (giza_bytes_t *bytes, int32_t value)
{
  const uint32_t twice = 2 * (uint32_t) value;

  _giza_put_integer (bytes, value < 0 ? ~twice : twice);
}

void
_giza_put_real (giza_bytes_t *bytes, double value)
{
  uint64_t bits;

  memcpy (&bits, &value, sizeof (bits));
  _giza_put_32 (bytes, (uint32_t) bits);
  _giza_put_32 (bytes, (uint32_t) (bits >> 32));
}

static void
_giza_put_matrix (giza_bytes_t *bytes, const cairo_matrix_t *matrix)
{
  _giza_put_real (bytes, matrix->xx);
  _giza_put_real (bytes, matrix->yx);
  _giza_put_real (bytes, matrix->xy);
  _giza_put_real (bytes, matrix->yy);
  _giza_put_real (bytes, matrix->x0);
  _giza_put_real (bytes, matrix->y0);
}

/*************************************************************
 *
 *  Writing a page
 *
 *************************************************************/

/* A record that later ones can refer to */
typedef struct {
  int type;                      /* 0 for an empty place of the table */
  uint32_t hash, number;
  size_t start, length;          /* its contents in the list */
  const giza_step_image_t *image;   /* for a picture, which is looked up by its address */
} giza_written_t;

typedef struct {
  giza_bytes_t *list;
  giza_saved_pages_t *pages;     /* which have the list, and add up what it takes to draw it */
  giza_bytes_t contents;         /* of the next record */
  uint32_t nrecords;
  uint32_t numbers[N_SHARED + 1];   /* of the next record of each type */
  giza_written_t *table;         /* a hash table of those that there are */
  size_t size, used;             /* number of its places, a power of 2, and of records */
} giza_writer_t;

/* The next points of a path or a text are relative to this one */
typedef struct {
  int form;
  int32_t x, y;
} giza_origin_t;

/* A path that has been written, and where a step has it if it is a shape */
typedef struct {
  uint32_t number;
  giza_origin_t start;
} giza_path_use_t;

/* Whether most of a record can be points */
static int
_giza_has_points (giza_record_t type)
{
  return type == RECORD_PATH || type == RECORD_TEXT;
}

/* Ends a record, and returns where its contents start in the list */
static size_t
_giza_end_record (giza_writer_t *writer, giza_record_t type)
{
  giza_bytes_t *contents = &writer->contents;

  if (type != RECORD_PICTURE)
    _giza_add_record_costs (&writer->pages->costs, contents->length, _giza_has_points (type));
  _giza_put_byte (writer->list, (int) type);
  _giza_put_integer (writer->list, contents->length);
  _giza_put_bytes (writer->list, contents->data, contents->length);
  writer->list->failed |= contents->failed;
  writer->nrecords++;
  contents->length = 0;
  return writer->list->length;
}

/* The place in the table of the record that is the same as the given one, or the empty
 * place where it goes. The table has at least one empty place. */
static giza_written_t *
_giza_find_written (const giza_writer_t *writer, const giza_written_t *record,
                    const unsigned char *contents)
{
  size_t i = record->hash & (writer->size - 1);

  for (; writer->table[i].type != 0; i = (i + 1) & (writer->size - 1))
    {
      const giza_written_t *other = &writer->table[i];

      if (other->type == record->type && other->hash == record->hash
          && other->image == record->image
          && (record->image
              || (other->length == record->length
                  && memcmp (writer->list->data + other->start, contents, record->length)
                  == 0)))
        break;
    }
  return &writer->table[i];
}

/* Makes the table larger if it is half full. Returns 0 if there is no memory. */
static int
_giza_grow_table (giza_writer_t *writer)
{
  giza_writer_t larger = *writer;
  size_t i;

  if (2 * writer->used < writer->size)
    return 1;

  larger.size = writer->size > 0 ? 2 * writer->size : 64;
  larger.table = calloc (larger.size, sizeof (*larger.table));
  if (!larger.table)
    return 0;
  for (i = 0; i < writer->size; i++)
    {
      const giza_written_t *old = &writer->table[i];
      size_t place = old->hash & (larger.size - 1);

      if (old->type == 0)
        continue;
      while (larger.table[place].type != 0)
        place = (place + 1) & (larger.size - 1);
      larger.table[place] = *old;
    }
  free (writer->table);
  *writer = larger;
  return 1;
}

/* Finds a record in the table: for a picture by its image, and for the others by the
 * contents that are to be written. If it is not there it gets a number and is put there, and
 * is_new is set. The result is NULL if there is no memory. */
static giza_written_t *
_giza_look_up (giza_writer_t *writer, giza_record_t type, const giza_step_image_t *image,
               int *is_new)
{
  const giza_bytes_t *contents = &writer->contents;
  giza_written_t record, *written;

  if (contents->failed || writer->list->failed || !_giza_grow_table (writer))
    {
      writer->list->failed = 1;
      return NULL;
    }

  memset (&record, 0, sizeof (record));
  record.type = (int) type;
  record.image = image;
  record.length = contents->length;
  record.hash = image
    ? _giza_checksum (GIZA_CHECKSUM_START, (const unsigned char *) &image, sizeof (image))
    : _giza_checksum (GIZA_CHECKSUM_START, contents->data, contents->length);
  written = _giza_find_written (writer, &record, contents->data);
  *is_new = written->type == 0;
  if (*is_new)
    {
      record.number = writer->numbers[type]++;
      *written = record;
      writer->used++;
    }
  return written;
}

/* Ends a record that steps refer to, and returns its number. If there is one already with
 * the same contents it is that. */
static uint32_t
_giza_end_shared_record (giza_writer_t *writer, giza_record_t type)
{
  int is_new;
  giza_written_t *written = _giza_look_up (writer, type, NULL, &is_new);

  if (!written)
    return 0;
  if (is_new)
    written->start = _giza_end_record (writer, type) - written->length;
  else
    writer->contents.length = 0;
  return written->number;
}

static uint32_t
_giza_write_pen (giza_writer_t *writer, const giza_step_pen_t *pen)
{
  giza_bytes_t *contents = &writer->contents;
  int i;

  _giza_put_signed (contents, pen->colour_index);
  for (i = 0; i < 4; i++)
    _giza_put_real (contents, pen->colour[i]);
  _giza_put_byte (contents, (int) pen->op);
  _giza_put_byte (contents, (int) pen->cap);
  _giza_put_byte (contents, (int) pen->join);
  _giza_put_real (contents, pen->clip.x1);
  _giza_put_real (contents, pen->clip.y1);
  _giza_put_real (contents, pen->clip.x2);
  _giza_put_real (contents, pen->clip.y2);
  _giza_put_matrix (contents, &pen->matrix);
  _giza_put_real (contents, pen->line_width);
  _giza_put_real (contents, pen->miter_limit);
  _giza_put_byte (contents, pen->ndashes);
  for (i = 0; i < pen->ndashes; i++)
    _giza_put_real (contents, pen->dashes[i]);
  _giza_put_real (contents, pen->dash_offset);
  return _giza_end_shared_record (writer, RECORD_PEN);
}

static uint32_t
_giza_write_font (giza_writer_t *writer, const giza_step_font_t *font)
{
  giza_bytes_t *contents = &writer->contents;
  const uint32_t number = writer->numbers[RECORD_FONT];
  uint32_t written;

  _giza_put_byte (contents, (int) font->slant);
  _giza_put_byte (contents, (int) font->weight);
  _giza_put_matrix (contents, &font->matrix);
  _giza_put_bytes (contents, font->family, strlen (font->family));
  written = _giza_end_shared_record (writer, RECORD_FONT);
  if (written == number)
    {
      const int error = _giza_add_font_costs (&writer->pages->costs, font);

      if (error == GIZA_SAVED_NO_MEMORY)
        writer->list->failed = 1;
      else if (error)
        writer->pages->refused = error;
    }
  return written;
}

/* Puts a point relative to the last one, which it becomes */
static void
_giza_put_point (giza_bytes_t *bytes, double x, double y, giza_origin_t *last)
{
  const giza_origin_t before = *last;

  if (last->form == POINTS_REAL)
    {
      _giza_put_real (bytes, x);
      _giza_put_real (bytes, y);
      return;
    }

  /* the difference can be more than an int32_t holds, and is right again when it is added */
  _giza_find_place (x, &last->x);
  _giza_find_place (y, &last->y);
  _giza_put_signed (bytes, (int32_t) ((uint32_t) last->x - (uint32_t) before.x));
  _giza_put_signed (bytes, (int32_t) ((uint32_t) last->y - (uint32_t) before.y));
}

/* The form that the points of a path can have */
static int
_giza_form_of_path (const cairo_path_t *path)
{
  int32_t place;
  int i, j;

  for (i = 0; i < path->num_data; i += path->data[i].header.length)
    for (j = 1; j < path->data[i].header.length; j++)
      if (!_giza_find_place (path->data[i + j].point.x, &place)
          || !_giza_find_place (path->data[i + j].point.y, &place))
        return POINTS_REAL;
  return path->num_data <= GIZA_MAX_SHAPE ? POINTS_SHAPE : POINTS_PLACED;
}

/* The number of elements of a path that are written together, starting with one of them */
static int
_giza_count_elements (const cairo_path_t *path, int first)
{
  const cairo_path_data_type_t type = path->data[first].header.type;
  int i, n = 0;

  for (i = first; i < path->num_data && path->data[i].header.type == type
       && (n == 0 || type != CAIRO_PATH_CLOSE_PATH); i += path->data[i].header.length)
    n++;
  return n;
}

static giza_path_use_t
_giza_write_path (giza_writer_t *writer, const cairo_path_t *path)
{
  giza_bytes_t *contents = &writer->contents;
  giza_path_use_t use = { 0, { _giza_form_of_path (path), 0, 0 } };
  giza_origin_t last;
  int i, j, n = 0;

  _giza_put_byte (contents, use.start.form);
  if (use.start.form == POINTS_SHAPE)
    {
      _giza_find_place (path->data[1].point.x, &use.start.x);
      _giza_find_place (path->data[1].point.y, &use.start.y);
    }
  last = use.start;
  if (use.start.form != POINTS_SHAPE)
    _giza_put_point (contents, path->data[1].point.x, path->data[1].point.y, &last);

  for (i = path->data[0].header.length; i < path->num_data; i += path->data[i].header.length)
    {
      if (n == 0)
        {
          n = _giza_count_elements (path, i);
          _giza_put_integer (contents, 4 * (size_t) n + path->data[i].header.type);
        }
      for (j = 1; j < path->data[i].header.length; j++)
        _giza_put_point (contents, path->data[i + j].point.x, path->data[i + j].point.y,
                         &last);
      n--;
    }
  use.number = _giza_end_shared_record (writer, RECORD_PATH);
  return use;
}

static void
_giza_put_path_use (giza_bytes_t *bytes, const giza_path_use_t *use)
{
  _giza_put_integer (bytes, use->number);
  if (use->start.form == POINTS_SHAPE)
    {
      _giza_put_signed (bytes, use->start.x);
      _giza_put_signed (bytes, use->start.y);
    }
}

/* Puts the text of a step in the contents */
static void
_giza_put_pieces (giza_bytes_t *contents, const giza_step_t *step)
{
  giza_origin_t last = { POINTS_PLACED, 0, 0 };
  int32_t place;
  int i;

  for (i = 0; i < step->npieces; i++)
    if (!_giza_find_place (step->pieces[i].x, &place)
        || !_giza_find_place (step->pieces[i].y, &place))
      last.form = POINTS_REAL;

  _giza_put_integer (contents, (size_t) step->npieces);
  _giza_put_byte (contents, last.form);
  for (i = 0; i < step->npieces; i++)
    {
      _giza_put_point (contents, step->pieces[i].x, step->pieces[i].y, &last);
      _giza_put_integer (contents, (size_t) step->pieces[i].length);
    }
  for (i = 0; i < step->npieces; i++)
    _giza_put_bytes (contents, step->text + step->pieces[i].start,
                     (size_t) step->pieces[i].length);
}

/*************************************************************
 *
 *  Writing pictures
 *
 *************************************************************/

static uint32_t *
_giza_get_row (cairo_surface_t *pixels, int y)
{
  return (uint32_t *) (void *) (cairo_image_surface_get_data (pixels)
                                + (ptrdiff_t) y * cairo_image_surface_get_stride (pixels));
}

#ifdef CAIRO_HAS_PNG_FUNCTIONS

/* The start of a PNG file */
static const unsigned char png_signature[8] = { 137, 'P', 'N', 'G', '\r', '\n', 26, '\n' };

/* The number of bytes of the chunk of a PNG file that starts at some data, with its length,
 * type and checksum, or 0 if it does not end in what is left */
static size_t
_giza_chunk_size (const unsigned char *chunk, size_t left)
{
  size_t length;

  if (left < 12)
    return 0;
  length = (size_t) chunk[0] << 24 | (size_t) chunk[1] << 16 | (size_t) chunk[2] << 8
    | chunk[3];
  return length <= left - 12 ? length + 12 : 0;
}

static int
_giza_is_chunk (const unsigned char *chunk, const char *type)
{
  return memcmp (chunk + 4, type, 4) == 0;
}

/* Called by cairo to write a PNG file */
static cairo_status_t
_giza_write_png (void *closure, const unsigned char *data, unsigned int length)
{
  giza_bytes_t *bytes = closure;

  _giza_put_bytes (bytes, data, length);
  return bytes->failed ? CAIRO_STATUS_NO_MEMORY : CAIRO_STATUS_SUCCESS;
}

/* Puts a surface as a PNG file without the chunks that it does not need, whose type starts
 * with a small letter, and destroys the surface */
static void
_giza_put_png (giza_bytes_t *bytes, cairo_surface_t *surface)
{
  giza_bytes_t png = { NULL, 0, 0, 0 };
  size_t i = sizeof (png_signature), size;

  cairo_surface_mark_dirty (surface);
  if (cairo_surface_write_to_png_stream (surface, _giza_write_png, &png)
      != CAIRO_STATUS_SUCCESS || png.length < i)
    bytes->failed = 1;
  else
    {
      _giza_put_bytes (bytes, png.data, i);
      for (; (size = _giza_chunk_size (png.data + i, png.length - i)) > 0; i += size)
        if (isupper (png.data[i + 4]))
          _giza_put_bytes (bytes, png.data + i, size);
    }
  cairo_surface_destroy (surface);
  free (png.data);
}

/* The colors of an image which has no more than 256 color indices, with one color for each */
typedef struct {
  int n;
  uint16_t indices[256];
  uint32_t pixels[256];
  uint16_t entries[UINT16_MAX + 1];   /* 1 more than the entry of each index, or 0 */
} giza_table_t;

/* The table for an image, or NULL if it has none, or if there is no memory for it */
static giza_table_t *
_giza_make_table (const giza_step_image_t *image)
{
  const int width = cairo_image_surface_get_width (image->pixels);
  const int height = cairo_image_surface_get_height (image->pixels);
  const uint16_t *index = image->indices;
  giza_table_t *table = index ? calloc (1, sizeof (*table)) : NULL;
  int x, y, good = table != NULL;

  for (y = 0; y < height && good; y++)
    {
      const uint32_t *row = _giza_get_row (image->pixels, y);

      for (x = 0; x < width && good; x++, index++)
        {
          if (table->entries[*index] == 0 && table->n < 256)
            {
              table->indices[table->n] = *index;
              table->pixels[table->n] = row[x];
              table->entries[*index] = (uint16_t) ++table->n;
            }
          good = table->entries[*index] != 0
            && table->pixels[table->entries[*index] - 1] == row[x];
        }
    }
  if (good)
    return table;
  free (table);
  return NULL;
}

/* Puts a picture with a table */
static void
_giza_put_table (giza_bytes_t *contents, const giza_step_image_t *image,
                 const giza_table_t *table)
{
  const int width = cairo_image_surface_get_width (image->pixels);
  const int height = cairo_image_surface_get_height (image->pixels);
  const uint16_t *index = image->indices;
  cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_A8, width, height);
  int i, x, y;

  _giza_put_byte (contents, PIXELS_TABLE);
  _giza_put_byte (contents, table->n - 1);
  for (i = 0; i < table->n; i++)
    {
      _giza_put_integer (contents, table->indices[i]);
      _giza_put_32 (contents, table->pixels[i]);
    }

  for (y = 0; y < height && cairo_surface_status (surface) == CAIRO_STATUS_SUCCESS; y++)
    {
      unsigned char *row = cairo_image_surface_get_data (surface)
        + (ptrdiff_t) y * cairo_image_surface_get_stride (surface);

      for (x = 0; x < width; x++)
        row[x] = (unsigned char) (table->entries[*index++] - 1);
    }
  _giza_put_png (contents, surface);
}

/* Puts the colors of an image as an opaque PNG file */
static void
_giza_put_colours (giza_bytes_t *contents, cairo_surface_t *pixels)
{
  const int width = cairo_image_surface_get_width (pixels);
  const int height = cairo_image_surface_get_height (pixels);
  cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_RGB24, width, height);
  int y;

  for (y = 0; y < height && cairo_surface_status (surface) == CAIRO_STATUS_SUCCESS; y++)
    memcpy (_giza_get_row (surface, y), _giza_get_row (pixels, y),
            (size_t) width * sizeof (uint32_t));
  _giza_put_png (contents, surface);
}

/* Puts the alpha of an image as a gray PNG file */
static void
_giza_put_alpha (giza_bytes_t *contents, cairo_surface_t *pixels)
{
  const int width = cairo_image_surface_get_width (pixels);
  const int height = cairo_image_surface_get_height (pixels);
  cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_A8, width, height);
  int x, y;

  for (y = 0; y < height && cairo_surface_status (surface) == CAIRO_STATUS_SUCCESS; y++)
    {
      const uint32_t *from = _giza_get_row (pixels, y);
      unsigned char *to = cairo_image_surface_get_data (surface)
        + (ptrdiff_t) y * cairo_image_surface_get_stride (surface);

      for (x = 0; x < width; x++)
        to[x] = (unsigned char) (from[x] >> 24);
    }
  _giza_put_png (contents, surface);
}

static void
_giza_put_pixels (giza_bytes_t *contents, const giza_step_image_t *image)
{
  giza_table_t *table = _giza_make_table (image);

  if (table)
    _giza_put_table (contents, image, table);
  else if (_giza_image_is_opaque (image->pixels))
    {
      _giza_put_byte (contents, PIXELS_OPAQUE);
      _giza_put_colours (contents, image->pixels);
    }
  else
    {
      giza_bytes_t colours = { NULL, 0, 0, 0 };

      _giza_put_colours (&colours, image->pixels);
      _giza_put_byte (contents, PIXELS_CLEAR);
      _giza_put_integer (contents, colours.length);
      _giza_put_bytes (contents, colours.data, colours.length);
      contents->failed |= colours.failed;
      free (colours.data);
      _giza_put_alpha (contents, image->pixels);
    }
  free (table);
}

#else /* cairo has no PNG functions */

static void
_giza_put_pixels (giza_bytes_t *contents, const giza_step_image_t *image)
{
  const int width = cairo_image_surface_get_width (image->pixels);
  const int height = cairo_image_surface_get_height (image->pixels);
  int x, y;

  _giza_put_byte (contents, PIXELS_RAW);
  for (y = 0; y < height; y++)
    {
      const uint32_t *row = _giza_get_row (image->pixels, y);

      for (x = 0; x < width; x++)
        _giza_put_32 (contents, row[x]);
    }
}

#endif

/* Writes the picture of an image, unless an earlier step has the same one. Two that only
 * look the same stay two, as they are in the file that cairo writes. */
static uint32_t
_giza_write_picture (giza_writer_t *writer, const giza_step_image_t *image)
{
  giza_bytes_t *contents = &writer->contents;
  int is_new;
  const giza_written_t *written = _giza_look_up (writer, RECORD_PICTURE, image, &is_new);

  if (!written)
    return 0;
  if (is_new)
    {
      const int width = cairo_image_surface_get_width (image->pixels);
      const int height = cairo_image_surface_get_height (image->pixels);

      _giza_add_picture_costs (&writer->pages->costs, width, height);
      _giza_put_integer (contents, (size_t) width);
      _giza_put_integer (contents, (size_t) height);
      _giza_put_byte (contents, (int) image->extend);
      _giza_put_byte (contents, (int) image->filter);
      _giza_put_byte (contents, image->see_through);
      _giza_put_pixels (contents, image);
      _giza_end_record (writer, RECORD_PICTURE);
    }
  return written->number;
}

/*************************************************************
 *
 *  Writing a list
 *
 *************************************************************/

/* Writes a step after the parts of it that have not been written yet */
static void
_giza_write_step (giza_writer_t *writer, const giza_step_t *step)
{
  giza_bytes_t *contents = &writer->contents;
  const uint32_t pen = _giza_write_pen (writer, step->pen);
  giza_path_use_t path, outline;
  uint32_t part = 0;

  writer->pages->has_even_odd |= step->rule == CAIRO_FILL_RULE_EVEN_ODD;
  switch (step->kind)
    {
    case GIZA_STEP_LINE:
      path = _giza_write_path (writer, &step->path->cairo);
      if (step->outline)
        outline = _giza_write_path (writer, &step->outline->cairo);
      _giza_put_integer (contents, pen);
      _giza_put_path_use (contents, &path);
      _giza_put_byte (contents, !step->outline ? INSIDE_NOTHING
                      : step->rule == CAIRO_FILL_RULE_WINDING ? INSIDE_WINDING : INSIDE_EVEN_ODD);
      if (step->outline)
        _giza_put_path_use (contents, &outline);
      _giza_end_record (writer, RECORD_LINE);
      break;
    case GIZA_STEP_FILL:
      path = _giza_write_path (writer, &step->path->cairo);
      _giza_put_integer (contents, pen);
      _giza_put_path_use (contents, &path);
      _giza_end_record (writer, step->rule == CAIRO_FILL_RULE_WINDING ? RECORD_FILL
                        : RECORD_AREA);
      break;
    case GIZA_STEP_TEXT:
      part = _giza_write_font (writer, step->font);
      _giza_put_integer (contents, pen);
      _giza_put_integer (contents, part);
      _giza_put_pieces (contents, step);
      _giza_end_record (writer, RECORD_TEXT);
      break;
    case GIZA_STEP_IMAGE:
      part = _giza_write_picture (writer, step->image);
      _giza_put_integer (contents, pen);
      _giza_put_integer (contents, part);
      _giza_end_record (writer, RECORD_IMAGE);
      break;
    case GIZA_STEP_CLEAR:
      _giza_put_integer (contents, pen);
      _giza_end_record (writer, RECORD_CLEAR);
      break;
    }

  if (!_giza_is_sound_step (step))
    writer->pages->refused = GIZA_SAVED_TOO_MUCH;
  else if (_giza_add_step_costs (&writer->pages->costs, step, part) != 0)
    writer->list->failed = 1;
}

/**
 * Adds a page to those of a file, which then does not need its drawing any more. Returns 0,
 * or GIZA_SAVED_NO_MEMORY, after which no list can be made of the pages. That is so also if
 * there is no drawing.
 */
int
_giza_saved_add_page (giza_saved_pages_t *pages, const giza_saved_page_t *page)
{
  giza_bytes_t *list = &pages->pages;
  giza_writer_t writer;
  size_t count;
  int i;

  pages->npages++;
  if (!page->drawing)
    list->failed = 1;
  if (list->failed)
    return GIZA_SAVED_NO_MEMORY;

  if (!_giza_is_sound_page (page->width, page->height))
    pages->refused = GIZA_SAVED_TOO_MUCH;
  _giza_start_page_costs (&pages->costs, page->width, page->height);
  memset (&writer, 0, sizeof (writer));
  writer.list = list;
  writer.pages = pages;
  _giza_put_real (list, page->width);
  _giza_put_real (list, page->height);
  _giza_put_byte (list, page->drawing->hole_removed != 0);
  count = list->length;
  _giza_put_32 (list, 0);
  for (i = 0; i < page->drawing->nsteps && !list->failed; i++)
    _giza_write_step (&writer, &page->drawing->steps[i]);
  if (!list->failed)
    _giza_set_32 (list->data + count, writer.nrecords);
  if (_giza_end_page_costs (&pages->costs, pages->refused ? NULL : page->drawing) != 0)
    list->failed = 1;
  free (writer.contents.data);
  free (writer.table);
  return list->failed ? GIZA_SAVED_NO_MEMORY : 0;
}

/**
 * Frees the pages of a file, and leaves none
 */
void
_giza_saved_free_pages (giza_saved_pages_t *pages)
{
  free (pages->pages.data);
  _giza_free_costs (&pages->costs);
  memset (pages, 0, sizeof (*pages));
}

int
_giza_is_svg (int type)
{
  return type == GIZA_DEVICE_SVG || type == GIZA_DEVICE_VSVG;
}

/* Puts a list with some pages, for an SVG file or another one. Returns 0, or what it is
 * that they cannot have one for. */
int
_giza_put_list (giza_bytes_t *bytes, const giza_saved_pages_t *pages, int is_svg)
{
  unsigned char npages[4];
  uint32_t checksum;

  if (pages->pages.failed || pages->pages.length > UINT32_MAX - sizeof (npages))
    return GIZA_SAVED_NO_MEMORY;
  if (pages->refused)
    return pages->refused;
  if (!_giza_costs_are_fine (&pages->costs, is_svg, pages->pages.length))
    return GIZA_SAVED_TOO_MUCH;

  _giza_set_32 (npages, (uint32_t) pages->npages);
  checksum = _giza_checksum (GIZA_CHECKSUM_START, npages, sizeof (npages));
  checksum = _giza_checksum (checksum, pages->pages.data, pages->pages.length);

  _giza_put_bytes (bytes, SIGNATURE, strlen (SIGNATURE));
  _giza_put_32 (bytes, pages->has_even_odd ? 2 : 1);
  _giza_put_32 (bytes, (uint32_t) (sizeof (npages) + pages->pages.length));
  _giza_put_32 (bytes, checksum);
  _giza_put_bytes (bytes, npages, sizeof (npages));
  _giza_put_bytes (bytes, pages->pages.data, pages->pages.length);
  return bytes->failed ? GIZA_SAVED_NO_MEMORY : 0;
}

/* The pages of a file, whose bytes the caller frees */
giza_saved_pages_t
_giza_add_pages (const giza_saved_file_t *saved)
{
  giza_saved_pages_t pages;
  int i;

  memset (&pages, 0, sizeof (pages));
  for (i = 0; i < saved->npages; i++)
    _giza_saved_add_page (&pages, &saved->pages[i]);
  return pages;
}

/**
 * Turns the pages of a file into bytes, which the caller frees. Returns 0, or
 *  - GIZA_SAVED_TOO_MUCH or GIZA_SAVED_FONT_FILE if a list cannot have such pages,
 *  - GIZA_SAVED_NO_MEMORY, also if there would be more than 4 GB.
 */
int
_giza_saved_encode (const giza_saved_file_t *saved, unsigned char **data, size_t *length)
{
  giza_saved_pages_t pages = _giza_add_pages (saved);
  giza_bytes_t bytes = { NULL, 0, 0, 0 };
  const int error = _giza_put_list (&bytes, &pages, 1);

  _giza_saved_free_pages (&pages);
  if (error)
    {
      free (bytes.data);
      return error;
    }
  *data = bytes.data;
  *length = bytes.length;
  return 0;
}

/*************************************************************
 *
 *  Reading bytes
 *
 *************************************************************/

void
_giza_reject (giza_reader_t *reader, int error)
{
  if (!reader->error)
    reader->error = error;
}

/* Goes on by some bytes, and returns where they are */
const unsigned char *
_giza_take (giza_reader_t *reader, size_t length)
{
  const unsigned char *data = reader->data;

  if (length > reader->left)
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  if (reader->error)
    return NULL;
  reader->data += length;
  reader->left -= length;
  return data;
}

/* A reader for the next bytes only */
giza_reader_t
_giza_take_part (giza_reader_t *reader, size_t length)
{
  giza_reader_t part = { _giza_take (reader, length), length, 0 };

  part.error = reader->error;
  return part;
}

/* A byte that is not more than a limit */
int
_giza_read_byte (giza_reader_t *reader, int limit)
{
  const unsigned char *data = _giza_take (reader, 1);

  if (data && *data <= limit)
    return *data;
  _giza_reject (reader, GIZA_SAVED_DAMAGED);
  return 0;
}

uint32_t
_giza_get_32 (const unsigned char *data)
{
  return (uint32_t) data[0] | (uint32_t) data[1] << 8 | (uint32_t) data[2] << 16
    | (uint32_t) data[3] << 24;
}

uint32_t
_giza_read_32 (giza_reader_t *reader)
{
  const unsigned char *data = _giza_take (reader, 4);

  return data ? _giza_get_32 (data) : 0;
}

static uint32_t
_giza_read_integer (giza_reader_t *reader)
{
  uint32_t value = 0;
  int shift, byte;

  for (shift = 0; shift < 35; shift += 7)
    {
      /* the last of five bytes has the 4 highest bits */
      byte = _giza_read_byte (reader, shift < 28 ? 255 : 15);
      value |= (uint32_t) (byte & 127) << shift;
      if (byte < 128)
        break;
    }
  return reader->error ? 0 : value;
}

static int32_t
_giza_read_signed (giza_reader_t *reader)
{
  const uint32_t value = _giza_read_integer (reader);

  return (int32_t) (value & 1 ? ~(value >> 1) : value >> 1);
}

double
_giza_read_real (giza_reader_t *reader)
{
  const unsigned char *data = _giza_take (reader, 8);
  uint64_t bits;
  double value;

  if (!data)
    return 0.;
  bits = _giza_get_32 (data) | (uint64_t) _giza_get_32 (data + 4) << 32;
  memcpy (&value, &bits, sizeof (value));
  if (isfinite (value))
    return value;
  _giza_reject (reader, GIZA_SAVED_DAMAGED);
  return 0.;
}

static void
_giza_read_matrix (giza_reader_t *reader, cairo_matrix_t *matrix)
{
  matrix->xx = _giza_read_real (reader);
  matrix->yx = _giza_read_real (reader);
  matrix->xy = _giza_read_real (reader);
  matrix->yy = _giza_read_real (reader);
  matrix->x0 = _giza_read_real (reader);
  matrix->y0 = _giza_read_real (reader);
}

/* Reads a point relative to the last one, which it becomes */
static void
_giza_read_point (giza_reader_t *reader, giza_origin_t *last, double *x, double *y)
{
  if (last->form == POINTS_REAL)
    {
      *x = _giza_read_real (reader);
      *y = _giza_read_real (reader);
      if (!_giza_is_sound_place (*x) || !_giza_is_sound_place (*y))
        _giza_reject (reader, GIZA_SAVED_DAMAGED);
      return;
    }

  last->x = (int32_t) ((uint32_t) last->x + (uint32_t) _giza_read_signed (reader));
  last->y = (int32_t) ((uint32_t) last->y + (uint32_t) _giza_read_signed (reader));
  *x = _giza_from_place (last->x);
  *y = _giza_from_place (last->y);
}

/* The least number of bytes of a point */
static size_t
_giza_point_size (int form)
{
  return form == POINTS_REAL ? 16 : 2;
}

/* A string from the next bytes, none of which is 0, or NULL */
static char *
_giza_read_string (giza_reader_t *reader, size_t length)
{
  const unsigned char *data = _giza_take (reader, length);
  char *string;

  if (!data || memchr (data, 0, length))
    {
      _giza_reject (reader, GIZA_SAVED_DAMAGED);
      return NULL;
    }
  string = malloc (length + 1);
  if (!string)
    {
      _giza_reject (reader, GIZA_SAVED_NO_MEMORY);
      return NULL;
    }
  memcpy (string, data, length);
  string[length] = '\0';
  return string;
}

/* Memory that is all 0, or NULL */
static void *
_giza_new (giza_reader_t *reader, size_t size)
{
  void *new = reader->error ? NULL : calloc (1, size);

  if (!new)
    _giza_reject (reader, GIZA_SAVED_NO_MEMORY);
  return new;
}

/*************************************************************
 *
 *  Reading what steps are made of
 *
 *************************************************************/

/* A path that steps can refer to */
typedef struct {
  int is_shape;
  giza_reader_t elements;        /* those of a shape */
  giza_origin_t start;           /* where the last step had it */
  giza_step_path_t *path;        /* that of the last step, or NULL if there was none yet */
} giza_known_path_t;

/* The parts that steps can refer to, by the type of the record and their number */
typedef struct {
  void **parts;
  size_t n, size;
} giza_known_t;

/* What has been read of a page, and what the pages of the list take so far */
typedef struct {
  giza_known_t known[N_SHARED + 1];
  giza_drawing_t *drawing;
  giza_costs_t *costs;
  size_t length;                 /* the bytes of all pages of the list */
  int is_svg;                    /* whether the list is that of an SVG file */
  uint32_t version;              /* of the list */
} giza_page_reader_t;

static void
_giza_free_part (giza_record_t type, void *part)
{
  giza_known_path_t *path;

  switch (type)
    {
    case RECORD_PEN:
      _giza_release_pen (part);
      break;
    case RECORD_FONT:
      _giza_release_font (part);
      break;
    case RECORD_PATH:
      path = part;
      _giza_release_path (path->path);
      free (path);
      break;
    case RECORD_PICTURE:
      _giza_release_image (part);
      break;
    default:
      break;
    }
}

/* The part with a number, or NULL */
static void *
_giza_get_part (giza_reader_t *reader, const giza_page_reader_t *page, giza_record_t type,
                uint32_t number)
{
  if (!reader->error && number < page->known[type].n)
    return page->known[type].parts[number];
  _giza_reject (reader, GIZA_SAVED_DAMAGED);
  return NULL;
}

/* The part that the next number refers to, or NULL */
static void *
_giza_read_part (giza_reader_t *reader, const giza_page_reader_t *page, giza_record_t type)
{
  return _giza_get_part (reader, page, type, _giza_read_integer (reader));
}

/* A pen that cairo takes without an error */
static giza_step_pen_t *
_giza_read_pen (giza_reader_t *reader)
{
  giza_step_pen_t *pen = _giza_new (reader, sizeof (*pen));
  double determinant, length = 0.;
  int i;

  if (!pen)
    return NULL;

  pen->references = 1;
  pen->colour_index = _giza_read_signed (reader);
  for (i = 0; i < 4; i++)
    pen->colour[i] = _giza_read_real (reader);
  pen->op = (cairo_operator_t) _giza_read_byte (reader, CAIRO_OPERATOR_HSL_LUMINOSITY);
  pen->cap = (cairo_line_cap_t) _giza_read_byte (reader, CAIRO_LINE_CAP_SQUARE);
  pen->join = (cairo_line_join_t) _giza_read_byte (reader, CAIRO_LINE_JOIN_BEVEL);
  pen->clip.x1 = _giza_read_real (reader);
  pen->clip.y1 = _giza_read_real (reader);
  pen->clip.x2 = _giza_read_real (reader);
  pen->clip.y2 = _giza_read_real (reader);
  _giza_read_matrix (reader, &pen->matrix);
  pen->line_width = _giza_read_real (reader);
  pen->miter_limit = _giza_read_real (reader);
  pen->ndashes = _giza_read_byte (reader, GIZA_MAX_DASHES);
  for (i = 0; i < pen->ndashes; i++)
    {
      pen->dashes[i] = _giza_read_real (reader);
      length += pen->dashes[i];
      if (pen->dashes[i] < 0.)
        _giza_reject (reader, GIZA_SAVED_DAMAGED);
    }
  pen->dash_offset = _giza_read_real (reader);

  determinant = pen->matrix.xx * pen->matrix.yy - pen->matrix.yx * pen->matrix.xy;
  if (!isfinite (determinant) || determinant == 0. || (pen->ndashes > 0 && !(length > 0.)))
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  return pen;
}

static giza_step_font_t *
_giza_read_font (giza_reader_t *reader)
{
  giza_step_font_t *font = _giza_new (reader, sizeof (*font));

  if (!font)
    return NULL;

  font->references = 1;
  font->slant = (cairo_font_slant_t) _giza_read_byte (reader, CAIRO_FONT_SLANT_OBLIQUE);
  font->weight = (cairo_font_weight_t) _giza_read_byte (reader, CAIRO_FONT_WEIGHT_BOLD);
  _giza_read_matrix (reader, &font->matrix);
  font->family = _giza_read_string (reader, reader->left);
  return font;
}

/* Gets memory for more elements of data in a path. Returns 0 if there is none. */
static int
_giza_extend_data (giza_step_path_t *path, size_t n)
{
  const size_t needed = (size_t) path->cairo.num_data + n;
  const size_t size = MAX (needed, 2 * (size_t) path->size);
  cairo_path_data_t *data;

  if (needed <= (size_t) path->size)
    return 1;
  if (needed > INT_MAX / 2)
    return 0;
  data = realloc (path->cairo.data, size * sizeof (*data));
  if (!data)
    return 0;
  path->cairo.data = data;
  path->size = (int) size;
  return 1;
}

/* Gives back the memory that a path does not need */
static void
_giza_fit_data (giza_step_path_t *path)
{
  const size_t n = (size_t) path->cairo.num_data;
  cairo_path_data_t *data = n > 0 ? realloc (path->cairo.data, n * sizeof (*data)) : NULL;

  if (data)
    {
      path->cairo.data = data;
      path->size = path->cairo.num_data;
    }
}

/* Reads the points of an element at the end of a path, for which there has to be memory */
static void
_giza_read_element (giza_reader_t *reader, giza_step_path_t *path, int type,
                    giza_origin_t *last)
{
  cairo_path_data_t *data = path->cairo.data + path->cairo.num_data;
  int i;

  data->header.type = (cairo_path_data_type_t) type;
  data->header.length = 1 + points_of[type];
  for (i = 1; i <= points_of[type]; i++)
    _giza_read_point (reader, last, &data[i].point.x, &data[i].point.y);
  path->last = path->cairo.num_data;
  path->cairo.num_data += data->header.length;
}

/* Reads a path up to the end. For a shape the last point is where it starts. */
static giza_step_path_t *
_giza_read_elements (giza_reader_t *reader, giza_origin_t last)
{
  giza_step_path_t *path = _giza_new (reader, sizeof (*path));

  if (!path)
    return NULL;

  path->references = 1;
  if (!_giza_extend_data (path, 2))
    _giza_reject (reader, GIZA_SAVED_NO_MEMORY);
  else if (last.form != POINTS_SHAPE)
    _giza_read_element (reader, path, CAIRO_PATH_MOVE_TO, &last);
  else
    {
      path->cairo.data[0].header.type = CAIRO_PATH_MOVE_TO;
      path->cairo.data[0].header.length = 2;
      path->cairo.data[1].point.x = _giza_from_place (last.x);
      path->cairo.data[1].point.y = _giza_from_place (last.y);
      path->cairo.num_data = 2;
    }

  while (!reader->error && reader->left > 0)
    {
      const uint32_t head = _giza_read_integer (reader);
      const int type = (int) (head & 3);
      const size_t size = (size_t) points_of[type] * _giza_point_size (last.form);
      const size_t length = (size_t) (1 + points_of[type]);
      uint32_t n = head >> 2;

      if (n == 0 || (size > 0 ? n > reader->left / size : n > 1)
          || (last.form == POINTS_SHAPE
              && n * length + (size_t) path->cairo.num_data > GIZA_MAX_SHAPE))
        _giza_reject (reader, GIZA_SAVED_DAMAGED);
      else if (!_giza_extend_data (path, n * length))
        _giza_reject (reader, GIZA_SAVED_NO_MEMORY);
      for (; n > 0 && !reader->error; n--)
        _giza_read_element (reader, path, type, &last);
    }
  _giza_fit_data (path);
  return path;
}

/* Reads a path. That of a shape is made when a step has it. */
static giza_known_path_t *
_giza_read_known_path (giza_reader_t *reader)
{
  giza_known_path_t *known = _giza_new (reader, sizeof (*known));

  if (!known)
    return NULL;

  known->start.form = _giza_read_byte (reader, POINTS_REAL);
  known->is_shape = known->start.form == POINTS_SHAPE;
  if (known->is_shape)
    known->elements = _giza_take_part (reader, reader->left);
  else
    known->path = _giza_read_elements (reader, known->start);
  return known;
}

/* Reads which path a step has, and returns it with a reference for the step, or NULL */
static giza_step_path_t *
_giza_read_path_use (giza_reader_t *reader, const giza_page_reader_t *page)
{
  giza_known_path_t *part = _giza_read_part (reader, page, RECORD_PATH);

  if (part && part->is_shape)
    {
      const int32_t x = _giza_read_signed (reader), y = _giza_read_signed (reader);

      if (!part->path || x != part->start.x || y != part->start.y)
        {
          giza_reader_t elements = part->elements;

          _giza_release_path (part->path);
          part->start.x = x;
          part->start.y = y;
          part->path = _giza_read_elements (&elements, part->start);
          if (elements.error)
            _giza_reject (reader, elements.error);
        }
    }
  if (reader->error)
    return NULL;
  part->path->references++;
  return part->path;
}

/*************************************************************
 *
 *  Reading pictures
 *
 *************************************************************/

#ifdef CAIRO_HAS_PNG_FUNCTIONS

/* Called by cairo to read a PNG file */
static cairo_status_t
_giza_read_png_data (void *closure, unsigned char *data, unsigned int length)
{
  const unsigned char *from = _giza_take (closure, length);

  if (!from)
    return CAIRO_STATUS_READ_ERROR;
  memcpy (data, from, length);
  return CAIRO_STATUS_SUCCESS;
}

/* Whether some data is a PNG file as _giza_put_png writes it, with the given size and
 * number of colors, and as much compressed data as so many pixels need at least. Cairo gets
 * memory for all of the pixels before it reads them. */
static int
_giza_is_png (const unsigned char *data, size_t length, int width, int height, int ncolours)
{
  const unsigned char header[13] = {
    0, 0, (unsigned char) (width >> 8), (unsigned char) width,
    0, 0, (unsigned char) (height >> 8), (unsigned char) height,
    8, ncolours == 1 ? 0 : 2, 0, 0, 0
  };
  const uint64_t needed = ((uint64_t) width * (uint64_t) ncolours + 1) * (uint64_t) height;
  size_t i = sizeof (png_signature), size, compressed = 0;

  if (length < i || memcmp (data, png_signature, i) != 0)
    return 0;
  size = _giza_chunk_size (data + i, length - i);
  if (size != sizeof (header) + 12 || !_giza_is_chunk (data + i, "IHDR")
      || memcmp (data + i + 8, header, sizeof (header)) != 0)
    return 0;
  for (i += size; (size = _giza_chunk_size (data + i, length - i)) > 0
       && _giza_is_chunk (data + i, "IDAT"); i += size)
    compressed += size - 12;
  return size == 12 && _giza_is_chunk (data + i, "IEND") && i + size == length
    && needed / MAX_COMPRESSION <= compressed;
}

/* The pixels of a PNG file, which takes up all that is left, as a surface that has them in
 * CAIRO_FORMAT_RGB24, also if they are gray, or NULL */
static cairo_surface_t *
_giza_read_png (giza_reader_t *reader, int width, int height, int ncolours)
{
  cairo_surface_t *surface;
  cairo_status_t status;

  if (reader->error || !_giza_is_png (reader->data, reader->left, width, height, ncolours))
    {
      _giza_reject (reader, GIZA_SAVED_DAMAGED);
      return NULL;
    }

  surface = cairo_image_surface_create_from_png_stream (_giza_read_png_data, reader);
  status = cairo_surface_status (surface);
  if (status == CAIRO_STATUS_SUCCESS
      && cairo_image_surface_get_format (surface) == CAIRO_FORMAT_RGB24
      && cairo_image_surface_get_width (surface) == width
      && cairo_image_surface_get_height (surface) == height)
    return surface;

  _giza_reject (reader, status == CAIRO_STATUS_NO_MEMORY ? GIZA_SAVED_NO_MEMORY
                                                         : GIZA_SAVED_DAMAGED);
  cairo_surface_destroy (surface);
  return NULL;
}

static void
_giza_read_pixel_table (giza_reader_t *reader, giza_step_image_t *image, int width, int height)
{
  const int n = 1 + _giza_read_byte (reader, 255);
  uint32_t indices[256], pixels[256];
  cairo_surface_t *entries;
  uint16_t *index;
  int i, x, y;

  for (i = 0; i < n; i++)
    {
      indices[i] = _giza_read_integer (reader);
      pixels[i] = _giza_read_32 (reader);
      if (indices[i] > UINT16_MAX)
        _giza_reject (reader, GIZA_SAVED_DAMAGED);
    }
  entries = _giza_read_png (reader, width, height, 1);
  if (!entries)
    return;

  image->indices = malloc ((size_t) width * (size_t) height * sizeof (*image->indices));
  if (!image->indices)
    _giza_reject (reader, GIZA_SAVED_NO_MEMORY);
  index = image->indices;
  for (y = 0; y < height && !reader->error; y++)
    {
      const uint32_t *from = _giza_get_row (entries, y);
      uint32_t *to = _giza_get_row (image->pixels, y);

      for (x = 0; x < width; x++)
        {
          const int entry = (int) (from[x] & 255);

          if (entry >= n)
            {
              _giza_reject (reader, GIZA_SAVED_DAMAGED);
              break;
            }
          to[x] = pixels[entry];
          *index++ = (uint16_t) indices[entry];
        }
    }
  cairo_surface_destroy (entries);
}

/* Reads pixels from one or two PNG files, the second of which has their alpha. The surfaces of
 * both are never there at the same time. */
static void
_giza_read_colours (giza_reader_t *reader, giza_step_image_t *image, int width, int height,
                    int has_alpha)
{
  giza_reader_t first =
    _giza_take_part (reader, has_alpha ? _giza_read_integer (reader) : reader->left);
  cairo_surface_t *surface = _giza_read_png (&first, width, height, 3);
  int x, y;

  _giza_reject (reader, first.error);
  for (y = 0; y < height && !reader->error; y++)
    {
      const uint32_t *from = _giza_get_row (surface, y);
      uint32_t *to = _giza_get_row (image->pixels, y);

      for (x = 0; x < width; x++)
        to[x] = from[x] | UINT32_C (0xff000000);
    }
  cairo_surface_destroy (surface);
  if (!has_alpha || reader->error)
    return;

  surface = _giza_read_png (reader, width, height, 1);
  for (y = 0; y < height && !reader->error; y++)
    {
      const uint32_t *from = _giza_get_row (surface, y);
      uint32_t *to = _giza_get_row (image->pixels, y);

      for (x = 0; x < width; x++)
        to[x] = (to[x] & 0xffffff) | (from[x] & 255) << 24;
    }
  cairo_surface_destroy (surface);
}

#endif

static void
_giza_read_raw (giza_reader_t *reader, giza_step_image_t *image, int width, int height)
{
  int x, y;

  for (y = 0; y < height; y++)
    {
      uint32_t *row = _giza_get_row (image->pixels, y);

      for (x = 0; x < width; x++)
        row[x] = _giza_read_32 (reader);
    }
}

/* The least number of bytes that the pixels of a picture have */
static uint64_t
_giza_least_pixels (int form, int width, int height)
{
  const uint64_t n = (uint64_t) width * (uint64_t) height;

  return form == PIXELS_RAW ? 4 * n : n / MAX_COMPRESSION;
}

static giza_step_image_t *
_giza_read_picture (giza_reader_t *reader, giza_page_reader_t *page)
{
  giza_step_image_t *image = _giza_new (reader, sizeof (*image));
  uint32_t width, height;
  int form;

  if (!image)
    return NULL;

  image->references = 1;
  width = _giza_read_integer (reader);
  height = _giza_read_integer (reader);
  image->extend = (cairo_extend_t) _giza_read_byte (reader, CAIRO_EXTEND_PAD);
  image->filter = (cairo_filter_t) _giza_read_byte (reader, CAIRO_FILTER_GAUSSIAN);
  image->see_through = _giza_read_byte (reader, 255);
  form = _giza_read_byte (reader, PIXELS_CLEAR);
  if (width == 0 || height == 0 || width > MAX_PIXELS || height > MAX_PIXELS
      || _giza_least_pixels (form, (int) width, (int) height) > reader->left)
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  if (reader->error)
    return image;
  _giza_add_picture_costs (page->costs, (int) width, (int) height);
  if (!_giza_costs_are_fine (page->costs, page->is_svg, page->length))
    {
      _giza_reject (reader, GIZA_SAVED_DAMAGED);
      return image;
    }

  image->pixels = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, (int) width, (int) height);
  if (cairo_surface_status (image->pixels) != CAIRO_STATUS_SUCCESS)
    {
      _giza_reject (reader, GIZA_SAVED_NO_MEMORY);
      return image;
    }
  if (form == PIXELS_RAW)
    _giza_read_raw (reader, image, (int) width, (int) height);
  else
#ifdef CAIRO_HAS_PNG_FUNCTIONS
  if (form == PIXELS_TABLE)
    _giza_read_pixel_table (reader, image, (int) width, (int) height);
  else
    _giza_read_colours (reader, image, (int) width, (int) height, form == PIXELS_CLEAR);
#else
    _giza_reject (reader, GIZA_SAVED_NEWER);
#endif
  cairo_surface_mark_dirty (image->pixels);
  return image;
}

/*************************************************************
 *
 *  Reading a list
 *
 *************************************************************/

/* Reads the text of a step up to the end */
static void
_giza_read_pieces (giza_reader_t *reader, giza_step_t *step)
{
  const uint32_t npieces = _giza_read_integer (reader);
  giza_origin_t last = { _giza_read_byte (reader, POINTS_REAL), 0, 0 };
  size_t start = 0;
  uint32_t i;

  if (npieces == 0 || last.form == POINTS_SHAPE
      || npieces > reader->left / (_giza_point_size (last.form) + 1))
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  step->pieces = _giza_new (reader, reader->error ? 0 : npieces * sizeof (*step->pieces));
  if (!step->pieces)
    return;

  step->npieces = (int) npieces;
  for (i = 0; i < npieces && !reader->error; i++)
    {
      giza_step_piece_t *piece = &step->pieces[i];
      uint32_t length;

      _giza_read_point (reader, &last, &piece->x, &piece->y);
      length = _giza_read_integer (reader);
      if (length > reader->left || start + length >= INT_MAX)
        _giza_reject (reader, GIZA_SAVED_DAMAGED);
      piece->start = (int) start;
      piece->length = (int) length;
      start += (size_t) length + 1;
    }

  /* each piece has a zero byte at its end that is not in the list */
  if (!reader->error && reader->left != start - npieces)
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  if (!reader->error && memchr (reader->data, 0, reader->left))
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  step->text = _giza_new (reader, start);
  for (i = 0; i < npieces && step->text; i++)
    memcpy (step->text + step->pieces[i].start,
            _giza_take (reader, (size_t) step->pieces[i].length),
            (size_t) step->pieces[i].length);
}

/* Reads a step and adds it to the drawing of its page */
static void
_giza_read_step (giza_reader_t *reader, giza_record_t type, giza_page_reader_t *page)
{
  giza_step_t step;
  uint32_t font = 0;
  int inside;

  memset (&step, 0, sizeof (step));
  step.pen = _giza_read_part (reader, page, RECORD_PEN);
  if (step.pen)
    step.pen->references++;
  switch (type)
    {
    case RECORD_LINE:
      step.kind = GIZA_STEP_LINE;
      step.path = _giza_read_path_use (reader, page);
      inside = _giza_read_byte (reader, page->version == 1 ? INSIDE_WINDING : INSIDE_EVEN_ODD);
      if (inside != INSIDE_NOTHING)
        step.outline = _giza_read_path_use (reader, page);
      if (inside == INSIDE_EVEN_ODD)
        step.rule = CAIRO_FILL_RULE_EVEN_ODD;
      break;
    case RECORD_FILL:
    case RECORD_AREA:
      step.kind = GIZA_STEP_FILL;
      step.rule = type == RECORD_AREA ? CAIRO_FILL_RULE_EVEN_ODD : CAIRO_FILL_RULE_WINDING;
      step.path = _giza_read_path_use (reader, page);
      break;
    case RECORD_TEXT:
      step.kind = GIZA_STEP_TEXT;
      font = _giza_read_integer (reader);
      step.font = _giza_get_part (reader, page, RECORD_FONT, font);
      if (step.font)
        step.font->references++;
      _giza_read_pieces (reader, &step);
      break;
    case RECORD_IMAGE:
      step.kind = GIZA_STEP_IMAGE;
      step.image = _giza_read_part (reader, page, RECORD_PICTURE);
      if (step.image)
        step.image->references++;
      break;
    case RECORD_CLEAR:
      step.kind = GIZA_STEP_CLEAR;
      break;
    default:
      _giza_reject (reader, GIZA_SAVED_DAMAGED);
      break;
    }

  if (reader->left > 0 || (!reader->error && !_giza_is_sound_step (&step)))
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  if (!reader->error)
    {
      _giza_reject (reader, _giza_add_step_costs (page->costs, &step, font));
      if (!_giza_costs_are_fine (page->costs, page->is_svg, page->length))
        _giza_reject (reader, GIZA_SAVED_DAMAGED);
    }
  if (reader->error)
    _giza_clear_step (&step);
  else if (!_giza_drawing_add (page->drawing, step))
    _giza_reject (reader, GIZA_SAVED_NO_MEMORY);
}

/* Reads a part that steps can refer to, and adds it to those that are known */
static void
_giza_read_shared (giza_reader_t *reader, giza_record_t type, giza_page_reader_t *page)
{
  giza_known_t *same = &page->known[type];
  void *part = NULL;

  if (same->n == same->size)
    {
      const size_t size = same->size > 0 ? 2 * same->size : 16;
      void **parts = realloc (same->parts, size * sizeof (*parts));

      if (!parts)
        {
          _giza_reject (reader, GIZA_SAVED_NO_MEMORY);
          return;
        }
      same->parts = parts;
      same->size = size;
    }

  if (type == RECORD_PEN)
    part = _giza_read_pen (reader);
  else if (type == RECORD_FONT)
    part = _giza_read_font (reader);
  else if (type == RECORD_PATH)
    part = _giza_read_known_path (reader);
  else
    part = _giza_read_picture (reader, page);

  if (reader->left > 0)
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  if (!reader->error && type == RECORD_FONT)
    {
      const int error = _giza_add_font_costs (page->costs, part);

      _giza_reject (reader, error == GIZA_SAVED_TOO_MUCH ? GIZA_SAVED_DAMAGED : error);
    }
  if (part)
    same->parts[same->n++] = part;
}

/* Reads a page, whose memory is all 0. What has been read of it is there after an error. The
 * length is that of all pages. */
static void
_giza_read_page (giza_reader_t *reader, giza_saved_page_t *page, giza_costs_t *costs,
                 int is_svg, size_t length, uint32_t version)
{
  giza_page_reader_t parts;
  int hole_removed, type;
  uint32_t nrecords, i;
  size_t j;

  page->width = _giza_read_real (reader);
  page->height = _giza_read_real (reader);
  hole_removed = _giza_read_byte (reader, 1);
  nrecords = _giza_read_32 (reader);
  if (!_giza_is_sound_page (page->width, page->height)
      || nrecords > reader->left / MIN_RECORD)
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
  if (reader->error)
    return;

  page->drawing = _giza_drawing_create (1);
  if (page->drawing)
    page->drawing->hole_removed = hole_removed;
  else
    _giza_reject (reader, GIZA_SAVED_NO_MEMORY);

  memset (&parts, 0, sizeof (parts));
  parts.drawing = page->drawing;
  parts.costs = costs;
  parts.length = length;
  parts.is_svg = is_svg;
  parts.version = version;
  _giza_start_page_costs (costs, page->width, page->height);
  for (i = 0; i < nrecords && !reader->error; i++)
    {
      giza_reader_t contents;

      type = _giza_read_byte (reader, version == 1 ? RECORD_CLEAR : RECORD_AREA);
      contents = _giza_take_part (reader, _giza_read_integer (reader));
      if (contents.error)
        break;
      if (type != RECORD_PICTURE)
        _giza_add_record_costs (costs, contents.left, _giza_has_points ((giza_record_t) type));
      if (!_giza_costs_are_fine (costs, is_svg, length))
        _giza_reject (&contents, GIZA_SAVED_DAMAGED);
      if (type >= RECORD_PEN && type <= N_SHARED)
        _giza_read_shared (&contents, (giza_record_t) type, &parts);
      else
        _giza_read_step (&contents, (giza_record_t) type, &parts);
      _giza_reject (reader, contents.error);
    }

  for (type = RECORD_PEN; type <= N_SHARED; type++)
    {
      for (j = 0; j < parts.known[type].n; j++)
        _giza_free_part ((giza_record_t) type, parts.known[type].parts[j]);
      free (parts.known[type].parts);
    }
  if (!reader->error)
    _giza_reject (reader, _giza_end_page_costs (costs, page->drawing));
  if (!reader->error && !_giza_costs_are_fine (costs, is_svg, length))
    _giza_reject (reader, GIZA_SAVED_DAMAGED);
}

/* Reads the bytes of a list, which is that of an SVG file or of another one */
int
_giza_read_list (const unsigned char *data, size_t length, int is_svg,
                 giza_saved_file_t *saved)
{
  giza_reader_t reader = { data, length, 0 };
  const unsigned char *signature = _giza_take (&reader, strlen (SIGNATURE));
  uint32_t version = _giza_read_32 (&reader), following, checksum, npages, i;
  giza_costs_t costs;
  size_t left;

  saved->npages = 0;
  saved->pages = NULL;
  if (reader.error || memcmp (signature, SIGNATURE, strlen (SIGNATURE)) != 0 || version == 0)
    return GIZA_SAVED_DAMAGED;
  if (version > VERSION)
    return GIZA_SAVED_NEWER;

  following = _giza_read_32 (&reader);
  checksum = _giza_read_32 (&reader);
  if (reader.error || following != reader.left
      || checksum != _giza_checksum (GIZA_CHECKSUM_START, reader.data, reader.left))
    return GIZA_SAVED_DAMAGED;

  npages = _giza_read_32 (&reader);
  if (npages == 0 || npages > reader.left / MIN_PAGE || npages > INT_MAX)
    return GIZA_SAVED_DAMAGED;
  saved->pages = calloc (npages, sizeof (*saved->pages));
  if (!saved->pages)
    return GIZA_SAVED_NO_MEMORY;
  saved->npages = (int) npages;
  left = reader.left;
  _giza_start_costs (&costs, left);
  if (!_giza_costs_are_fine (&costs, is_svg, left))
    _giza_reject (&reader, GIZA_SAVED_DAMAGED);
  for (i = 0; i < npages && !reader.error; i++)
    _giza_read_page (&reader, &saved->pages[i], &costs, is_svg, left, version);
  _giza_free_costs (&costs);

  if (reader.left > 0)
    _giza_reject (&reader, GIZA_SAVED_DAMAGED);
  if (reader.error)
    _giza_saved_free (saved);
  return reader.error;
}

/**
 * Reads the bytes of a list, which can be from anybody. No more memory is asked for than
 * so many bytes can need. The drawings can be drawn on any device, pruned and added to.
 * Returns 0, or
 *  - GIZA_SAVED_DAMAGED if this is not a list, or not all of one, or if it has what no list
 *    can have by the rules of giza-drawing-limits.c,
 *  - GIZA_SAVED_NEWER if this version of giza cannot read it,
 *  - GIZA_SAVED_NO_MEMORY,
 * and then there are no pages.
 */
int
_giza_saved_decode (const unsigned char *data, size_t length, giza_saved_file_t *saved)
{
  return _giza_read_list (data, length, 1, saved);
}

/**
 * Frees the pages of a file and their drawings, and leaves none
 */
void
_giza_saved_free (giza_saved_file_t *saved)
{
  int i;

  for (i = 0; i < saved->npages; i++)
    _giza_drawing_destroy (saved->pages[i].drawing);
  free (saved->pages);
  saved->npages = 0;
  saved->pages = NULL;
}
