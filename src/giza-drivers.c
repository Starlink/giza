/* giza - a scientific plotting library built on cairo
 *
 * Copyright (c) 2010      James Wetter and Daniel Price
 * Copyright (c) 2010-2015 Daniel Price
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
#include "giza-drivers-private.h"
#include "giza-driver-xw-private.h"
#include "giza-driver-png-private.h"
#include "giza-driver-mp4-private.h"
#include "giza-driver-pdf-private.h"
#include "giza-driver-osxcocoa-private.h"
#include "giza-driver-ps-private.h"
#include "giza-driver-screen-private.h"
#include "giza-driver-eps-private.h"
#include "giza-driver-svg-private.h"
#include "giza-driver-null-private.h"
#include "giza-driver-cairo-private.h"
#include "giza-io-private.h"
#include "giza-output-file-private.h"
#include "giza-viewport-private.h"
#include "giza-window-private.h"
#include "giza-transforms-private.h"
#include "giza-character-size-private.h"
#include "giza-text-private.h"
#include "giza-set-font-private.h"
#include "giza-colour-private.h"
#include "giza-arrow-style-private.h"
#include "giza-fill-private.h"
#include "giza-line-style-private.h"
#include "giza-band-private.h"
#include "giza-save-private.h"
#include "giza-stroke-private.h"
#include "giza-subpanel-private.h"
#include "giza-text-background-private.h"
#include <giza.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <string.h>
#include <time.h>
#include <locale.h>
#include <unistd.h>

#define GIZA_DEFAULT_MARGIN 0

static void _giza_set_prefix (const char *prefix);
static int _giza_get_internal_id(int devid);
void _giza_close_device_unchecked (void);
void _giza_init_device_struct(giza_device_t*);

/**
 * One-time initialisation of the Dev[] array (shared by all open paths).
 */
void
_giza_init_all_devices_once (void)
{
  static int didInit = 0;

  if (didInit)
    return;

  giza_device_t *pDev;
  for (pDev = &Dev[0]; pDev < &Dev[GIZA_MAX_DEVICES]; pDev++)
    _giza_init_device_struct (pDev);
  didInit = 1;
}

/**
 * Finds a device that is not open, for one that is about to be opened. Its struct is in its known
 * state. Returns -1 after a message if there is none.
 *
 * A jump out of a function that opened or closed a device can have left a part of it. Its files
 * are closed. Nobody knows what of the rest is still there, so that nothing else is freed.
 */
int
_giza_find_free_device (const char *source)
{
  int i;

  _giza_close_files_left ();
  for (i = 0; i < GIZA_MAX_DEVICES; i++)
    if (!Dev[i].deviceOpen && Dev[i].type != GIZA_DEVICE_IV)
      _giza_init_device_struct (&Dev[i]);
  for (i = 0; i < GIZA_MAX_DEVICES; i++)
    if (!Dev[i].deviceOpen)
      return i;
  _giza_error (source, "No more free devices (%d in use). Close some first.", GIZA_MAX_DEVICES);
  return -1;
}

/**
 * Sync interactive window size with the cairo surface before drawing.
 *
 * Dispatches to the /xw or /osx driver when the user may have resized the
 * window. Called from giza_get_paper_size and giza_set_viewport so paper-
 * size queries (e.g. splash plot_qvsz in setpage2) see current dimensions.
 */
void
_giza_prepare_interactive_draw (void)
{
  if (!Dev[id].deviceOpen || !Dev[id].isInteractive)
    return;

  switch (Dev[id].type)
    {
#ifdef _GIZA_HAS_XW
    case GIZA_DEVICE_XW:
      _giza_prepare_draw_xw ();
      break;
#endif
#ifdef _GIZA_HAS_OSXCOCOA
    case GIZA_DEVICE_OSXCOCOA:
      _giza_osxcocoa_prepare_draw ();
      break;
#endif
    default:
      break;
    }
}

/* global settings */
giza_settings_t Sets;
int id;
/* per-device settings */
giza_device_t Dev[GIZA_MAX_DEVICES];

/**
 * Device: giza_open_device
 *
 * Synopsis: Opens a new device to be drawn to. Must be called before
 * any drawing can take place.
 *
 * Input:
 *  -newDeviceName :- Specifies the name and type of device to be opened.
 *                    See below for details.
 *  -newPrefix     :- Specifies the default prefix to be used for file names.
 *
 * Return value:
 *  -<=0 :- an error has occurred
 *  -1   :- id of current device
 *          Note: this is the EXTERNAL device number, running from 1..Ndev
 *          The internal device numbers are array indices into the Dev[...]
 *          array and run from 0..Ndev-1
 *
 * Available devices:
 *  -?    :- User selects device
 *  -/xw  :- X-window, or without it a window that goes when the device is closed
 *  -/xserve, /gwm :- Window that stays open and has a name [requires giza-window]
 *  -/eps :- Encapsulated Postscript
 *  -/png :- Portable Network Graphics file
 *  -/mp4 :- Mpeg4 movie [requires ffmpeg support]
 *  -/svg :- Scalable Vector Graphics file
 *  -/pdf :- Portable Document Format
 *  -/vpdf :- Landscape Portable Document Format
 *  -/ps  :- PostScript
 *  -/vps :- Portrait PostScript
 *  -/cps, /vcps, /tpng, /vsvg :- as named by PGPLOT
 *
 *  The type may be abbreviated, in any case, and may be followed
 *  by "/append". The file name before it may be quoted.
 *
 *  With "/append" a PDF or SVG file in PGPLOT's page style is added to. The
 *  page has the size of the last one in the file, unless that is empty. What
 *  is drawn is put on that page when the device is closed. The first call to
 *  giza_change_page does not clear the page, and any later one clears it and
 *  does not start another page or file. If the file does not exist it is
 *  created. It is an error if it was not written by giza, or has no list of
 *  what is drawn for another reason. The old file stays as it is until there
 *  is a complete new one, and if nothing is drawn. Several programs can add to
 *  a file at the same time. Other devices ignore "/append", but for windows.
 *
 *  A window that stays open keeps what is in it, its size, and its colours 0
 *  and 1 when it is opened again. It is cleared when something is drawn, when
 *  the cursor is read, or by giza_change_page. With "/append" only the second
 *  call of that clears it, so that a program can add to the plot of another. A
 *  new size, which can only be set without "/append" or after that, clears it
 *  when something is drawn, or the cursor is read. The name before "/gwm" or
 *  "/xserve" is that of the window. A name or a number before "/xw" can only be
 *  that of the display that the program has, or of a window, and there is
 *  always a new one.
 *
 *  For hardcopy devices, the device type can also be recognised
 *  automatically by specifying the filename
 *  e.g: giza_open_device("plot.png","giza")
 *
 *  As in PGPLOT, a type that the name does not give is taken from the
 *  environment variable PGPLOT_TYPE, and a blank name stands for the device
 *  in PGPLOT_DEV, which is also the default when the user is asked.
 *
 *  A PostScript or PDF file has all pages and is written when the device is
 *  closed. If the program ends without closing it, there is no new file. An
 *  SVG, PNG or EPS file has one page and is written when that is complete.
 *  The files are in the directory in which the device was opened. A file
 *  that is there is only replaced if something has been drawn or the page
 *  has been erased. It is an error if the file cannot be written.
 *
 * See Also: giza_select_device, giza_get_device_id, giza_close_device, giza_query_device
 */
