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
 * The list of steps in the bytes of a PDF or SVG file. What the list is made of is in
 * giza-drawing-file.c.
 *
 * A PDF file has an update after what cairo wrote, as in section 7.5.6 of ISO 32000-1: a
 * stream object with the list, and the catalog again, in which /PieceInfo refers to it. An
 * SVG file has a metadata element before its end, with the list in base 64.
 *
 * With the list there is a checksum of the rest of the file, FNV-1a as well. A list is only
 * read if this is right. So when another program has changed the file, or has added to it,
 * the list is not used, as it no longer is what the file shows.
 */

#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-drivers-private.h"
#include <ctype.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/*************************************************************
 *
 *  Writing and reading the text of files
 *
 *************************************************************/

/* Puts up to 255 characters of text, made as printf does it */
static void
_giza_put_text (giza_bytes_t *bytes, const char *format, ...)
{
  char text[256];
  va_list arguments;

  va_start (arguments, format);
  vsnprintf (text, sizeof (text), format, arguments);
  va_end (arguments);
  _giza_put_bytes (bytes, text, strlen (text));
}

/* Goes on past a word, and any white space before it, if that is next. Returns whether it
 * is. */
static int
_giza_accept (giza_reader_t *reader, const char *word)
{
  const size_t length = strlen (word);

  while (!reader->error && reader->left > 0 && isspace (*reader->data))
    _giza_take (reader, 1);
  if (reader->error || reader->left < length || memcmp (reader->data, word, length) != 0)
    return 0;
  _giza_take (reader, length);
  return 1;
}

/* The same for a word that has to be there */
static void
_giza_expect (giza_reader_t *reader, const char *word)
{
  if (!_giza_accept (reader, word))
    _giza_reject (reader, GIZA_SAVED_FOREIGN);
}

/* Whether a digit is next after any white space, past which it goes on */
static int
_giza_is_at_digit (giza_reader_t *reader)
{
  _giza_accept (reader, "");
  return !reader->error && reader->left > 0 && isdigit (*reader->data);
}

/* A decimal number after any white space, which has to be there */
static size_t
_giza_read_decimal (giza_reader_t *reader)
{
  size_t value = 0;

  if (!_giza_is_at_digit (reader))
    _giza_reject (reader, GIZA_SAVED_FOREIGN);
  while (!reader->error && reader->left > 0 && isdigit (*reader->data))
    {
      const size_t digit = (size_t) (*_giza_take (reader, 1) - '0');

      if (value > (SIZE_MAX - digit) / 10)
        _giza_reject (reader, GIZA_SAVED_FOREIGN);
      else
        value = 10 * value + digit;
    }
  return reader->error ? 0 : value;
}

/* A checksum as the 8 digits that CHECKSUM_FORMAT gives it */
#define CHECKSUM_FORMAT "%08" PRIx32

static uint32_t
_giza_read_checksum (giza_reader_t *reader)
{
  static const char digits[] = "0123456789abcdef";
  const unsigned char *data = _giza_take (reader, 8);
  uint32_t value = 0;
  int i;

  for (i = 0; data && i < 8; i++)
    {
      const char *digit = memchr (digits, data[i], 16);

      if (!digit)
        {
          _giza_reject (reader, GIZA_SAVED_FOREIGN);
          return 0;
        }
      value = value << 4 | (uint32_t) (digit - digits);
    }
  return value;
}

/* The checksum of a file without a part of it */
static uint32_t
_giza_checksum_around (const unsigned char *file, size_t length, size_t start, size_t end)
{
  return _giza_checksum (_giza_checksum (GIZA_CHECKSUM_START, file, start), file + end,
                         length - end);
}

static int
_giza_ends_with (const unsigned char *data, size_t length, const char *word)
{
  const size_t size = strlen (word);

  return length >= size && memcmp (data + length - size, word, size) == 0;
}

