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
 * PGPLOT's pages for PostScript, PDF, SVG and PNG files.
 *
 * What is drawn on such a page is recorded on a surface, in units of 1/1000 inch, and
 * painted on that of the file when the page is complete. It is kept as a list of steps
 * until then (giza-drawing.c), and recorded from that, in parts if there are many for an
 * SVG file. The rules for the size of the page and its place on the paper are those of
 * PGPLOT's psdriv.f.
 *
 * A page of a PNG file is drawn directly on its pixels, of which there are 85
 * to the inch, and written when it is complete. The rules are those of
 * PGPLOT's pndriv.c. There a pixel holds a color number, and the color of the
 * background is looked up when the file is written. Here the image is clear
 * where nothing or color 0 has been drawn, and color 0 is put under it then.
 *
 * A device for a PDF or SVG file that is opened with /APPEND has one page, on which the steps
 * of this device are. When it is closed they are put after those of the last page in the file,
 * and all pages of that are painted again.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-driver-screen-private.h"
#include "giza-drivers-private.h"
#include "giza-io-private.h"
#include "giza-output-file-private.h"
#include "giza-set-font-private.h"
#include <giza.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define POINTS_PER_INCH 72.
#define MM_PER_INCH 25.4

/* The defaults of psdriv.f, in inches */
#define DEFAULT_AREA_WIDTH 7.8
#define DEFAULT_AREA_HEIGHT 10.5
#define DEFAULT_HOFFSET 0.35
#define DEFAULT_VOFFSET 0.25
#define UNITS_PER_INCH 1000.
#define LINE_UNIT_INCHES 0.005

#define LETTER_WIDTH 8.5
#define LETTER_HEIGHT 11.

/* The scale and default size of pndriv.c, in pixels */
#define PIXELS_PER_INCH 85.
#define DEFAULT_IMAGE_WIDTH 850
#define DEFAULT_IMAGE_HEIGHT 680

#ifdef GIZA_PGPLOT_PAGES
static int _giza_page_style = GIZA_PAGE_STYLE_PGPLOT;
#else
static int _giza_page_style = GIZA_PAGE_STYLE_GIZA;
#endif

/**
 * Device: giza_set_page_style
 *
 * Synopsis: Sets the style of page used by the next PostScript, PDF, SVG or
 * PNG device to be opened, and how text is read on it. Devices that are already
 * open keep their own. The windows of giza-window always have PGPLOT's style, as
 * /PNG has it but for their size.
 *
 * Input:
 *  -style :- the new style
 *
 * Styles:
 *  -GIZA_PAGE_STYLE_GIZA   :- 8.5 by 6.375 inches, in units of a point, or
 *                             800 by 600 pixels. Text can also have signs and
 *                             names of TeX, such as 10^6 and \alpha.
 *  -GIZA_PAGE_STYLE_PGPLOT :- the page of PGPLOT's PostScript driver: 10.5 by
 *                             7.8 inches, in units of 1/1000 inch, or as set by
 *                             PGPLOT_PS_WIDTH, PGPLOT_PS_HEIGHT,
 *                             PGPLOT_PS_HOFFSET, PGPLOT_PS_VOFFSET and
 *                             PGPLOT_PS_BBOX. For PNG that of its PNG driver:
 *                             850 by 680 pixels, or as set by PGPLOT_PNG_WIDTH
 *                             and PGPLOT_PNG_HEIGHT, and 85 to the inch.
 *                             File names are used as given, and the second
 *                             page of p.png or p.svg is p_2.png or p_2.svg.
 *                             Colors are those of the same drivers, and /PS and
 *                             /VPS turn every color gray unless PGPLOT_PS_COLOR
 *                             is set.
 *                             PGOPEN takes colors 0 and 1 from the names in
 *                             PGPLOT_BACKGROUND and PGPLOT_FOREGROUND.
 *                             The first font is that of PGSCF(1). Except for PNG,
 *                             PGPLOT_PS_FONT chooses the family of its fonts:
 *                             Times, Helvetica, Courier, NewCentury or Zapf.
 *                             Text is read as PGPLOT does: 10\u6\d and \ga have a
 *                             meaning, and 10^6 and \alpha are as they are.
 *
 * Return value: zero if the style exists. Otherwise one, and the style is
 * unchanged.
 *
 * See Also: giza_get_page_style, giza_open_device
 */