int
giza_open_device (const char *newDeviceName, const char *newPrefix)
{
  return giza_open_device_size (newDeviceName, newPrefix, 0., 0., 0);
}

/**
 * Device: giza_open_device_size
 *
 * Synopsis: Similar to giza_open_device, but allows one to specify the size of the device
 *
 * Input:
 *  -newDeviceName :- Specifies the type of device to be opened.
 *                    See below for details.
 *  -newPrefix     :- Specifies the default prefix to be used for file names.
 *  -width         :- Width for the newly opened device
 *  -height        :- Height for the newly opened device
 *  -units         :- Units in which the width/height of the device are specified
 *
 * Units:
 *  -GIZA_UNITS_DEVICE     :- device coords (i.e. pixels on bitmap devices, points on vector devices)
 *  -GIZA_UNITS_PIXELS     :- pixels
 *  -GIZA_UNITS_MM         :- mm
 *  -GIZA_UNITS_INCHES     :- inches
 *  Other values cause an error message and are treated as GIZA_UNITS_DEVICE
 *
 * See Also: giza_open_device
 */
int
giza_open_device_size (const char *newDeviceName, const char *newPrefix, double width, double height, int units)
{
  _giza_init_all_devices_once ();

  if( !newDeviceName ) {
      _giza_error("giza_open_device", "(nullptr devicename)");
      return -1;
  }

  /* only the program can ask for a question, and not PGPLOT_DEV */
  const int ask = newDeviceName[0] == '?';

  if( _giza_is_blank (newDeviceName) )
      newDeviceName = _giza_environment ("PGPLOT_DEV");
  if( !newDeviceName ) {
      _giza_error("giza_open_device", "empty device name");
      return -1;
  }

  /* request to open a new device.
   * see if we can find an unused entry in our list of devices */
  const int newId = _giza_find_free_device ("giza_open_device");

  if( newId<0 )
      return -1;

  /* Some general initialisation.
   * Everything was already zeroed out + type was already == GIZA_DEVICE_IV */

  /* Change the "current device id" to the newly allocated device
   * such that routines can initialize it properly.
   * Note that if something fails we have to put back the
   * previous current device id */
  const int prevId = id;

  if (_giza_new_colours (newId) != 0)
    return -1;
  id = newId;

  _giza_forget_write_error ();
  _giza_init();

  _giza_set_prefix( newPrefix!=0 ? newPrefix : GIZA_DEFAULT_PREFIX );

  Dev[id].number_format = GIZA_NUMBER_FORMAT_AUTO;

  /* Determine which type of device to open */
  giza_device_spec_t spec;
  if (ask)
    {
      _giza_prompt_for_device (&spec);
    }
  else
    {
      const int status = _giza_parse_device (newDeviceName, &spec);
      if (status != 0)
        _giza_report_device_error ("giza_open_device", newDeviceName, status);
    }

  /* Drivers add their own extensions, so one which gave the type is kept
   * apart from the name that file names are made from. A name that was refused
   * is not used, and can be too long. */
  if (spec.extension > 0)
    {
      const int stem_length = (int) strlen (spec.file) - spec.extension;

      /* an extension on its own leaves the default name in place */
      if (stem_length > 0)
        snprintf (Dev[id].extension, sizeof (Dev[id].extension), "%s",
                  spec.file + stem_length);
      spec.file[stem_length] = '\0';
    }
  if (spec.kind && spec.file[0] != '\0')
    _giza_set_prefix (spec.file);
  Dev[id].named = spec.file[0] != '\0';
  Dev[id].kind = spec.kind;
  Dev[id].append = spec.append;
  Dev[id].type = spec.kind ? spec.kind->type : GIZA_DEVICE_IV;

  /* Determine which driver is required */
  int success;

  switch (Dev[id].type)
    {
#ifdef _GIZA_HAS_XW
    case GIZA_DEVICE_XW:
      success = _giza_open_device_xw (width, height, units);
      break;
#endif

#ifdef _GIZA_HAS_OSXCOCOA
    case GIZA_DEVICE_OSXCOCOA:
      success = _giza_open_device_osxcocoa (width, height, units);
      break;
#endif

#ifdef _GIZA_HAS_SCREEN
    case GIZA_DEVICE_SCREEN:
      success = _giza_open_device_screen (width, height, units);
      break;
#endif

    case GIZA_DEVICE_MP4:
    case GIZA_DEVICE_PNG:
      success = _giza_open_device_png (width, height, units);
      break;
    case GIZA_DEVICE_PDF:
      success = _giza_open_device_pdf (width, height, units, 0);
      break;
    case GIZA_DEVICE_VPDF:
      success = _giza_open_device_pdf(width, height, units, 1);
      break;
    case GIZA_DEVICE_PS:
      success = _giza_open_device_ps (width, height, units, 0);
      break;
    case GIZA_DEVICE_VPS:
      success = _giza_open_device_ps (width, height, units, 1);
      break;
    case GIZA_DEVICE_SVG:
      success = _giza_open_device_svg (width, height, units, 0);
      break;
    case GIZA_DEVICE_VSVG:
      success = _giza_open_device_svg (width, height, units, 1);
      break;
    case GIZA_DEVICE_NULL:
      success = _giza_open_device_null (width, height, units);
      break;
#ifdef _GIZA_HAS_EPS
    case GIZA_DEVICE_EPS:
      success = _giza_open_device_eps (width, height, units, 0);
      break;
#endif
    case GIZA_DEVICE_IV:
    default:
      /* the reason has been reported */
      success = 666;
      break;
    }

  /* check that the surface was created */
  if (success!=0 || Dev[id].surface==0) {
      /* Let giza_close_device_unchecked() reset the contents of the
       * Dev[...] that we tried to initialize */
      _giza_close_device_unchecked ();
      /* And put back the old device */
      id = prevId;
      return -1;
  }
  /* bind the created surface to our Dev[id].context, unless its driver has */
  if (!Dev[id].context)
    Dev[id].context = cairo_create (Dev[id].surface);
  if (!Dev[id].context)
    {
      _giza_error ("giza_open_device", "Could not create cairo context.");
      /* call the unchecked close device function because this one
       * hasn't been fully constructed yet */
      _giza_close_device_unchecked();
      /* and put back previously active device */
      id = prevId;
      return -1;
    }

  /* Do the rest of the initialization.
   * These routines check for Dev[id].deviceOpen so we must set that */
  Dev[id].deviceOpen = 1;
  return _giza_complete_device_open (1);
}