/* How many bytes there are before a word, or all of them if it is not there */
static size_t
_giza_find_word (const unsigned char *data, size_t length, const char *word)
{
  const size_t size = strlen (word);
  size_t i;

  for (i = 0; i + size <= length; i++)
    if (memcmp (data + i, word, size) == 0)
      return i;
  return length;
}

/*************************************************************
 *
 *  A list in a PDF file
 *
 *************************************************************/

/* The number of bytes of an entry in the table that says where the objects are */
#define PDF_ENTRY 20

/* An entry has room for ten digits */
#define PDF_MAX_LENGTH UINT64_C (9999999999)

/* What is around the checksum, the length, and the bytes of the list in its object */
#define PDF_LIST "0 obj\n<< /Type /GizaDrawing\n   /Checksum <"
#define PDF_LENGTH ">\n   /Length "
#define PDF_STREAM ">>\nstream\n"
#define PDF_END_LIST "endstream\nendobj\n"

/* The start of what the catalog gets, at its end */
#define PDF_PIECE "\n   /PieceInfo "

/* What the end of a PDF file says */
typedef struct {
  size_t table;                  /* where the table of its last update is */
  size_t size;                   /* 1 more than the highest number of an object */
  size_t root, info;             /* the numbers of the catalog and of what has the date */
  size_t catalog, last;          /* where the catalog and the object with that number are */
} giza_pdf_t;

/* Goes on past the table, and returns where it has some object, or 0 */
static size_t
_giza_read_table (giza_reader_t *reader, size_t object)
{
  size_t place = 0;

  while (_giza_is_at_digit (reader))
    {
      const size_t first = _giza_read_decimal (reader);
      const size_t n = _giza_read_decimal (reader);

      if (!_giza_is_at_digit (reader) || n > reader->left / PDF_ENTRY)
        _giza_reject (reader, GIZA_SAVED_FOREIGN);
      else
        {
          giza_reader_t entries = _giza_take_part (reader, n * PDF_ENTRY);

          if (object >= first && object - first < n)
            {
              _giza_take (&entries, (object - first) * PDF_ENTRY);
              place = _giza_read_decimal (&entries);
            }
        }
    }
  return reader->error ? 0 : place;
}

/* A reference to an object, whose generation is 0 */
static size_t
_giza_read_reference (giza_reader_t *reader)
{
  const size_t object = _giza_read_decimal (reader);

  _giza_expect (reader, "0 R");
  return object;
}

/* Reads the end of a file. Returns whether it is as cairo writes it, or as it is once there
 * is a list. */
static int
_giza_read_pdf (const unsigned char *file, size_t length, giza_pdf_t *pdf)
{
  static const char end[] = "\n%%EOF\n";
  giza_reader_t reader = { file, length, 0 }, table;
  size_t i;

  if (!_giza_ends_with (file, length, end))
    return 0;
  for (i = length - strlen (end); i > 0 && isdigit (file[i - 1]); i--)
    ;
  if (!_giza_ends_with (file, i, "startxref\n"))
    return 0;
  _giza_take (&reader, i);
  pdf->table = _giza_read_decimal (&reader);
  if (reader.error || pdf->table >= length)
    return 0;

  reader.data = file + pdf->table;
  reader.left = length - pdf->table;
  _giza_expect (&reader, "xref");
  table = reader;
  _giza_read_table (&reader, SIZE_MAX);
  _giza_expect (&reader, "trailer");
  _giza_expect (&reader, "<<");
  _giza_expect (&reader, "/Size");
  pdf->size = _giza_read_decimal (&reader);
  _giza_expect (&reader, "/Root");
  pdf->root = _giza_read_reference (&reader);
  _giza_expect (&reader, "/Info");
  pdf->info = _giza_read_reference (&reader);
  if (_giza_accept (&reader, "/Prev"))
    _giza_read_decimal (&reader);
  _giza_expect (&reader, ">>");
  _giza_expect (&reader, "startxref");
  if (_giza_read_decimal (&reader) != pdf->table)
    return 0;
  _giza_expect (&reader, "%%EOF\n");
  if (reader.error || reader.left > 0 || pdf->size == 0)
    return 0;

  reader = table;
  pdf->catalog = _giza_read_table (&reader, pdf->root);
  reader = table;
  pdf->last = _giza_read_table (&reader, pdf->size - 1);
  return pdf->catalog > 0 && pdf->catalog < pdf->table
    && pdf->last > 0 && pdf->last < pdf->table;
}