int
giza_set_page_style (int style)
{
  if (style != GIZA_PAGE_STYLE_GIZA && style != GIZA_PAGE_STYLE_PGPLOT)
    {
      _giza_warning ("giza_set_page_style", "Invalid page style, style not set");
      return 1;
    }

  _giza_page_style = style;
  return 0;
}

/**
 * Device: giza_get_page_style
 *
 * Synopsis: Queries the style of page used by the next device to be opened.
 *
 * Output:
 *  -style :- gets set to the current style
 *
 * See Also: giza_set_page_style
 */
void
giza_get_page_style (int *style)
{
  *style = _giza_page_style;
}

/**
 * The value of an environment variable, or NULL if it is not set. As in
 * grgenv.f, one that is blank is not set.
 */
const char *
_giza_environment (const char *name)
{
  const char *text = getenv (name);

  return text && strspn (text, " ") < strlen (text) ? text : NULL;
}

/* A length in inches from an environment variable that holds a whole number
 * of thousandths of an inch, or the default if it is not set */
static double
_giza_length_from_environment (const char *name, double length)
{
  const char *text = _giza_environment (name);

  return text ? (double) strtol (text, NULL, 10) / 1000. : length;
}

/* The same for a length which must be positive to be used */
static double
_giza_size_from_environment (const char *name, double size)
{
  const double length = _giza_length_from_environment (name, size);

  return length > 0. ? length : size;
}

/* The default size of a PNG file, in inches. As in pndriv.c, both variables
 * must be positive numbers of pixels for either to be used. */
static void
_giza_image_size_from_environment (double *width, double *height)
{
  const char *width_text = getenv ("PGPLOT_PNG_WIDTH");
  const char *height_text = getenv ("PGPLOT_PNG_HEIGHT");
  int columns = width_text ? atoi (width_text) : 0;
  int rows = height_text ? atoi (height_text) : 0;

  if (columns <= 0 || rows <= 0)
    {
      columns = DEFAULT_IMAGE_WIDTH;
      rows = DEFAULT_IMAGE_HEIGHT;
    }
  *width = columns / PIXELS_PER_INCH;
  *height = rows / PIXELS_PER_INCH;
}

/* A size in whole units of the page, in inches. The meaning of units is that
 * of _giza_get_specified_size. */
static double
_giza_page_length (const giza_page_t *page, double size, int units)
{
  switch (units)
    {
    case GIZA_UNITS_INCHES:
      size *= page->units_per_inch;
      break;
    case GIZA_UNITS_MM:
      size *= page->units_per_inch / MM_PER_INCH;
      break;
    case GIZA_UNITS_PIXELS:
    case GIZA_UNITS_DEVICE:
      break;
    default:
      size *= 10. * page->units_per_inch / MM_PER_INCH;
      break;
    }
  return _giza_nint (size) / page->units_per_inch;
}

/**
 * Sets up the page for a kind of device, with the size given or, if that is
 * 0, 0, 0, the default for the device
 */
void
_giza_page_init (giza_page_t *page, const giza_device_kind_t *kind,
                 double width, double height, int units)
{
  const int landscape = kind->type == GIZA_DEVICE_PS
    || kind->type == GIZA_DEVICE_PDF || kind->type == GIZA_DEVICE_SVG;

  memset (page, 0, sizeof (*page));
  page->line_unit_mm = LINE_UNIT_INCHES * MM_PER_INCH;
  page->raster = kind->type == GIZA_DEVICE_PNG || kind->type == GIZA_DEVICE_SCREEN;
  page->listed = kind->type != GIZA_DEVICE_PNG;
  page->holes = kind->type == GIZA_DEVICE_PDF || kind->type == GIZA_DEVICE_VPDF
    || kind->type == GIZA_DEVICE_SVG || kind->type == GIZA_DEVICE_VSVG;
  if (page->raster)
    {
      page->units_per_inch = PIXELS_PER_INCH;
      _giza_image_size_from_environment (&page->default_width, &page->default_height);
    }
  else
    {
      page->units_per_inch = UNITS_PER_INCH;
      page->area_width =
        _giza_size_from_environment ("PGPLOT_PS_WIDTH", DEFAULT_AREA_WIDTH);
      page->area_height =
        _giza_size_from_environment ("PGPLOT_PS_HEIGHT", DEFAULT_AREA_HEIGHT);
      page->default_width = landscape ? page->area_height : page->area_width;
      page->default_height = landscape ? page->area_width : page->area_height;
    }

  if (kind->type == GIZA_DEVICE_PS || kind->type == GIZA_DEVICE_VPS)
    {
      const char *bbox = getenv ("PGPLOT_PS_BBOX");

      page->hoffset =
        _giza_length_from_environment ("PGPLOT_PS_HOFFSET", DEFAULT_HOFFSET);
      page->voffset =
        _giza_length_from_environment ("PGPLOT_PS_VOFFSET", DEFAULT_VOFFSET);
      page->paper_width = MAX (LETTER_WIDTH, page->hoffset + page->area_width);
      page->paper_height = MAX (LETTER_HEIGHT, page->voffset + page->area_height);
      page->rotated = landscape;
      page->full_bbox = bbox && strncasecmp (bbox, "MAX", 3) == 0;
      page->gray = kind->mono && !_giza_environment ("PGPLOT_PS_COLOR");
    }

  if (width > 0. && height > 0. && units > 0)
    {
      page->width = _giza_page_length (page, width, units);
      page->height = _giza_page_length (page, height, units);
    }
  else
    {
      page->width = page->default_width;
      page->height = page->default_height;
    }

  /* psdriv.f takes the size of the page as its default, and pndriv.c does not */
  if (!page->raster)
    {
      page->default_width = page->width;
      page->default_height = page->height;
    }
}