/**
 * Shared tail of giza_open_device_size and giza_open_device_cairo.
 * draw_background is zero if no cairo context is bound yet.
 */
int
_giza_complete_device_open (int draw_background)
{
  const int defer_cairo = (Dev[id].type == GIZA_DEVICE_CAIRO && Dev[id].context == NULL);

  Dev[id].defaultBackgroundAlpha = 1.;
  Dev[id].motion_callback = NULL;

  giza_set_text_background (-1);
  giza_start_prompting ();
  _giza_init_subpanel ();
  _giza_init_arrow_style ();
  _giza_init_line_style ();

  if (!defer_cairo)
    _giza_init_colour_index ();

  if (draw_background)
    _giza_draw_new_background ();

  if (Dev[id].type == GIZA_DEVICE_CAIRO && Dev[id].context == NULL)
    Dev[id].cairo_deferred_init = 1;

  if (!defer_cairo)
    _giza_init_colour_table ();

  if (!defer_cairo)
    _giza_set_trans (GIZA_TRANS_IDEN);

  _giza_init_norm ();

  _giza_init_character_height ();

  if (!defer_cairo)
    _giza_init_font ();

  if (!defer_cairo)
    _giza_init_text_background ();

  _giza_init_window ();

  if (!defer_cairo)
    {
      giza_set_line_width (1);
      _giza_init_fill ();
      _giza_init_band_style ();
      _giza_init_save ();
      giza_set_clipping (1);
    }

  if (!defer_cairo)
    giza_set_viewport_default ();

  return id + 1;
}

/**
 * Device: giza_open_device_size_float
 *
 * Synopsis: Same functionality as giza_open_device_size but takes floats
 */
int
giza_open_device_size_float (const char *newDeviceName, const char *newPrefix, float width, float height, int units)
{
  return giza_open_device_size (newDeviceName, newPrefix, (double) width, (double) height, units);
}

/**
 * For internal book-keeping
 * To the outside world, the device ids run from 1->Ndevices
 * whereas within giza the referencing (id) is from 0->Ndevices-1
 */
int _giza_get_internal_id(int devid)
{
  return devid - 1;
}

/**
 * Device: giza_get_device_id
 *
 * Synopsis: Returns the (external) id of the currently selected device
 *
 * Output:
 *  -devid, as returned by giza_open_device, or 0 if that device has been closed
 *
 * See Also: giza_open_device, giza_select_device
 */
void
giza_get_device_id (int *devid)
{
  *devid = id >= 0 && id < GIZA_MAX_DEVICES && Dev[id].deviceOpen ? id + 1 : 0;
}

/**
 * Device: giza_select_device
 *
 * Synopsis: Select between the currently open devices
 *
 * Input:
 *  -devid :- device id, as returned by giza_open_device
 *
 * See Also: giza_get_device_id, giza_open_device
 */
void
giza_select_device (int devid)
{
    /* attempt to map external device id to internal id */
    int tmpid = _giza_get_internal_id(devid);

    if( tmpid<0 || tmpid>=GIZA_MAX_DEVICES ) {
        _giza_error ("giza_select_device", "Invalid device number %d selected", devid);
        return;
    }
    /* need to check if device is open */
    if (!Dev[tmpid].deviceOpen) {
        _giza_error ("giza_select_device", "Invalid/closed device %d selected", devid);
        return;
    }
    /* The device can be selected */
    id = tmpid;
}

/**
 * Device: giza_flush_device
 *
 * Synopsis: Flushes the currently open device. Every routine that draws ends
 * with this, so the device counts as drawn on.
 */
void
giza_flush_device (void)
{
  if (!_giza_check_device_open ("giza_flush_device"))
    return;

  Dev[id].drawn = 1;
  Dev[id].marked = 1;
  _giza_flush_surface ();
}

/**
 * Flushes the current device, whether it has been drawn on or not
 */
void
_giza_flush_surface (void)
{
  if (!Dev[id].buf) /* do not flush if buffering is on */
    {
     switch (Dev[id].type)
       {
#ifdef _GIZA_HAS_XW
       case GIZA_DEVICE_XW:
         _giza_flush_device_xw ();
         break;
#endif
#ifdef _GIZA_HAS_OSXCOCOA
      case GIZA_DEVICE_OSXCOCOA:
        _giza_flush_device_osxcocoa ();
        return;
#endif
#ifdef _GIZA_HAS_SCREEN
       case GIZA_DEVICE_SCREEN:
         _giza_flush_device_screen ();
         return;
#endif
       default:
         if (!Dev[id].surface)
           {
             _giza_error ("giza_flush_device", "No device open, cannot flush");
             return;
           } else {
             cairo_surface_flush(Dev[id].surface);
           }
         return;
       }
    }
  return;
}

/**
 * Places the viewport and the window that are set in the panel that _giza_advance_panel has gone
 * to, as pgvw.f. pgpage.f looks at the size of a window only for a new page, and a new surface
 * for that would lose the other panels, so this does not use giza_set_panel. Without a context
 * there is nothing to clip, and giza_set_cairo_context places the window in the panel later. It
 * clips only the first context of a device to the viewport.
 */
static void
_giza_enter_panel (void)
{
  if (Dev[id].context != NULL)
    _giza_apply_viewport ();
}

/**
 * Device: giza_change_page
 *
 * Synopsis: Advances the currently open device to the next page, and redraws
 * the background. If no other actions have been performed since the device was
 * opened or the last call to giza_change_page the call is ignored.
 *
 * If giza_subpanel has divided the page, this goes on to the next panel, and to the
 * next page only after the last panel. The viewport and the window stay as they are
 * set, and are in the new panel.
 *
 * See Also: giza_subpanel, giza_set_panel
 */
