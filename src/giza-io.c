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
#include "giza-drivers-private.h"
#include "giza-driver-xw-private.h"
#include "giza-driver-osxcocoa-private.h"
#include "giza-driver-screen-private.h"
#include "giza-io-private.h"
#include "giza-warnings-private.h"
#include <stdio.h>
#include <string.h>
#include <giza.h>
#include <time.h>
#include <stdarg.h>

/**
 * If warnings are switched on displays a warning message to stderr
 */
void
_giza_warning (const char *source, const char *message, ...)
{
  if (_giza_get_warnings ())
    {
       va_list arg;
       
       fprintf(stderr, "%%giza - Warning - %s: ", source);
     
       va_start (arg, message);
       vfprintf (stderr, message, arg);
       va_end (arg);
       fprintf(stderr, "\n");
    }
}

/**
 * Prints a message to stdout
 */
void
_giza_message (const char *message)
{
   fprintf (stdout, "%%giza: %s\n", message);
}

/**
 * Prints the error to stderr.
 */
void
_giza_error (const char* source, const char *message, ...)
{
   va_list arg;
   
   fprintf(stderr, "%%giza - ERROR - %s: ", source);
 
   va_start (arg, message);
   vfprintf (stderr, message, arg);
   va_end (arg);
   fprintf(stderr, "\n");
}
/**
 * Asks for a device until the answer names one that is available. A blank
 * answer selects the default device, which is the one in PGPLOT_DEV if it is
 * set. If there is no more input an error is reported and the kind of the
 * device is NULL.
 */
void
_giza_prompt_for_device (giza_device_spec_t *spec)
{
  char input[GIZA_MAX_DEVSTRING + 5]; /* allow enough for prefix + 5 char extension */
  char defaultDevice[GIZA_MAX_DEVSTRING];
  const char *preset = _giza_environment ("PGPLOT_DEV");

  spec->file[0] = '\0';
  spec->kind = NULL;
  spec->append = 0;
  spec->extension = 0;

  _giza_int_to_device (_giza_default_device (), defaultDevice, sizeof (defaultDevice));

  while (!spec->kind)
    {
      const char *answer = input;

      printf ("Graphics device/type (? to see list, default %s):",
              preset ? preset : defaultDevice);
      /*
       *  Use fgets here instead of scanf so that we can accept a
       *  newline character as the default input
       */
      if (!fgets (input, sizeof (input) - 1, stdin))
        {
          printf ("\n");
          _giza_error ("giza_open_device", "No device given, as the input has ended");
          return;
        }

      input[strcspn (input, "\n")] = '\0';
      if (_giza_is_blank (input) && preset)
        answer = preset;
      if (input[0] == '?')
        {
          /* as in pgopen.f, whatever comes after it */
          _giza_display_devices ();
        }
      else if (_giza_is_blank (answer))
        {
          spec->file[0] = '\0';
          spec->append = 0;
          spec->kind = _giza_device_kind (_giza_default_device ());
        }
      else
        {
          const int status = _giza_parse_device (answer, spec);
          if (status != 0)
            _giza_report_device_error ("giza_open_device", answer, status);
          if (!spec->kind)
            _giza_display_devices ();
        }

      /* flush stdin here so we don't get repeated entries into fgets */
      fflush(stdin);
    }
}

/**
 * This routine prints the available devices.
 */
void
_giza_display_devices (void)
{
  const int ndevices = _giza_device_count ();
  int interactive, n;

  printf ("%%giza version %s built with cairo v%s\n\n",
          GIZA_VERSION_STRING,CAIRO_VERSION_STRING);

  for (interactive = 1; interactive >= 0; interactive--)
    {
      const char *heading = interactive ? "Windows on the screen:"
                                        : "Files, and the device without output:";
      for (n = 1; n <= ndevices; n++)
        {
          char type[GIZA_DEVLIST_TYPE], descr[GIZA_DEVLIST_DESCR];
          int inter;

          _giza_device_listing (n, type, descr, &inter);
          if (inter != interactive)
            continue;
          if (heading)
            printf ("%s\n", heading);
          heading = NULL;
          printf ("\t%-10s%s\n", type, descr);
        }
    }
  printf ("A file name ending in .png, .mp4, .svg, .pdf, .ps or .eps needs no type.\n\n");
}

void
_giza_newpage_prompt (void)
{
  char input[2];
  printf (" Press RETURN for next page: ");
  /*
   *  Use fgets here instead of scanf so that we can accept a
   *  newline character as the default input
   */
  if( fgets(input,2,stdin)==NULL )
    _giza_error("giza_newpage_prompt", "Failed to read character from stdin");
}

/**
 * This routine gives the default device: the X window if it is built,
 * otherwise the macOS window, otherwise a window of the window program,
 * otherwise the null device
 */
int
_giza_default_device (void)
{
#if defined (_GIZA_HAS_XW)
  return GIZA_DEVICE_XW;
#elif defined (_GIZA_HAS_OSXCOCOA)
  return GIZA_DEVICE_OSXCOCOA;
#elif defined (_GIZA_HAS_SCREEN)
  return GIZA_DEVICE_SCREEN;
#else
  return GIZA_DEVICE_NULL;
#endif
}

/**
 * constructs file name for log file
 * using current date and time
 */
void
_giza_get_log_file (char *string, int len)
{
   time_t now;
   time(&now);
   struct tm tstruct = *localtime(&now);
   strftime(string,len,"giza-%Y-%m-%d-%H:%M:%S.png",&tstruct);
}

/**
 * writes current cairo surface to png file
 * with a filename based on the current date and time
 */
void
_giza_write_log_file (cairo_surface_t *surface)
{
   char msg[120];
   char string[80];
   _giza_get_log_file(string,sizeof(string));
   snprintf(msg, sizeof(msg), "writing %s", string);
   _giza_message(msg);
   cairo_status_t status;
   status = cairo_surface_write_to_png(surface,string);
   if (status != CAIRO_STATUS_SUCCESS)
      _giza_error("log file",cairo_status_to_string(status));
}

/**
 * Settings: giza_begin_autolog
 *
 * Synopsis: Turns on automatic logging of interactive devices
 *  This writes a png file every time the page is
 *  changed in an interactive device, with a name
 *  based on the current date/time (giza-%Y-%M-%D-%H:%M:%S.png).
 *  Logging can also be turned on by setting the GIZA_LOG
 *  environment variable.
 *
 * See Also: giza_end_autolog
 */
void giza_begin_autolog (void)
{
  if(!_giza_check_device_ready ("giza_start_autolog")) return;
  Sets.autolog = 1;
}

/**
 * Settings: giza_end_autolog
 *
 * Synopsis: Turns off automatic logging feature.
 *
 * See Also: giza_begin_autolog
 */
void giza_end_autolog (void)
{
  if(!_giza_check_device_ready ("giza_end_autolog")) return;
  Sets.autolog = 0;
}