/**
 * A surface that records what is drawn on a page, in the units of the page, or
 * for a PNG file or a window its pixels
 */
cairo_surface_t *
_giza_page_begin (const giza_page_t *page)
{
  const double resolution = GIZA_RECORDED_PER_POINT * POINTS_PER_INCH;
  const double scale = resolution / page->units_per_inch;
  const cairo_rectangle_t extents = {
    0., 0., resolution * page->width, resolution * page->height
  };
  cairo_surface_t *drawing;

  if (page->raster)
    return cairo_image_surface_create (CAIRO_FORMAT_ARGB32,
                                       _giza_nint (page->width * page->units_per_inch),
                                       _giza_nint (page->height * page->units_per_inch));

  drawing = cairo_recording_surface_create (CAIRO_CONTENT_COLOR_ALPHA, &extents);
  cairo_surface_set_device_scale (drawing, scale, scale);
  return drawing;
}

/**
 * The size of the page in the file, in points. For PostScript this is the
 * paper, or as much more as a page set by the caller needs.
 */
void
_giza_page_file_size (const giza_page_t *page, double *width, double *height)
{
  const double across = page->rotated ? page->height : page->width;
  const double up = page->rotated ? page->width : page->height;

  *width = POINTS_PER_INCH * MAX (page->paper_width, page->hoffset + across);
  *height = POINTS_PER_INCH * MAX (page->paper_height, page->voffset + up);
}

/* The transformation from the units of the page to points in the file, both
 * with y downwards.
 *
 * psdriv.f turns a landscape page by 90 degrees after moving the origin to
 * (WIDTH+OFFW, OFFH), where WIDTH is the height of the page as the caller sees
 * it, so the top of the page is always at the horizontal offset. */
static void
_giza_page_matrix (const giza_page_t *page, cairo_matrix_t *matrix)
{
  const double scale = POINTS_PER_INCH / page->units_per_inch;
  const double left = POINTS_PER_INCH * page->hoffset;
  double width, height;

  _giza_page_file_size (page, &width, &height);
  if (page->rotated)
    cairo_matrix_init (matrix, 0., -scale, scale, 0.,
                       left, height - POINTS_PER_INCH * page->voffset);
  else
    cairo_matrix_init (matrix, scale, 0., 0., scale,
                       left, height - POINTS_PER_INCH * (page->voffset + page->height));
}

/* Finds the limits of what is drawn on a page, in the units of a recording. They are all 0 if
 * there is nothing. The list can be NULL.
 *
 * While cairo looks for the limits of a recording it keeps the area that all marks cover, as
 * rectangles. Each mark takes time for all rectangles that there are, so that a page of
 * scattered marks takes time with the square of their number. So this goes by parts of the
 * list, each with a recording of its own. Text counts as one mark here, whatever its length. */