void
giza_change_page (void)
{
  const int is_first = !Dev[id].started;
  const int has_panels = Dev[id].nx > 1 || Dev[id].ny > 1;
  giza_kept_t kept;

  if (Dev[id].deviceOpen)
    Dev[id].started = 1;

  /* If sub-panels are used, just change panel if we are not in the last panel. The viewport and
   * the window that are set are in the new panel at once, as in pgpage.f. */
  if (has_panels) {
     int newpage;
     _giza_advance_panel(&newpage);
     if (!newpage) {
        /* the next new page is a clear one also if the device adds to its file */
        if (Dev[id].page.adds)
          Dev[id].page.advanced = 1;
        _giza_enter_panel ();
        return;
     }
  }

  /* the first page of a device that adds to its file is the last one in that, and in a window
   * it is what is there */
  if (Dev[id].page.adds && !Dev[id].page.advanced)
    {
      Dev[id].page.advanced = 1;
      giza_set_panel (1, 1); /* also calls set_viewport */
      return;
    }

   /* allow resizing of the device if nothing has been drawn. A window of the window program can
    * have a page of another program. */
  if (!Dev[id].drawn && !Dev[id].resize && !Dev[id].page.adds && !Dev[id].screen
      && !(Dev[id].paint_page && _giza_page_is_drawn ())) {

    /* the page is not a new one, but the panel is */
    if (has_panels)
      _giza_enter_panel ();

    /* if nothing has changed, safe to redraw/reset the background colour */
    if (Dev[id].type != GIZA_DEVICE_CAIRO || Dev[id].context != NULL)
      _giza_draw_new_background ();

    /* do nothing */
    return;
  }

  if (!_giza_check_device_ready ("giza_change_page"))
    return;

  /* PGPLOT keeps a flag per device ("pgplot.inc", "PGADVS(PGMAXD)"
   * (PGMAXD = maximum number of PGPLOT devices open at the same time)
   * to be able to skip asking for the first page. This flag is set
   * in PGOPEN and cleared in PGPAGE
   */
  if (Dev[id].prompting && Dev[id].isInteractive && !Dev[id].firstPage
      && !(Dev[id].screen && is_first))
    {
#ifdef _GIZA_HAS_SCREEN
      if (Dev[id].screen)
        _giza_flush_device_screen ();
#endif
      _giza_newpage_prompt();
    }
  /* OK skipped the first 'ask' */
  Dev[id].firstPage = 0;

  /* the settings (line style, width, colour index etc.) are kept, and set
   * again on the context of the new page */
  _giza_get_kept (&kept);

  switch (Dev[id].type)
    {
#ifdef _GIZA_HAS_XW
    case GIZA_DEVICE_XW:
      _giza_change_page_xw ();
      break;
#endif
#ifdef _GIZA_HAS_OSXCOCOA
    case GIZA_DEVICE_OSXCOCOA:
      _giza_change_page_osxcocoa ();
      break;
#endif
#ifdef _GIZA_HAS_SCREEN
    case GIZA_DEVICE_SCREEN:
      _giza_change_page_screen ();
      break;
#endif
    case GIZA_DEVICE_MP4:
    case GIZA_DEVICE_PNG:
      _giza_change_page_png ();
      break;
    case GIZA_DEVICE_SVG:
    case GIZA_DEVICE_VSVG:
      _giza_change_page_svg ();
      break;
    case GIZA_DEVICE_PDF:
    case GIZA_DEVICE_VPDF:
      _giza_change_page_pdf ();
      break;
    case GIZA_DEVICE_PS:
    case GIZA_DEVICE_VPS:
      _giza_change_page_ps ();
      break;
    case GIZA_DEVICE_NULL:
      _giza_change_page_null ();
      break;
    case GIZA_DEVICE_CAIRO:
      _giza_change_page_cairo ();
      break;
#ifdef _GIZA_HAS_EPS
    case GIZA_DEVICE_EPS:
      _giza_change_page_eps ();
      break;
#endif
    default:
      _giza_error ("giza_change_page", "No device open");
      return;
    }

  if (Dev[id].page.adds)
    Dev[id].page.cleared = 1;

  /* Only increase pagenumber if there was content */
  if (Dev[id].drawn)
      Dev[id].pgNum++;

  /* Reset stuff */
  giza_set_panel(1,1); /* also calls set_viewport */
  /*giza_set_viewport (Dev[id].VP.xmin,Dev[id].VP.xmax,
                     Dev[id].VP.ymin, Dev[id].VP.ymax);*/
  giza_set_window (Dev[id].Win.xmin, Dev[id].Win.xmax,
                   Dev[id].Win.ymin, Dev[id].Win.ymax);

  _giza_set_kept (&kept);

  Dev[id].drawn = 1;
  Dev[id].resize = 0;
  _giza_draw_new_background ();
  _giza_flush_surface ();
  return;
}

/**
 * Device: giza_close_devices
 *
 * Synopsis: Close all open devices (to be called from PGEND())
 */
void
giza_close_devices (void)
{
  for(id = 0; id<GIZA_MAX_DEVICES; id++)
      if( Dev[id].deviceOpen )
          giza_close_device ();
  id = 0;
  /* force-unload the font cache */
  _giza_unload_font_cache ();
}

/**
 * Device: giza_close_device
 *
 * Synopsis: Closes the currently open device. Should always be called before exiting your program
 * as it frees associated memory.
 */
void
giza_close_device (void)
{
  if (!_giza_check_device_open ("giza_close_device"))
    return;

  _giza_close_files_left ();
#ifdef _GIZA_HAS_SCREEN
  if (Dev[id].screen)
    _giza_flush_last_page_screen ();
#endif
  /* as in pgclos.f, there is no question if the window stays */
  if (Dev[id].prompting && Dev[id].isInteractive && !(Dev[id].kind && Dev[id].kind->lasting))
    {
      cairo_surface_finish (Dev[id].surface);
      _giza_newpage_prompt();
    }
  /* we've done our sanity checks so clean up! */
  _giza_close_device_unchecked();

  /* if no open devices remain, force-unload the font cache.
   * it will be rebuilt as soon as new devices will be opened */
  unsigned int nOpen = 0;
  giza_device_t* p;
  for(p=&Dev[0]; p<&Dev[GIZA_MAX_DEVICES]; p++)
      if( p->deviceOpen )
          nOpen++;
  if( nOpen==0 )
    _giza_unload_font_cache ();
}


/**
 * In order to be able to share the cleaning-up code between
 * giza_close_device() and giza_open_device_size() [when something fails
 * during the construction of a new device] the actual cleaning up code
 * is put in this internal function.
 *
 * A window is finished first, as that can wait for the window program without limit, and
 * some programs let the user leave a wait: the handler of a signal jumps out of it. After that
 * the device is whole and still open. Then it counts as closed before anything of it is
 * destroyed, so that a jump never leaves a part of it to be used or destroyed again.
 *
 * This function deletes the context and calls a type-specific close routine
 * to delete the surface. Some other resources (e.g. font) are released as
 * well. After that the contents of Dev[id] are returned to a known, default
 * state: all zeroes and .type set to GIZA_DEVICE_IV.
 *
 * giza_close_device() can do its sanity checks as it is an API function and
 * then call the _unchecked() version to do the heavy lifting;
 * giza_open_device_size() can call this one directly as it knows it doesn't
 * have to do any sanity checks.
 */