/* Puts the object that is the catalog again, with a reference to another one. Returns 0 if
 * it does not have the form that cairo gives it. */
static int
_giza_put_catalog (giza_bytes_t *bytes, const giza_pdf_t *pdf, size_t object)
{
  giza_reader_t reader = { bytes->data + pdf->catalog, pdf->table - pdf->catalog, 0 };
  const time_t now = time (NULL);
  const struct tm *utc = gmtime (&now);
  char date[20] = "19700101000000";
  size_t start, n;

  if (_giza_read_decimal (&reader) != pdf->root)
    return 0;
  _giza_expect (&reader, "0 obj");
  _giza_expect (&reader, "<<");
  n = reader.error ? reader.left
    : _giza_find_word (reader.data, reader.left, "\n>>\nendobj\n");
  if (n == reader.left)
    return 0;

  /* all but the reference to a list that the file has already */
  n = _giza_find_word (reader.data, n, PDF_PIECE);
  start = pdf->table - reader.left;
  if (utc)
    strftime (date, sizeof (date), "%Y%m%d%H%M%S", utc);
  _giza_put_text (bytes, "%zu 0 obj\n<<", pdf->root);
  if (_giza_reserve (bytes, n))
    _giza_put_bytes (bytes, bytes->data + start, n);
  _giza_put_text (bytes, "%s<< /Giza << /LastModified (D:%sZ) /Private %zu 0 R >> >>\n"
                  ">>\nendobj\n", PDF_PIECE, date, object);
  return 1;
}

/* Adds a list to a PDF file */
static int
_giza_put_pdf (giza_bytes_t *file, const giza_bytes_t *list)
{
  const size_t start = file->length;
  size_t digits, catalog, table;
  giza_pdf_t pdf;
  char checksum[9];

  if (!_giza_read_pdf (file->data, file->length, &pdf))
    return GIZA_SAVED_FOREIGN;

  _giza_put_text (file, "%zu %s", pdf.size, PDF_LIST);
  digits = file->length;
  _giza_put_text (file, "00000000%s%zu\n%s", PDF_LENGTH, list->length, PDF_STREAM);
  _giza_put_bytes (file, list->data, list->length);
  _giza_put_text (file, "\n%s", PDF_END_LIST);
  catalog = file->length;
  if (file->failed)
    return GIZA_SAVED_NO_MEMORY;
  if (!_giza_put_catalog (file, &pdf, pdf.size))
    return GIZA_SAVED_FOREIGN;

  table = file->length;
  _giza_put_text (file, "xref\n0 1\n0000000000 65535 f \n%zu 1\n%010zu 00000 n \n"
                  "%zu 1\n%010zu 00000 n \n", pdf.root, catalog, pdf.size, start);
  _giza_put_text (file, "trailer\n<< /Size %zu\n   /Root %zu 0 R\n   /Info %zu 0 R\n"
                  "   /Prev %zu\n>>\nstartxref\n%zu\n%%%%EOF\n", pdf.size + 1, pdf.root,
                  pdf.info, pdf.table, table);
  if (file->failed || (uint64_t) table > PDF_MAX_LENGTH)
    return GIZA_SAVED_NO_MEMORY;

  snprintf (checksum, sizeof (checksum), CHECKSUM_FORMAT,
            _giza_checksum_around (file->data, file->length, start, catalog));
  memcpy (file->data + digits, checksum, 8);
  return 0;
}

/* Finds the list in a PDF file, which is the object with the highest number. Returns whether
 * it is there and the rest of the file has not changed. */