static void
_giza_find_ink (const giza_page_t *page, cairo_surface_t *drawing, const giza_drawing_t *list,
                double *x1, double *y1, double *x2, double *y2)
{
  const int nsteps = list ? list->nsteps : 1;
  int i;

  *x1 = *y1 = *x2 = *y2 = 0.;
  for (i = 0; i < nsteps; i += MARKS_IN_PART)
    {
      cairo_surface_t *surface = drawing;
      double x, y, width, height;

      if (nsteps > MARKS_IN_PART)
        {
          giza_drawing_t part = *list;
          cairo_t *context;

          part.steps += i;
          part.nsteps = MIN (MARKS_IN_PART, nsteps - i);
          surface = _giza_page_begin (page);
          context = cairo_create (surface);
          _giza_drawing_replay (&part, context);
          cairo_destroy (context);
        }
      cairo_recording_surface_ink_extents (surface, &x, &y, &width, &height);
      if (surface != drawing)
        cairo_surface_destroy (surface);

      if (width <= 0. && height <= 0.)
        continue;
      if (*x2 <= *x1 && *y2 <= *y1)
        {
          *x1 = *x2 = x;
          *y1 = *y2 = y;
        }
      *x1 = MIN (*x1, x);
      *y1 = MIN (*y1, y);
      *x2 = MAX (*x2, x + width);
      *y2 = MAX (*y2, y + height);
    }
}

/**
 * Extends a box, which is empty if box[2] is 0, around what is drawn on a
 * page. As in psdriv.f it is in whole points, with y upwards. The list is that
 * of the steps on the drawing, or NULL.
 */
void
_giza_page_extend_box (const giza_page_t *page, cairo_surface_t *drawing,
                       const giza_drawing_t *list, int box[4])
{
  const double scale =
    page->units_per_inch / (GIZA_RECORDED_PER_POINT * POINTS_PER_INCH);
  cairo_matrix_t matrix;
  double file_width, file_height;
  double x1, y1, x2, y2;
  int left, bottom, right, top;

  _giza_find_ink (page, drawing, list, &x1, &y1, &x2, &y2);
  if (x2 <= x1 && y2 <= y1)
    return;

  _giza_page_file_size (page, &file_width, &file_height);
  _giza_page_matrix (page, &matrix);
  cairo_matrix_scale (&matrix, scale, scale);
  cairo_matrix_transform_point (&matrix, &x1, &y1);
  cairo_matrix_transform_point (&matrix, &x2, &y2);

  /* on the paper, with y upwards */
  left = (int) MAX (0., MIN (x1, x2));
  bottom = (int) MAX (0., file_height - MAX (y1, y2));
  right = 1 + (int) MAX (0., MAX (x1, x2));
  top = 1 + (int) MAX (0., file_height - MIN (y1, y2));

  if (box[2] == 0)
    {
      box[0] = left;
      box[1] = bottom;
    }
  box[0] = MIN (box[0], left);
  box[1] = MIN (box[1], bottom);
  box[2] = MAX (box[2], right);
  box[3] = MAX (box[3], top);
}

/**
 * Paints a drawing of the page on a file whose page has the size given by
 * _giza_page_file_size
 */
void
_giza_page_paint (const giza_page_t *page, cairo_surface_t *drawing, cairo_surface_t *file)
{
  cairo_t *context = cairo_create (file);
  cairo_matrix_t matrix;

  _giza_page_matrix (page, &matrix);
  cairo_set_matrix (context, &matrix);
  cairo_set_source_surface (context, drawing, 0., 0.);
  cairo_paint (context);
  cairo_destroy (context);
}

/* Whether a drawing has more lines, areas, images and pieces of text than one part */
static int
_giza_has_many_marks (const giza_drawing_t *drawing)
{
  int i, n = 0;

  for (i = 0; i < drawing->nsteps && n <= MARKS_IN_PART; i++)
    n += _giza_count_marks (&drawing->steps[i]);
  return n > MARKS_IN_PART;
}

/* Frees a part when the file that it is painted on is destroyed. Cairo's SVG surface does
 * not release its reference to it, so what the part holds is freed by finishing it. */
static void
_giza_free_part (void *part)
{
  cairo_surface_finish (part);
  cairo_surface_destroy (part);
}

/**
 * Paints the steps of a page on a file as _giza_page_paint does with a drawing of them, but
 * in parts, each of which is a recording of its own. Returns the first error in the steps.
 *
 * This is for SVG files with many marks. Before cairo writes a recording to one, it looks at
 * the box around each mark and keeps the area that all of them cover, as rectangles in the
 * units of the recording. Each mark takes time for all rectangles that there are, so that
 * scattered marks take time with the square of their number: some 10 s for 25000 in one
 * recording.
 *
 * Every step is painted over what is on the page, and so is each part. The page is therefore
 * the same as from one recording. Cairo makes a bitmap where an image is continued beyond its
 * sides, which then has the marks of the same part in it, and not those of the others.
 */