void
_giza_close_device_unchecked (void) {
  cairo_t *context;

#ifdef _GIZA_HAS_SCREEN
  if (Dev[id].screen)
    _giza_finish_device_screen ();
#endif
  /* the colours of a device that could not be opened were never in use */
  if (Dev[id].deviceOpen)
    _giza_keep_colours ();
  Dev[id].deviceOpen = 0;

  /* restore caller cairo state if still bound */
  if (Dev[id].type == GIZA_DEVICE_CAIRO && Dev[id].cairo_context_bound && Dev[id].context)
    {
      cairo_restore (Dev[id].context);
      Dev[id].cairo_context_bound = 0;
    }

  /* destroy the cairo context unless caller-owned; a jump out of that leaves none */
  context = Dev[id].context;
  Dev[id].context = NULL;
  if (context && !Dev[id].external_cairo)
      cairo_destroy(context);

  if (Dev[id].external_cairo)
    _giza_unbind_cairo_context ();

  switch (Dev[id].type)
    {
#ifdef _GIZA_HAS_XW
    case GIZA_DEVICE_XW:
      _giza_close_device_xw ();
      break;
#endif
#ifdef _GIZA_HAS_OSXCOCOA
    case GIZA_DEVICE_OSXCOCOA:
      _giza_close_device_osxcocoa ();
      break;
#endif
#ifdef _GIZA_HAS_SCREEN
    case GIZA_DEVICE_SCREEN:
      _giza_close_device_screen ();
      break;
#endif
    case GIZA_DEVICE_MP4:
      _giza_close_device_mp4(1);
      break;
    case GIZA_DEVICE_PNG:
      _giza_close_device_png(1);
      break;
    case GIZA_DEVICE_SVG:
    case GIZA_DEVICE_VSVG:
      _giza_close_device_svg ();
      break;
    case GIZA_DEVICE_PDF:
    case GIZA_DEVICE_VPDF:
      _giza_close_device_pdf ();
      break;
    case GIZA_DEVICE_PS:
    case GIZA_DEVICE_VPS:
      _giza_close_device_ps ();
      break;
    case GIZA_DEVICE_NULL:
      _giza_close_device_null ();
      break;
    case GIZA_DEVICE_CAIRO:
      _giza_close_device_cairo ();
      break;
#ifdef _GIZA_HAS_EPS
    case GIZA_DEVICE_EPS:
      _giza_close_device_eps ();
      break;
#endif
    default:
      /* unrecognized device type => don't do anything but finish other cleanup*/
       break;
    }

  /* Destroy the font */
  _giza_free_font ();
  _giza_free_colours ();
  free (Dev[id].directory);

  /* Return device struct contents to known empty state */
  _giza_init_device_struct( &Dev[id] );
}

/**
 * Resets the contents of a giza_device_t to a known state:
 * the whole struct is zeroed out, .type is set to GIZA_DEVICE_IV and
 * .page.line_unit_mm to its value in Giza's style.
 *
 * Note: this approach was chosen over having a static/const/global
 * giza_device_t using a compond struct initializer like this:
 *    static const giza_device_t prototype = { .type = GIZA_DEVICE_IV };
 * since the opinions differ a bit on exactly which C standard does exactly
 * what with members that are not named in the initializer list.
 * See https://stackoverflow.com/questions/330793/how-to-initialize-a-struct-in-accordance-with-c-programming-language-standards
 *
 * Input:
 *  -ptrDev :- a pointer to a giza_device_t
 */
void
_giza_init_device_struct(giza_device_t* ptrDev) {
    memset(ptrDev, 0x0, sizeof(giza_device_t));
    ptrDev->type = GIZA_DEVICE_IV;
    ptrDev->page.line_unit_mm = GIZA_LINE_UNIT_MM;
}

/* The type of the current device, which for a window of the window program is one of several */
static int
_giza_current_type (char *type, int size)
{
  char name[GIZA_DEVLIST_TYPE];

  if (!Dev[id].screen)
    return _giza_int_to_device (Dev[id].type, type, size);
  _giza_lowercase (Dev[id].kind->name, name);
  snprintf (type, (size_t) size, "/%s", name);
  return 0;
}

#ifdef _GIZA_HAS_SCREEN
/* Writes a number that a program is to read, with a point also where the user's language has a
 * comma, which separates two numbers in Fortran */
static void
_giza_write_number (char *text, size_t size, double number)
{
  const char *mark = localeconv ()->decimal_point;
  char *found;

  snprintf (text, size, "%.9g", number);
  found = strstr (text, mark);
  if (found)
    {
      const char *rest = found + strlen (mark);

      *found = '.';
      memmove (found + 1, rest, strlen (rest) + 1);
    }
}
#endif

/* The pixels that the page of the current device covers on the screen, or the size in inches of a
 * page that would fill its window. Returns nonzero if it has no window, or if that cannot say it. */
static int
_giza_query_screen (int is_window, char *text, size_t size)
{
#ifdef _GIZA_HAS_SCREEN
  int width, height;
  double window_width, window_height;

  if (Dev[id].deviceOpen && Dev[id].screen
      && _giza_measure_screen (&width, &height, &window_width, &window_height) == 0)
    {
      if (is_window)
        {
          char across[40], down[40];

          _giza_write_number (across, sizeof (across), window_width);
          _giza_write_number (down, sizeof (down), window_height);
          snprintf (text, size, "%s %s", across, down);
        }
      else
        snprintf (text, size, "%d %d", width, height);
      return 0;
    }
#else
  (void) is_window;
  (void) size;
#endif
  text[0] = '\0';
  return 1;
}

/**
 * Device: giza_query_device
 *
 * Synopsis: Queries various things about the current device.
 *
 * Input:
 *  -querytype :- a string containing the query type
 *  -rlen      :- integer containing the length of the return buffer
 *
 * Output:
 *  -returnval :- string with result of query
 *
 * The following query types are possible:
 *  "state"    :- returns whether or not a device is open (returns "OPEN" or "CLOSED")
 *  "device"   :- returns device name for current device (e.g. giza.png)
 *  "type"     :- returns device type of the current device (e.g. /png,/xw)
 *  "dev/type" :- returns device name and type for current device (e.g. giza.png/png)
 *  "file"     :- returns filename if device is non-interactive, or the name of a window
 *                that stays open
 *  "user"     :- returns current username, or nothing if the system has none
 *  "cursor"   :- returns whether or not device has a cursor (returns "YES" or "NO")
 *  "hardcopy" :- returns whether device is a hardcopy device (returns "YES" or "NO")
 *  "pgplot type" :- returns PGPLOT's name for the device type (e.g. PNG,VCPS)
 *  "pgplot dev/type" :- returns device name and PGPLOT's type, in the form
 *                       of PGPLOT's grqdt.f (e.g. "dir/x.ps"/VCPS, quoted)
 *  "write error" :- returns the name of the first file that could not be written, or
 *                   of the window that something could not be drawn in, and the
 *                   reason (e.g. giza.png: No space left on device), or nothing if
 *                   there is none. Ask after closing the device, as that is when
 *                   files are completed, and before opening another one.
 *  "spare colors" :- returns three numbers (e.g. 272 275 335), the first and last of the
 *                    colour indices above those of images, and between them the first one
 *                    whose colour has not been set since the device was opened, which is
 *                    one more than the last if all have; or nothing if no device is open
 *  "page pixels" :- returns two numbers (e.g. 1560 1024), the width and the height in
 *                   pixels of the screen that the page covers in its window now. The user
 *                   can change them at any time, and there can be more than one pixel to a
 *                   unit of the page. An image does not need more elements than that.
 *  "window size" :- returns two numbers (e.g. 18.3529412 10.5882353), the width and the
 *                   height in inches of a page that would fill the window as it is now,
 *                   with a decimal point in all languages.
 *                   After giza_set_paper_size with them the next page has the shape of the
 *                   window, which keeps its size.
 *                   Both ask the window program (/GWM, /XSERVE, and /XWINDOW if that
 *                   belongs to it), and return nothing for other devices, for a window that
 *                   the user has closed, and if that program does not run any more. PGQINF
 *                   returns a question mark then. This changes nothing in the window.
 *
 */