static int
_giza_get_pdf (const unsigned char *file, size_t length, giza_reader_t *list)
{
  giza_reader_t reader = { file, length, 0 };
  giza_pdf_t pdf;
  uint32_t checksum;
  size_t size;

  if (!_giza_read_pdf (file, length, &pdf))
    return 0;
  _giza_take (&reader, pdf.last);
  if (_giza_read_decimal (&reader) != pdf.size - 1)
    return 0;
  _giza_expect (&reader, PDF_LIST);
  checksum = _giza_read_checksum (&reader);
  _giza_expect (&reader, PDF_LENGTH);
  size = _giza_read_decimal (&reader);
  _giza_expect (&reader, PDF_STREAM);
  *list = _giza_take_part (&reader, size);
  _giza_expect (&reader, PDF_END_LIST);
  return !reader.error
    && checksum == _giza_checksum_around (file, length, pdf.last, length - reader.left);
}

/*************************************************************
 *
 *  A list in an SVG file
 *
 *************************************************************/

#define SVG_LIST "<metadata>" \
  "<giza:drawing xmlns:giza=\"https://github.com/danieljprice/giza\" checksum=\""
#define SVG_END_LIST "</giza:drawing></metadata>\n"
#define SVG_END "</svg>\n"

/* The characters of base 64, and the one that fills the last group of four */
static const char base64[] =
  "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=";

#define BASE64_FILL 64

/* Adds a list to an SVG file */
static int
_giza_put_svg (giza_bytes_t *file, const giza_bytes_t *list)
{
  const uint32_t checksum = _giza_checksum (GIZA_CHECKSUM_START, file->data, file->length);
  size_t i;

  if (!_giza_ends_with (file->data, file->length, SVG_END))
    return GIZA_SAVED_FOREIGN;
  if (!_giza_reserve (file, (list->length + 2) / 3 * 4 + 256))
    return GIZA_SAVED_NO_MEMORY;

  file->length -= strlen (SVG_END);
  _giza_put_text (file, "%s" CHECKSUM_FORMAT "\">", SVG_LIST, checksum);
  for (i = 0; i < list->length; i += 3)
    {
      const size_t left = list->length - i;
      const unsigned char *from = list->data + i;
      const uint32_t bits = (uint32_t) from[0] << 16
        | (left > 1 ? (uint32_t) from[1] << 8 : 0) | (left > 2 ? from[2] : 0);

      _giza_put_byte (file, base64[bits >> 18]);
      _giza_put_byte (file, base64[bits >> 12 & 63]);
      _giza_put_byte (file, base64[left > 1 ? bits >> 6 & 63 : BASE64_FILL]);
      _giza_put_byte (file, base64[left > 2 ? bits & 63 : BASE64_FILL]);
    }
  _giza_put_text (file, "%s%s", SVG_END_LIST, SVG_END);
  return 0;
}

/* Finds the list in an SVG file, still in base 64. Returns whether it is there and the rest
 * of the file has not changed. */
static int
_giza_get_svg (const unsigned char *file, size_t length, giza_reader_t *list)
{
  static const char end[] = SVG_END_LIST SVG_END;
  const size_t before = strlen (SVG_LIST) + 8 + strlen ("\">");
  giza_reader_t reader = { file, length, 0 };
  size_t start, stop;
  uint32_t checksum;

  if (!_giza_ends_with (file, length, end))
    return 0;
  stop = length - strlen (end);
  for (start = stop; start > 0 && memchr (base64, file[start - 1], strlen (base64)); start--)
    ;
  if (start < before)
    return 0;

  _giza_take (&reader, start - before);
  _giza_expect (&reader, SVG_LIST);
  checksum = _giza_read_checksum (&reader);
  _giza_expect (&reader, "\">");
  *list = _giza_take_part (&reader, stop - start);
  return !reader.error && reader.left == strlen (end)
    && checksum == _giza_checksum_around (file, length, start - before,
                                          length - strlen (SVG_END));
}