cairo_status_t
_giza_page_paint_parts (const giza_page_t *page, const giza_drawing_t *drawing,
                        cairo_surface_t *file)
{
  cairo_status_t status = drawing->status;
  giza_replay_t replay;
  int is_first = 1;

  _giza_replay_start (&replay, drawing);
  do
    {
      cairo_surface_t *part = _giza_page_begin (page);
      cairo_t *context = cairo_create (part);
      const int nmarks = _giza_replay_part (&replay, context, MARKS_IN_PART);

      if (status == CAIRO_STATUS_SUCCESS)
        status = cairo_status (context);
      cairo_destroy (context);
      /* the last part can have none, and a page with nothing on it has one part */
      if (nmarks > 0 || is_first)
        _giza_page_paint (page, part, file);
      /* the part is its own key, as no other surface has the same address until then */
      if (cairo_surface_set_user_data (file, (cairo_user_data_key_t *) part, part,
                                       _giza_free_part) != CAIRO_STATUS_SUCCESS)
        _giza_free_part (part);
      is_first = 0;
    }
  while (replay.next < drawing->nsteps);
  _giza_replay_end (&replay);
  return status;
}

/**
 * The name of the file for a page, counting from 1, of a device with one page
 * to a file. The first has the name of the device, as PGPLOT's pndriv.c has it.
 * The others have their number before the extension, where PGPLOT has it at the
 * end, as other programs know the type of a file by its extension.
 */
void
_giza_page_filename (const char *name, int page_number, char *out, int len)
{
  const char *slash = strrchr (name, '/');
  const char *file = slash ? slash + 1 : name;
  const char *extension = strrchr (file, '.');

  /* a name such as .p has none */
  if (!extension || extension == file)
    extension = name + strlen (name);
  if (page_number > 1)
    snprintf (out, (size_t) len, "%.*s_%d%s", (int) (extension - name), name, page_number,
              extension);
  else
    snprintf (out, (size_t) len, "%s", name);
}

/* The name of the device's file: the name given, or the default */
static void
_giza_paged_device_name (char *out, int len)
{
  snprintf (out, (size_t) len, "%s%s", Dev[id].prefix, Dev[id].extension);
}

/**
 * The name of the file for the next page, if it is to have its own
 */
void
_giza_next_page_filename (char *out, int len)
{
  char name[GIZA_MAX_PAGE_NAME];

  _giza_paged_device_name (name, sizeof (name));
  _giza_page_filename (name, Dev[id].pages + 1, out, len);
}

/**
 * Frees the surface, and the list of steps if there is one. Cairo's SVG surface does
 * not release its reference to a recording that it has painted, so what the recording
 * holds is freed by finishing it.
 */
void
_giza_free_drawing (void)
{
  cairo_surface_finish (Dev[id].surface);
  cairo_surface_destroy (Dev[id].surface);
  _giza_drawing_destroy (Dev[id].drawing);
  Dev[id].drawing = NULL;
}

/* Remove the drawing and its context from the device */
static void
_giza_discard_drawing (void)
{
  cairo_destroy (Dev[id].context);
  _giza_free_drawing ();
  Dev[id].context = NULL;
  Dev[id].surface = NULL;
}

/**
 * Replaces the drawing by an empty one of the device's current size
 */