int
giza_query_device (const char *querytype, char *returnval, int* rlen)
{
  int       ierr = 0;
  char      devType[12];
  char      name[GIZA_MAX_DEVSTRING + GIZA_MAX_EXTENSION];
  const int max_chars = *rlen - 1;

  if (max_chars<=0)
    {
        _giza_warning("giza_query_device", "destination string says it has %d characters available querying %s", max_chars, querytype);
        return 1;
    }
  snprintf (name, sizeof (name), "%s%s", Dev[id].prefix, Dev[id].extension);

  /* Query device type */
  if (!strcasecmp(querytype,"type"))
     {
       if (!_giza_current_type (returnval, max_chars))
         {
           ierr = 1;
         }
     }
  /* Query the name of the device type */
  else if (!strcasecmp(querytype,"pgplot type"))
    {
      strncpy(returnval, Dev[id].kind ? Dev[id].kind->name : "", max_chars);
      ierr = !Dev[id].kind;
    }
  /* Query current device and PGPLOT type, as grqdt.f */
  else if (!strcasecmp(querytype,"pgplot dev/type"))
    {
      const char *quote = strchr (name, '/') ? "\"" : "";

      if (Dev[id].kind)
        snprintf (returnval, (size_t) max_chars + 1, "%s%s%s/%s",
                  quote, name, quote, Dev[id].kind->name);
      else
        {
          strncpy (returnval, name, max_chars);
          ierr = 1;
        }
    }
  /* Query whether or not device has cursor */
  else if (!strcasecmp(querytype,"cursor"))
    {
      strncpy(returnval, Dev[id].isInteractive ? "YES" : "NO", max_chars);
    }
  /* Query whether or not device is hard copy or not */
  else if (!strcasecmp(querytype,"hardcopy"))
    {
      strncpy(returnval, Dev[id].isInteractive ? "NO" : "YES", max_chars);
    }
  /* Query whether or not device is open or not */
  else if (!strcasecmp(querytype,"state"))
    {
      strncpy(returnval, Dev[id].deviceOpen ? "OPEN" : "CLOSED", max_chars);
    }
  /* Query current user */
  else if (!strcasecmp(querytype,"user"))
    {
       /* a program without a terminal may have none */
       const char *user = getlogin();

       strncpy(returnval, user ? user : "", max_chars);
    }
  /* Query current device name */
  else if (!strcasecmp(querytype,"device"))
    {
       strncpy(returnval,name,max_chars);
    }
  /* Query current device/type */
  else if (!strcasecmp(querytype,"dev/type"))
    {
       strncpy(returnval,name,max_chars);
       returnval[max_chars] = '\0';
       if (!_giza_current_type (devType, sizeof (devType)))
         {
           /* Append the whole type, e.g. "/png" or "/vpdf", using only
              the space the caller left after the device name. */
           size_t used = strlen(returnval);
           size_t room = (size_t) max_chars - used;

           ierr = 1;
           if (room > 0)
             snprintf(returnval + used, room + 1, "%s", devType);
         }
    }
  /* Query current filename (as entered by user) */
  else if (!strcasecmp(querytype,"file"))
    {
       if (!Dev[id].isInteractive || (Dev[id].screen && name[0] != '\0'))
         {
           strncpy(returnval,name,max_chars);
         }
       else
         {
           strncpy(returnval, " ", max_chars);
         }
    }
  /* Query whether a file could not be written, which needs no open device */
  else if (!strcasecmp(querytype,"write error"))
    {
       strncpy(returnval, _giza_get_write_error (), max_chars);
    }
  /* Query the spare colour indices */
  else if (!strcasecmp(querytype,"spare colors"))
    {
       returnval[0] = '\0';
       if (Dev[id].deviceOpen)
         snprintf (returnval, (size_t) max_chars + 1, "%d %d %d", GIZA_FIRST_SPARE_COLOUR,
                   _giza_next_spare_colour (), GIZA_COLOUR_INDEX_LAST);
       else
         ierr = 1;
    }
  /* Query the size on the screen */
  else if (!strcasecmp(querytype,"page pixels"))
    {
       ierr = _giza_query_screen (0, returnval, (size_t) max_chars + 1);
    }
  else if (!strcasecmp(querytype,"window size"))
    {
       ierr = _giza_query_screen (1, returnval, (size_t) max_chars + 1);
    }
  returnval[max_chars] = '\0'; /* make sure string is null-terminated */
  return ierr;
}

/**
 * The time in the form of PGPLOT's grdate.c, as in 17-Feb-1986 10:04, in all languages
 */
void
_giza_format_time (char *text, int size)
{
  static const char *const months[] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
  };
  const time_t now = time (NULL);
  const struct tm *local = localtime (&now);

  text[0] = '\0';
  if (local)
    snprintf (text, (size_t) size, "%2d-%s-%04d %02d:%02d", local->tm_mday, months[local->tm_mon],
              local->tm_year + 1900, local->tm_hour, local->tm_min);
}

/**
 * PGQINF: the value of an item, which can be in upper or lower case. As in pgqinf.f that is
 * a question mark if the item is not known, or if it is one of a device and none is open,
 * and a blank if there is nothing to say.
 *
 * Input:
 *  -size :- the number of characters that there is room for in value, with the one that
 *           ends it
 */
