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
#include "giza-io-private.h"
#include "giza-drivers-private.h"
#include "giza-driver-pdf-private.h"
#include "giza-output-file-private.h"
#include <giza.h>
#include <stdio.h>
#include <string.h>
#include <cairo/cairo-pdf.h>

#define GIZA_DEFAULT_WIDTH 612  /* same as ps driver */
#define GIZA_DEFAULT_HEIGHT 459 /* use 4:3 aspect ratio */
#define GIZA_DEVICE_UNITS_PER_MM 2.8346
#define GIZA_DEVICE_UNITS_PER_PIXEL 0.765 /* so pixel resolution is same as pixel devices */
#define GIZA_DEVICE_INTERACTIVE 0
#define GIZA_DEVICE_EXTENSION ".pdf"

/* Paint the drawing as the next page of the file */
static void
_giza_paint_page_pdf (void)
{
  const giza_page_t *page = &Dev[id].page;
  double width, height;

  _giza_page_file_size (page, &width, &height);
  if (Dev[id].file)
    cairo_pdf_surface_set_size (Dev[id].file, width, height);
  else
    {
      char name[GIZA_MAX_PAGE_NAME];

      _giza_next_page_filename (name, sizeof (name));
      Dev[id].file = _giza_create_output_surface (name, cairo_pdf_surface_create_for_stream,
                                                  width, height);
      /* a list can be added to a file of this version, whose table of objects is text */
      cairo_pdf_surface_restrict_to_version (Dev[id].file, CAIRO_PDF_VERSION_1_4);
    }

  _giza_page_paint (page, Dev[id].surface, Dev[id].file);
  _giza_save_page ();
  cairo_surface_show_page (Dev[id].file);
}

/**
 * Opens a pdf device for drawing to.
 *
 * The routine does the following:
 *  -Sets the variables in the GIZA_Device structure Dev
 *  -Creates the cairo pdf surface, which is associated with a file
 *
 * Input:
 *  -vert :- if set to one the created surface is portrait
 */
int
_giza_open_device_pdf (double width, double height, int units, int vert)
{
  int style;

  giza_get_page_style (&style);
  if (style == GIZA_PAGE_STYLE_PGPLOT)
    return _giza_open_paged_device (GIZA_DEVICE_EXTENSION, width, height, units,
                                    _giza_paint_page_pdf);

  int lenext = strlen (GIZA_DEVICE_EXTENSION);
  int length = strlen (Dev[id].prefix) + lenext;
  char fileName[length + 1];
  _giza_get_filename_for_device(fileName,Dev[id].prefix,0,GIZA_DEVICE_EXTENSION,1);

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
      || _giza_create_output (fileName, cairo_pdf_surface_create_for_stream) != 0)
    return -1;
  return 0;
}

/**
 * Flushes the pdf surface.
 */
void
_giza_flush_device_pdf (void)
{
  cairo_surface_flush (Dev[id].surface);
}

/**
 * Advances the pdf device to its next page.
 */
void
_giza_change_page_pdf (void)
{
  if (Dev[id].paint_page)
    {
      _giza_change_paged_device ();
      return;
    }

  cairo_show_page (Dev[id].context);
}

/**
 * Closes the pdf device.
 *
 * Destroys the cairo surface freeing the associated memory
 */
void
_giza_close_device_pdf (void)
{
  if (Dev[id].paint_page)
    {
      _giza_end_paged_device ();
      _giza_finish_page_file (1);
      return;
    }

  if( Dev[id].surface==NULL )
      return;
  _giza_close_output ();
}