/* Reads base 64. Returns 0, or why it cannot. The caller frees the bytes in any case. */
static int
_giza_decode_base64 (const giza_reader_t *text, giza_bytes_t *bytes)
{
  unsigned char values[256] = { 0 };
  size_t i;
  int j;

  if (text->left % 4 != 0)
    return GIZA_SAVED_DAMAGED;
  if (!_giza_reserve (bytes, text->left / 4 * 3))
    return GIZA_SAVED_NO_MEMORY;
  for (j = 0; j <= BASE64_FILL; j++)
    values[(unsigned char) base64[j]] = (unsigned char) j;

  for (i = 0; i < text->left; i += 4)
    {
      uint32_t bits = 0;
      int n = 0;             /* of the characters before those that fill the group */

      for (j = 0; j < 4; j++)
        {
          const int value = values[text->data[i + (size_t) j]];

          if (value != BASE64_FILL && n == j)
            n++;
          else if (value != BASE64_FILL || i + 4 < text->left || j < 2)
            return GIZA_SAVED_DAMAGED;
          bits = bits << 6 | (uint32_t) (value & 63);
        }
      for (j = 0; j < n - 1; j++)
        _giza_put_byte (bytes, (int) (bits >> (16 - 8 * j) & 255));
    }
  return 0;
}

/*************************************************************
 *
 *  A list in a file
 *
 *************************************************************/

/**
 * Adds a list with some pages to the bytes of a file that cairo has completed, whose memory
 * can move. Returns 0, or
 *  - GIZA_SAVED_FOREIGN if the file does not have the form that cairo gives it,
 *  - GIZA_SAVED_TOO_MUCH or GIZA_SAVED_FONT_FILE if a list cannot have such pages,
 *  - GIZA_SAVED_NO_MEMORY,
 * and then the file is as before.
 */
int
_giza_saved_put_pages (int type, unsigned char **file, size_t *length,
                       const giza_saved_pages_t *pages)
{
  giza_bytes_t list = { NULL, 0, 0, 0 }, bytes = { *file, *length, *length, 0 };
  int error = _giza_put_list (&list, pages, _giza_is_svg (type));

  if (!error)
    {
      if (type == GIZA_DEVICE_PDF || type == GIZA_DEVICE_VPDF)
        error = _giza_put_pdf (&bytes, &list);
      else if (_giza_is_svg (type))
        error = _giza_put_svg (&bytes, &list);
      else
        error = GIZA_SAVED_FOREIGN;
    }

  free (list.data);
  *file = bytes.data;
  if (!error)
    *length = bytes.length;
  return error;
}

/**
 * The same with pages whose drawings there are
 */
int
_giza_saved_put (int type, unsigned char **file, size_t *length,
                 const giza_saved_file_t *saved)
{
  giza_saved_pages_t pages = _giza_add_pages (saved);
  const int error = _giza_saved_put_pages (type, file, length, &pages);

  _giza_saved_free_pages (&pages);
  return error;
}

/**
 * Reads the list in the bytes of a file, which can be from anybody. Returns 0, or
 * GIZA_SAVED_FOREIGN if there is none, or if anything else in the file is not as it was
 * when the list was added, or an error of _giza_saved_decode. There are no pages then. Those
 * of a PDF file may take too much to draw them on an SVG file.
 */
int
_giza_saved_get (int type, const unsigned char *file, size_t length, giza_saved_file_t *saved)
{
  giza_reader_t list;
  giza_bytes_t bytes = { NULL, 0, 0, 0 };
  int error = GIZA_SAVED_FOREIGN;

  saved->npages = 0;
  saved->pages = NULL;
  if (type == GIZA_DEVICE_PDF || type == GIZA_DEVICE_VPDF)
    {
      if (_giza_get_pdf (file, length, &list))
        error = _giza_read_list (list.data, list.left, 0, saved);
    }
  else if (_giza_is_svg (type))
    {
      if (_giza_get_svg (file, length, &list))
        error = _giza_decode_base64 (&list, &bytes);
      if (!error)
        error = _giza_read_list (bytes.data, bytes.length, 1, saved);
      free (bytes.data);
    }
  return error;
}