void
_giza_query_pgplot (const char *item, char *value, int size)
{
  static const char *const of_device[] = {
    "DEVICE", "FILE", "TYPE", "DEV/TYPE", "HARDCOPY", "TERMINAL", "CURSOR", "SCROLL"
  };
  const char *text = "?";
  char found[2 * GIZA_MAX_DEVSTRING + 40], query[40];
  int i, length = sizeof (found);

  if (size < 1)
    return;

  /* Giza's own items, which can be asked for without a device */
  if (!strcasecmp (item, "WRITE ERROR") || !strcasecmp (item, "SPARE COLORS"))
    {
      value[0] = '\0';
      giza_query_device (item, value, &size);
      return;
    }

  found[0] = '\0';
  if (!strcasecmp (item, "VERSION"))
    text = "giza-" GIZA_VERSION_STRING;
  else if (!strcasecmp (item, "NOW"))
    {
      _giza_format_time (found, sizeof (found));
      text = found;
    }
  else if (!strcasecmp (item, "USER") || !strcasecmp (item, "STATE"))
    {
      giza_query_device (item, found, &length);
      text = found;
    }
  else if (!strcasecmp (item, "PAGE PIXELS") || !strcasecmp (item, "WINDOW SIZE"))
    {
      if (giza_query_device (item, found, &length) == 0)
        text = found;
    }
  else if (id >= 0 && id < GIZA_MAX_DEVICES && Dev[id].deviceOpen)
    for (i = 0; i < (int) (sizeof (of_device) / sizeof (of_device[0])); i++)
      if (!strcasecmp (item, of_device[i]))
        {
          /* no device is the terminal of the program, or can scroll by itself */
          if (!strcmp (of_device[i], "TERMINAL") || !strcmp (of_device[i], "SCROLL"))
            text = "NO";
          else
            {
              /* the types have the names of PGPLOT */
              snprintf (query, sizeof (query), "%s%s",
                        strstr (of_device[i], "TYPE") ? "pgplot " : "", of_device[i]);
              giza_query_device (query, found, &length);
              text = found;
            }
        }

  snprintf (value, (size_t) size, "%s", text[0] == '\0' ? " " : text);
}

/**
 * Device: giza_set_motion_callback
 *
 * Synopsis: set a callback function to be called
 *           during cursor movement (e.g. to print things).
 *           Function should be of the form
 *           void func(double *x, double *y)
 *
 *           It is not called for a window that stays open (/XSERVE and /GWM), or for /XWINDOW
 *           if that belongs to giza-window, as the cursor moves in another program then.
 *
 * Input:
 *  -func  :- The subroutine to be called
 *
 * See Also: giza_end_motion_callback
 *
 */
int
giza_set_motion_callback (void (*func)(double *x, double *y, int *mode))
{
  if (!_giza_check_device_open ("giza_set_motion_callback"))
    return 1;

  /* assign the motion pointer callback */
  Dev[id].motion_callback = func;

  return 0;
}

/**
 * Device: giza_end_motion_callback
 *
 * Synopsis: Free the motion callback pointer
 *
 * See Also: giza_set_motion_callback
 *
 */
int
giza_end_motion_callback (void)
{
  if (!_giza_check_device_open ("giza_end_motion_callback"))
    return 1;

  if (Dev[id].motion_callback != NULL)
     {
       Dev[id].motion_callback = NULL;
       return 0;
     }
  else
     {
       return 1; /* return error if already null */
     }

}

/**
 * Returns the cursor position and key press after a key press.
 *
 * Input:
 *  -mode :- Sets the type of band to be used.
 *  -moveCurs :- if 1 the cursor is moved to (x, y), or by the X11 device to the anchor point.
 *               if 0 the cursor is not moved.
 *  -xanc :- the x-coord of the anchor point (world coord).
 *  -yanc :- the y-coord of the anchor point (world coord).
 *  -x  :- Gets set to the x world coord of the cursor.
 *  -y  :- Gets set to the y world coord of the cursor.
 *  -ch :- Gets set to the character pressed.
 *
 * Return value:
 *  -1 :- If the device has no cursor, or the user has closed the window
 *  -0 :- If the call was successful
 *
 * Modes:
 *  -0 :- No band is drawn.
 */
int
_giza_get_key_press (int mode, int moveCurs, int nanc, const double *xanch, const double *yanch, double *x, double *y, char *ch)
{
  if (!_giza_check_device_open ("_giza_get_key_press"))
    return 1;

  switch (Dev[id].type)
    {
    case GIZA_DEVICE_NULL:
    case GIZA_DEVICE_PDF:
    case GIZA_DEVICE_VPDF:
    case GIZA_DEVICE_PNG:
    case GIZA_DEVICE_SVG:
    case GIZA_DEVICE_VSVG:
    case GIZA_DEVICE_PS:
    case GIZA_DEVICE_VPS:
      _giza_warning ("giza_get_key_press", "Current device does not support a cursor");
      return 1;
#ifdef _GIZA_HAS_SCREEN
    case GIZA_DEVICE_SCREEN:
      return _giza_get_key_press_screen (mode, moveCurs, nanc, xanch, yanch, x, y, ch);
#endif
#ifdef _GIZA_HAS_XW
    case GIZA_DEVICE_XW:
      _giza_get_key_press_xw (mode, moveCurs, nanc, xanch, yanch, x, y, ch);
      return 0;
#endif

#ifdef _GIZA_HAS_OSXCOCOA
    case GIZA_DEVICE_OSXCOCOA:
      _giza_init_band (mode);
      _giza_get_key_press_osxcocoa (mode, moveCurs, nanc, xanch, yanch, x, y, ch);
      _giza_destroy_band (mode);
      return 0;
#endif


    case GIZA_DEVICE_IV:
    default:
      _giza_error ("giza_get_key_press", "Unknown device");
      return 1;
    }
}

/**
 * An internal function that the integer representation back to the device string
 */
int
_giza_int_to_device (int numDevice, char *DeviceName, int rval)
{

 int       ierr = 0;
 const int max_chars = rval - 1;
 switch (numDevice)
    {
    case GIZA_DEVICE_NULL:
      strncpy(DeviceName,"/null",max_chars);
      break;
    case GIZA_DEVICE_PDF:
      strncpy(DeviceName,"/pdf",max_chars);
      break;
    case GIZA_DEVICE_VPDF:
      strncpy(DeviceName,"/vpdf",max_chars);
      break;
    case GIZA_DEVICE_PNG:
      strncpy(DeviceName,"/png",max_chars);
      break;
    case GIZA_DEVICE_MP4:
      strncpy(DeviceName, "/mp4", max_chars);
      break;
    case GIZA_DEVICE_SVG:
      strncpy(DeviceName, "/svg", max_chars);
      break;
    case GIZA_DEVICE_VSVG:
      strncpy(DeviceName, "/vsvg", max_chars);
      break;
    case GIZA_DEVICE_PS:
      strncpy(DeviceName,"/ps",max_chars);
      break;
    case GIZA_DEVICE_VPS:
      strncpy(DeviceName,"/vps",max_chars);
      break;
#ifdef _GIZA_HAS_XW
    case GIZA_DEVICE_XW:
      strncpy(DeviceName,"/xw",max_chars);
      break;
#endif
#ifdef _GIZA_HAS_OSXCOCOA
    case GIZA_DEVICE_OSXCOCOA:
      strncpy(DeviceName,"/osx",max_chars);
      break;
#endif
#ifdef _GIZA_HAS_SCREEN
    case GIZA_DEVICE_SCREEN:
      strncpy(DeviceName,"/xwindow",max_chars);
      break;
#endif
#ifdef _GIZA_HAS_EPS
    case GIZA_DEVICE_EPS:
      strncpy(DeviceName,"/eps",max_chars);
      break;
#endif
    default:
    /* Do not print an error here as this is an internal routine:
       Instead, make sure the error is handled in the calling routine */
      strncpy(DeviceName," ",max_chars);
      ierr = 1;
    }
    DeviceName[max_chars] = '\0'; /* make sure string is null-terminated */
    return ierr;
}

