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
#include "giza-io-private.h"
#include "giza-driver-svg-private.h"
#include "giza-drivers-private.h"
#include "giza-output-file-private.h"

#include <giza.h>
#include <string.h>
#include <stdio.h>
#include <cairo/cairo-svg.h>

#define GIZA_DEFAULT_WIDTH 612
#define GIZA_DEFAULT_HEIGHT 459 /* use 4:3 aspect ratio */
#define GIZA_DEVICE_UNITS_PER_MM 2.8346
#define GIZA_DEVICE_UNITS_PER_PIXEL 0.765 /* so pixel resolution is same as pixel devices */
#define GIZA_DEVICE_INTERACTIVE 0
#define GIZA_DEVICE_EXTENSION ".svg"

/* Pixels to the inch in the bitmap that cairo makes of what an SVG file cannot have, such as
 * an image that is continued beyond its sides. This is cairo's own number for a file that is
 * drawn on without a recording. */
#define BITMAP_RESOLUTION 300.

/* Paint the drawing on the next file, as each page has its own */
static void
_giza_paint_page_svg (void)
{
  const giza_page_t *page = &Dev[id].page;
  char name[GIZA_MAX_PAGE_NAME];
  double width, height;

  _giza_page_file_size (page, &width, &height);
  _giza_next_page_filename (name, sizeof (name));
  Dev[id].file = _giza_create_output_surface (name, cairo_svg_surface_create_for_stream,
                                              width, height);
#if CAIRO_VERSION >= CAIRO_VERSION_ENCODE(1, 16, 0)
  /* the size is in points, which cairo 1.18 writes as pixels unless told */
  cairo_svg_surface_set_document_unit (Dev[id].file, CAIRO_SVG_UNIT_PT);
#endif
  /* cairo takes the units of the recording to be points */
  cairo_surface_set_fallback_resolution (Dev[id].file,
                                         BITMAP_RESOLUTION / GIZA_RECORDED_PER_POINT,
                                         BITMAP_RESOLUTION / GIZA_RECORDED_PER_POINT);
  if (Dev[id].drawing && _giza_has_sharp_image (Dev[id].drawing))
    _giza_keep_images_sharp ();
  if (page->in_parts)
    _giza_keep_page_error (_giza_page_paint_parts (page, Dev[id].drawing, Dev[id].file));
  else
    _giza_page_paint (page, Dev[id].surface, Dev[id].file);
  _giza_save_page ();
  _giza_finish_page_file (Dev[id].pages + 1);
}

/**
 * Opens an svg device for drawing to.
 *
 * The routine does the following:
 *  -Sets variables in the GIZA_Device structure Dev
 *  -Creates the cairo svg surface which is associated with a file
 *
 * Input:
 *  vert :- If set to one the created surface is portrait
 */
int
_giza_open_device_svg (double width, double height, int units, int vert)
{
  int style;

  giza_get_page_style (&style);
  if (style == GIZA_PAGE_STYLE_PGPLOT)
    return _giza_open_paged_device (GIZA_DEVICE_EXTENSION, width, height, units,
                                    _giza_paint_page_svg);

  int lenext = strlen (GIZA_DEVICE_EXTENSION);
  int length = strlen (Dev[id].prefix) + lenext + 5;
  char fileName[length + 1];
  _giza_get_filename_for_device(fileName,Dev[id].prefix,Dev[id].pgNum,GIZA_DEVICE_EXTENSION,1);

  Dev[id].deviceUnitsPermm    = GIZA_DEVICE_UNITS_PER_MM;
  Dev[id].deviceUnitsPerPixel = GIZA_DEVICE_UNITS_PER_PIXEL;
  Dev[id].isInteractive       = GIZA_DEVICE_INTERACTIVE;
  Dev[id].defaultBackgroundAlpha = 0.;

  /* set all device specific settings */
  if (width > 0. && height > 0. && units > 0)
    {
      _giza_get_specified_size(width,height,units,&Dev[id].width, &Dev[id].height);
    }
  else if (vert)
    {
      Dev[id].height = GIZA_DEFAULT_WIDTH;
      Dev[id].width  = GIZA_DEFAULT_HEIGHT;
    }
  else
    {
      Dev[id].width  = GIZA_DEFAULT_WIDTH;
      Dev[id].height = GIZA_DEFAULT_HEIGHT;
    }

  if (_giza_prepare_output_file (fileName) != 0
      || _giza_create_output (fileName, cairo_svg_surface_create_for_stream) != 0)
    return -1;
  return 0;
}

/**
 * Flush the svg
 */
void
_giza_flush_device_svg (void)
{
  cairo_surface_flush (Dev[id].surface);
}

/**
 * Closes the svg device
 */
void
_giza_close_device_svg (void)
{
  if (Dev[id].paint_page)
    {
      _giza_end_paged_device ();
      return;
    }

  if( Dev[id].surface==NULL )
      return;
  _giza_close_output ();
}

/**
 * Change the page
 */
void
_giza_change_page_svg (void)
{
  if (Dev[id].paint_page)
    {
      _giza_change_paged_device ();
      return;
    }

  int lenext = strlen (GIZA_DEVICE_EXTENSION);
  int length = strlen (Dev[id].prefix) + lenext + 5;
  char fileName[length + 1];

  /* the first file is giza_0000.svg and not giza.svg if part of a sequence */
  if (Dev[id].pgNum == 0) {
     char fileNameold[length + 1];
     /* retrieve the name of the original file and what revised name should be */
     _giza_get_filename_for_device(fileNameold,Dev[id].prefix,Dev[id].pgNum,GIZA_DEVICE_EXTENSION,1);
     _giza_get_filename_for_device(fileName,   Dev[id].prefix,Dev[id].pgNum,GIZA_DEVICE_EXTENSION,0);
     _giza_rename_output (fileNameold, fileName);
  }

  /* Close the old svg */
  cairo_destroy (Dev[id].context);
  Dev[id].context = NULL;
  _giza_close_output ();

  /* name the new svg */
  _giza_get_filename_for_device(fileName,Dev[id].prefix,Dev[id].pgNum + 1,GIZA_DEVICE_EXTENSION,0);

  /* Open it */
  if (_giza_create_output (fileName, cairo_svg_surface_create_for_stream) != 0)
    return;

  Dev[id].context = cairo_create (Dev[id].surface);
  if (!Dev[id].context)
    {
      _giza_error ("giza_change_page_svg", "Could not create cairo context");
      return;
    }
}