void
_giza_new_drawing (void)
{
  giza_page_t *page = &Dev[id].page;

  if (Dev[id].surface)
    _giza_discard_drawing ();

  page->width = Dev[id].width / page->units_per_inch;
  page->height = Dev[id].height / page->units_per_inch;
  Dev[id].surface = _giza_page_begin (page);
  Dev[id].context = cairo_create (Dev[id].surface);
  /* without memory for a list the page is drawn on the surface */
  if (page->listed)
    Dev[id].drawing = _giza_drawing_create (page->holes);
  /* but cannot be added to one in a file */
  if (page->adds && !Dev[id].drawing)
    _giza_keep_page_error (CAIRO_STATUS_NO_MEMORY);
  _giza_clip_reset ();
  page->erased = 0;
  page->in_parts = 0;
  _giza_start_page_font ();

  /* the ends and corners of lines, as set for each page by psdriv.f and drawn
   * for other devices by grlin3.f */
  cairo_set_line_cap (Dev[id].context, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join (Dev[id].context, CAIRO_LINE_JOIN_ROUND);
}

/* Whether any pixel of an image is not clear. One that could not be created
 * counts as drawn, so that the error is reported when it is to be written. */
static int
_giza_image_is_drawn (cairo_surface_t *image)
{
  const int length = 4 * cairo_image_surface_get_width (image);
  const int height = cairo_image_surface_get_height (image);
  const int stride = cairo_image_surface_get_stride (image);
  const unsigned char *row;
  int x, y;

  if (cairo_surface_status (image) != CAIRO_STATUS_SUCCESS)
    return 1;

  cairo_surface_flush (image);
  row = cairo_image_surface_get_data (image);
  for (y = 0; y < height; y++, row += stride)
    for (x = 0; x < length; x++)
      if (row[x])
        return 1;
  return 0;
}

/**
 * Whether the current page, which is one of PGPLOT's, has anything on it or has
 * been erased, and so is to be output. One from which something is missing is too, so
 * that the error is reported.
 */
int
_giza_page_is_drawn (void)
{
  double x, y, width, height;

  if (Dev[id].page.erased)
    return 1;
  if (Dev[id].drawing)
    return Dev[id].drawing->status != CAIRO_STATUS_SUCCESS
      || _giza_drawing_has_ink (Dev[id].drawing);
  if (Dev[id].page.raster)
    return _giza_image_is_drawn (Dev[id].surface);

  cairo_recording_surface_ink_extents (Dev[id].surface, &x, &y, &width, &height);
  return width > 0. || height > 0.;
}

/**
 * Keeps the error by which something is missing on the current page, if there is one, to be
 * reported for the file
 */
void
_giza_keep_page_error (cairo_status_t status)
{
  char name[GIZA_MAX_PAGE_NAME];

  if (status == CAIRO_STATUS_SUCCESS)
    return;
  _giza_paged_device_name (name, sizeof (name));
  _giza_keep_write_error (name, cairo_status_to_string (status));
}

/* Replace the surface of the device, which has nothing on it, by one on which the
 * steps are drawn. An error is reported if any of them is missing. */
static void
_giza_record_steps (void)
{
  cairo_surface_t *surface = _giza_page_begin (&Dev[id].page);
  cairo_t *context = cairo_create (surface);
  cairo_status_t status = Dev[id].drawing->status;

  _giza_drawing_replay (Dev[id].drawing, context);
  if (status == CAIRO_STATUS_SUCCESS)
    status = cairo_status (context);
  cairo_destroy (context);
  cairo_surface_destroy (Dev[id].surface);
  Dev[id].surface = surface;
  _giza_keep_page_error (status);
}

/* Paint on the file what can be seen of the drawing. Nothing more can be drawn on the page. */
static void
_giza_paint_page (void)
{
  giza_page_t *page = &Dev[id].page;

  if (Dev[id].drawing)
    {
      _giza_drawing_prune (Dev[id].drawing);
      page->in_parts = (Dev[id].type == GIZA_DEVICE_SVG || Dev[id].type == GIZA_DEVICE_VSVG)
        && _giza_has_many_marks (Dev[id].drawing);
      if (!page->in_parts)
        _giza_record_steps ();
    }
  Dev[id].paint_page ();
  Dev[id].pages++;
  if (!page->raster)
    {
      page->default_width = page->width;
      page->default_height = page->height;
    }
}

/* Whether a page in a file has nothing to show, also if it was drawn on and then erased */
static int
_giza_has_nothing (const giza_drawing_t *drawing)
{
  int i;

  for (i = 0; i < drawing->nsteps; i++)
    if (!_giza_is_blank_clear (&drawing->steps[i]))
      return 0;
  return 1;
}

/* Prepares the current device to add to a file. The page gets the size of the last one in that,
 * unless there is nothing on it. Returns 0, or -1 if the file cannot be added to. */
static int
_giza_start_adding (const char *name)
{
  giza_page_t *page = &Dev[id].page;
  giza_saved_file_t saved;

  if (_giza_prepare_added_file (name, &saved) != 0)
    return -1;
  if (saved.npages > 0 && !_giza_has_nothing (saved.pages[saved.npages - 1].drawing))
    {
      page->width = page->default_width = saved.pages[saved.npages - 1].width;
      page->height = page->default_height = saved.pages[saved.npages - 1].height;
      page->continued = 1;
    }
  _giza_saved_free (&saved);
  return 0;
}

/**
 * Whether the size of the current page cannot be changed. That is so if the device adds to its
 * file, and there is something on the page.
 */
int
_giza_page_keeps_size (void)
{
  const giza_page_t *page = &Dev[id].page;

  return page->adds && ((page->continued && !page->cleared) || _giza_page_is_drawn ());
}

/**
 * Gives the current device its first page, whose size has been set. Returns 0, or -1 after a
 * message if it is too large.
 */
int
_giza_begin_paged_device (void)
{
  const giza_page_t *page = &Dev[id].page;
  cairo_status_t status;

  Dev[id].width = _giza_nint (page->width * page->units_per_inch);
  Dev[id].height = _giza_nint (page->height * page->units_per_inch);
  Dev[id].deviceUnitsPermm = page->units_per_inch / MM_PER_INCH;
  Dev[id].deviceUnitsPerPixel = 1.;
  Dev[id].isInteractive = 0;

  _giza_new_drawing ();
  status = cairo_surface_status (Dev[id].surface);
  if (status == CAIRO_STATUS_SUCCESS)
    return 0;

  _giza_error ("giza_open_device", "Cannot create a page of %d by %d units: %s",
               Dev[id].width, Dev[id].height, cairo_status_to_string (status));
  _giza_discard_drawing ();
  return -1;
}

/**
 * Opens the current device with one of PGPLOT's pages. Its file is checked here,
 * and gets a surface when a page is complete, as the size can be set until then.
 *
 * Returns 0, or -1 if the page is too large or the file cannot be written.
 */
int
_giza_open_paged_device (const char *extension, double width, double height,
                         int units, void (*paint_page) (void))
{
  giza_page_t *page = &Dev[id].page;
  char name[GIZA_MAX_PAGE_NAME];

  if (!Dev[id].named)
    snprintf (Dev[id].extension, sizeof (Dev[id].extension), "%s", extension);
  _giza_paged_device_name (name, sizeof (name));

  _giza_page_init (page, Dev[id].kind, width, height, units);
  if (Dev[id].append && page->holes)
    {
      if (_giza_start_adding (name) != 0)
        return -1;
      page->adds = 1;
    }
  if (_giza_begin_paged_device () != 0)
    return -1;

  if (!page->adds && _giza_prepare_output_file (name) != 0)
    {
      _giza_discard_drawing ();
      return -1;
    }

  /* from here on, closing the device writes the file */
  Dev[id].paint_page = paint_page;
  return 0;
}

/* Puts the current page aside if there is something on it, in place of an earlier one */
static void
_giza_put_page_aside (void)
{
  giza_ended_page_t *ended = &Dev[id].ended;

  if (!Dev[id].drawing || !_giza_page_is_drawn ())
    return;
  _giza_drawing_destroy (ended->drawing);
  ended->drawing = Dev[id].drawing;
  ended->width = Dev[id].page.width;
  ended->height = Dev[id].page.height;
  ended->cleared = Dev[id].page.cleared;
  Dev[id].drawing = NULL;
}

/**
 * Ends the current page and starts one of the device's current size, with a
 * new cairo context. As in PGPLOT, a page with nothing on it is not output.
 */
void
_giza_change_paged_device (void)
{
#ifdef _GIZA_HAS_SCREEN
  if (Dev[id].screen)
    {
      _giza_end_page_screen ();
      return;
    }
#endif
  if (Dev[id].page.adds)
    _giza_put_page_aside ();
  else if (_giza_page_is_drawn ())
    _giza_paint_page ();
  _giza_new_drawing ();
}

/**
 * Completes the current file, if there is one. Its name has the number of its
 * first page.
 */
void
_giza_finish_page_file (int page_number)
{
  cairo_status_t status;

  if (!Dev[id].file)
    return;
  if (Dev[id].output)
    {
      _giza_finish_output (Dev[id].file, 1);
      Dev[id].file = NULL;
      return;
    }

  cairo_surface_finish (Dev[id].file);
  status = cairo_surface_status (Dev[id].file);
  if (status != CAIRO_STATUS_SUCCESS)
    {
      char device[GIZA_MAX_PAGE_NAME], name[GIZA_MAX_PAGE_NAME];

      _giza_paged_device_name (device, sizeof (device));
      _giza_page_filename (device, page_number, name, sizeof (name));
      _giza_keep_write_error (name, cairo_status_to_string (status));
    }
  cairo_surface_destroy (Dev[id].file);
  Dev[id].file = NULL;
}

/* Puts the steps of a page after those of another one, which is made large enough for both.
 * The added one has none then. */
static void
_giza_join_pages (giza_saved_page_t *page, giza_saved_page_t *added)
{
  giza_drawing_t *to = page->drawing, *from = added->drawing;
  int i;

  if (to->status == CAIRO_STATUS_SUCCESS)
    to->status = from->status;
  for (i = 0; i < from->nsteps; i++)
    if (!_giza_drawing_add (to, from->steps[i]))
      to->status = CAIRO_STATUS_NO_MEMORY;
  from->nsteps = 0;
  to->hole_removed = to->hole_removed || from->hole_removed;
  page->width = MAX (page->width, added->width);
  page->height = MAX (page->height, added->height);
}

/* Paints a page with some steps on the file in place of the current one */
static void
_giza_paint_saved_page (giza_saved_page_t *page)
{
  _giza_free_drawing ();
  Dev[id].surface = NULL;
  Dev[id].drawing = page->drawing;
  page->drawing = NULL;
  Dev[id].page.width = page->width;
  Dev[id].page.height = page->height;
  _giza_paint_page ();
}

/* Adds what was drawn on the current device to the last page of its file, or writes a new file
 * if there is none. The file stays as it is if nothing was drawn. */
static void
_giza_add_to_file (void)
{
  giza_ended_page_t *ended = &Dev[id].ended;
  giza_saved_page_t added = { Dev[id].page.width, Dev[id].page.height, Dev[id].drawing };
  giza_saved_file_t saved;
  char name[GIZA_MAX_PAGE_NAME];
  int is_drawn = _giza_page_is_drawn (), cleared = Dev[id].page.cleared, i;

  _giza_paged_device_name (name, sizeof (name));
  if (!is_drawn && ended->drawing)
    {
      _giza_drawing_destroy (added.drawing);
      added.width = ended->width;
      added.height = ended->height;
      added.drawing = ended->drawing;
      cleared = ended->cleared;
      ended->drawing = NULL;
      is_drawn = 1;
    }
  Dev[id].drawing = NULL;

  /* without a list the error has been reported */
  if (added.drawing
      && (is_drawn || (_giza_writes_blank_file (name) && !_giza_output_file_exists (name)))
      && _giza_open_target (name, &saved) == 0)
    {
      giza_saved_page_t *last = saved.npages > 0 ? &saved.pages[saved.npages - 1] : NULL;
      cairo_status_t status = CAIRO_STATUS_SUCCESS;

      if (last && is_drawn)
        {
          if (cleared || _giza_has_nothing (last->drawing))
            {
              const giza_saved_page_t old = *last;

              *last = added;
              added = old;
            }
          else
            _giza_join_pages (last, &added);
          status = last->drawing->status;
        }

      if (status != CAIRO_STATUS_SUCCESS)
        _giza_keep_page_error (status);
      else if (!last)
        _giza_paint_saved_page (&added);
      else if (is_drawn)
        for (i = 0; i < saved.npages; i++)
          _giza_paint_saved_page (&saved.pages[i]);
      _giza_finish_page_file (1);
      _giza_close_target ();
      _giza_saved_free (&saved);
    }
  _giza_drawing_destroy (added.drawing);
  _giza_drawing_destroy (ended->drawing);
  ended->drawing = NULL;
}

/**
 * Ends the last page of the current device, whose context has been destroyed.
 * If there is nothing on any page, its file has one blank page or is not written.
 */
void
_giza_end_paged_device (void)
{
  char name[GIZA_MAX_PAGE_NAME];

  _giza_paged_device_name (name, sizeof (name));
  if (Dev[id].page.adds)
    _giza_add_to_file ();
  else if (_giza_page_is_drawn ()
      || (Dev[id].pages == 0 && _giza_writes_blank_file (name)))
    _giza_paint_page ();
  _giza_free_drawing ();
}

/**
 * The size in inches that PGPAP takes as the default for the current device,
 * which has one of PGPLOT's pages. In psdriv.f beginning a page replaces the
 * default by the size of that page, so this is the size of the last page that
 * was drawn on, if there is one. In pndriv.c the default is always the same, and
 * in the drivers of windows it is the size that the window has.
 */
void
_giza_default_page_size (double *width, double *height)
{
  const giza_page_t *page = &Dev[id].page;
  const int drawn = Dev[id].paint_page && !page->raster && _giza_page_is_drawn ();

  *width = drawn ? page->width : page->default_width;
  *height = drawn ? page->height : page->default_height;
}