/**
 * Prints a list of currently available devices to stdout
 */
void
giza_print_device_list (void)
{
   _giza_display_devices();
}

/**
 * Initialises the normalised device coords matrix.
 */
void
_giza_init_norm (void)
{
  if (!_giza_check_device_open ("_giza_init_norm"))
    return;

  double xx,yy,x0,y0;

  switch (Dev[id].type)
    {
#ifdef _GIZA_HAS_XW
    /*
     *  X-Windows device is different because it has additional margins around the giza window
     *  (this should in principle be for *all* interactive devices...)
     */
    case GIZA_DEVICE_XW:
      _giza_init_norm_xw ();
      break;
#endif
#ifdef _GIZA_HAS_OSXCOCOA
    case GIZA_DEVICE_OSXCOCOA:
      _giza_init_norm_osxcocoa ();
      break;
#endif
    default:
    /*
     * The cairo transformations are:
     *
     * x' = xx*x + xy*y + x0
     * y' = yx*x + yy*y + y0
     *
     * where the call to matrix is (&mat,xx,yx,xy,yy,x0,y0)
     *
     * but note that y goes from 0 (top) to 1 (bottom) by default, so we reverse this.
     *
     * DJP: Here we can allow small margins in the transformation
     *      to normalised device coords to avoid clipping at the edge
     */

      xx = (double) Dev[id].width - 2.*GIZA_DEFAULT_MARGIN;
      yy = 2.*GIZA_DEFAULT_MARGIN - (double) Dev[id].height;
      x0 = GIZA_DEFAULT_MARGIN;
      y0 = (double) Dev[id].height - GIZA_DEFAULT_MARGIN;
      cairo_matrix_init (&(Dev[id].Win.normCoords), xx, 0, 0, yy, x0, y0);
      if (Dev[id].context)
        _giza_set_trans (GIZA_TRANS_NORM);
      break;
    }
}


/**
 * Expands clipping so that the whole surface can be drawn to.
 */
void
_giza_expand_clipping (void)
{
    if (!_giza_check_device_ready ("_giza_expand_clipping"))
    return;
  switch (Dev[id].type)
    {
#ifdef _GIZA_HAS_XW
    case GIZA_DEVICE_XW:
      _giza_expand_clipping_xw ();
      break;
#endif
#ifdef _GIZA_HAS_OSXCOCOA
    case GIZA_DEVICE_OSXCOCOA:
      _giza_expand_clipping_osxcocoa ();
      break;
#endif
    default:
      _giza_set_trans (GIZA_TRANS_IDEN);
      _giza_clip_reset ();
      _giza_clip_rectangle (0, 0, Dev[id].width, Dev[id].height);
      break;
    }
}

/**
 * Sets Dev[id].prefix, the name that file names are made from. One that is too
 * long loses its end.
 */
void
_giza_set_prefix (const char *prefix)
{
  if (strlen(prefix) >= sizeof(Dev[id].prefix))
     {
        _giza_error("giza_set_prefix","device name exceeds maximum string length");
     }
  snprintf (Dev[id].prefix, sizeof(Dev[id].prefix), "%s", prefix);
  _giza_trim(Dev[id].prefix);
}

/*
 * Creates the surfaces for drawing the band
 */
int
_giza_init_band (int mode)
{
  if (mode == 0) return 0;

  int success = 1;
  switch (Dev[id].type)
    {
#ifdef _GIZA_HAS_XW
      case GIZA_DEVICE_XW:
        success = _giza_init_band_xw ();
        break;
#endif

#ifdef _GIZA_HAS_OSXCOCOA
    case GIZA_DEVICE_OSXCOCOA:
      success = _giza_init_band_osxcocoa ();
      break;
#endif



      default:
        _giza_error ("_giza_init_band", "band not implemented for this device");
        break;
    }
  _giza_set_band_pen (Band.box);

  return success;
}

/**
 * Internal utility to convert a string to lowercase
 */
void _giza_lowercase(const char *string, char *lowerstring)
{
   int  i = 0;

   while ( string[i] )
   {
      lowerstring[i] = (char) tolower(string[i]);
      i++;
   }
   lowerstring[i] = '\0';
   return;
}


/**
 * Internal utility to remove the blanks at the end of a string,
 * which is modified
 */
void _giza_trim(char *str) {
   size_t len = strlen(str);

   while (len > 0 && isspace((unsigned char) str[len-1]))
      str[--len] = '\0';
}


/**
 * Internal utility to construct device filenames
 * given the prefix, the device extension and page number.
 * The extension has the case in which it was given, if it was.
 */
void _giza_get_filename_for_device (char *filename, char *prefix, int pgNum, char *extension,
                                    int lastpage)
{
  /* this stuff is instead of using strcasestr
   * (giza should not use non-standard extensions)
   */
  char lprefix[strlen(prefix) + 1];
  char lextens[strlen(extension) + 1];
  _giza_lowercase(prefix,lprefix);
  _giza_lowercase(extension,lextens);

  char *prefixtrim = prefix;
  char *ext = extension;
  _giza_trim(prefixtrim);
  _giza_trim(ext);

  /* the frames of a movie have another one than the movie */
  const int is_removed = strcasecmp (Dev[id].extension, ext) == 0;
  if (is_removed)
    ext = Dev[id].extension;

  if (is_removed || !strstr(lprefix,lextens)) {
  /* Add the device extension if it was removed from the prefix string, or that
   * does not already contain it */
     if (pgNum == 0 && lastpage != 0) {
        snprintf (filename, 4096, "%s%s", prefixtrim, ext);
     } else {
        snprintf (filename, 4096, "%s_%04d%s", prefixtrim, pgNum, ext);
     }
  } else {
  /* Do not add the device extension if the prefix already contains it  */
     if (pgNum == 0 && lastpage != 0) {
        snprintf (filename, 4096, "%s", prefixtrim);
     } else {
        /*
         * Here we need a number, but it should come BEFORE the device extension
         * so insert it before the last . of the file name, if it has one:
         * a . in a directory name does not count.
         */
        const char *slash = strrchr (prefixtrim, '/');
        const char *dot = strrchr (slash ? slash : prefixtrim, '.');
        const int stem = dot ? (int) (dot - prefixtrim) : (int) strlen (prefixtrim);
        snprintf (filename, 4096, "%.*s_%04d%s", stem, prefixtrim, pgNum,
                  dot && strcasecmp (dot, ext) == 0 ? dot : ext);
     }
  }
}
