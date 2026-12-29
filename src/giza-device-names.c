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
 * The table of device names, and the parsing of device specifications.
 * The rules for specifications are those of PGPLOT's grpars.f and grdtyp.f.
 */

#include "giza-private.h"
#include "giza-drivers-private.h"
#include "giza-driver-xw-private.h"
#include "giza-driver-eps-private.h"
#include "giza-driver-osxcocoa-private.h"
#include "giza-driver-screen-private.h"
#include "giza-io-private.h"
#include <giza.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define GIZA_MAX_ALIASES 4

typedef struct
{
  giza_device_kind_t kind;                /* kind.name is PGPLOT's name */
  const char *aliases[GIZA_MAX_ALIASES];  /* other accepted names */
  const char *descr;
} giza_device_entry_t;

/* The kind of a device that does not draw in a window of the window program */
#define GIZA_KIND(name, type, mono, transparent) {name, type, mono, transparent, NULL, 0}

/* An abbreviation of several names which open the same device gives the
 * first of them, and only that one is listed */
static const giza_device_entry_t devices[] = {
#ifdef _GIZA_HAS_XW
  {GIZA_KIND ("XWINDOW", GIZA_DEVICE_XW, 0, 0), {"XW", "XWIN"}, "(X window)"},
#elif defined (_GIZA_HAS_SCREEN)
  {{"XWINDOW", GIZA_DEVICE_SCREEN, 0, 0, NULL, 0}, {"XW", "XWIN"},
   "(Window that goes with the program)"},
#endif
#ifdef _GIZA_HAS_SCREEN
  {{"XSERVE", GIZA_DEVICE_SCREEN, 0, 0, "xserve", 1}, {"XS"}, "(Window that stays open)"},
  {{"GWM", GIZA_DEVICE_SCREEN, 0, 0, "xwindows", 1}, {0},
   "(Window that stays open, by its name)"},
#elif defined (_GIZA_HAS_XW)
  {GIZA_KIND ("XSERVE", GIZA_DEVICE_XW, 0, 0), {"XS"}, "(X window)"},
#endif
#ifdef _GIZA_HAS_OSXCOCOA
  {GIZA_KIND ("OSX", GIZA_DEVICE_OSXCOCOA, 0, 0), {"OSXCOCOA", "COCOA", "MAC", "MACOS"},
   "(macOS native window)"},
#endif
  {GIZA_KIND ("PNG", GIZA_DEVICE_PNG, 0, 0), {0}, "(Portable Network Graphics file)"},
  {GIZA_KIND ("TPNG", GIZA_DEVICE_PNG, 0, 1), {0}, "(Transparent PNG file)"},
  {GIZA_KIND ("PS", GIZA_DEVICE_PS, 1, 0), {"POSTSCRIPT"},
   "(PostScript file, landscape)"},
  {GIZA_KIND ("VPS", GIZA_DEVICE_VPS, 1, 0), {0}, "(PostScript file, portrait)"},
  {GIZA_KIND ("CPS", GIZA_DEVICE_PS, 0, 0), {0}, "(Colour PostScript file, landscape)"},
  {GIZA_KIND ("VCPS", GIZA_DEVICE_VPS, 0, 0), {0}, "(Colour PostScript file, portrait)"},
  {GIZA_KIND ("PDF", GIZA_DEVICE_PDF, 0, 0), {0}, "(PDF file, landscape)"},
  {GIZA_KIND ("VPDF", GIZA_DEVICE_VPDF, 0, 0), {0}, "(PDF file, portrait)"},
  {GIZA_KIND ("SVG", GIZA_DEVICE_SVG, 0, 0), {0}, "(SVG file, landscape)"},
  {GIZA_KIND ("VSVG", GIZA_DEVICE_VSVG, 0, 0), {0}, "(SVG file, portrait)"},
#ifdef _GIZA_HAS_EPS
  {GIZA_KIND ("EPS", GIZA_DEVICE_EPS, 0, 0), {0}, "(Encapsulated PostScript file)"},
#endif
  {GIZA_KIND ("MP4", GIZA_DEVICE_MP4, 0, 0), {0}, "(MPEG-4 movie, needs ffmpeg)"},
  {GIZA_KIND ("NULL", GIZA_DEVICE_NULL, 0, 0), {0}, "(Null device, no output)"},
};

#define GIZA_NDEVICES ((int) (sizeof (devices) / sizeof (devices[0])))

/* File extensions which give the type when no type is named.
 * A .ps file is in color, so it gives CPS rather than the monochrome PS */
static const struct
{
  const char *extension;
  const char *name;
} extensions[] = {
  {".png", "PNG"},
  {".mp4", "MP4"},
  {".svg", "SVG"},
  {".pdf", "PDF"},
  {".ps", "CPS"},
#ifdef _GIZA_HAS_EPS
  {".eps", "EPS"},
#endif
};

/* Whether two entries open the same device */
static int
_giza_same_device (const giza_device_kind_t *a, const giza_device_kind_t *b)
{
  return a->type == b->type && a->mono == b->mono
    && a->transparent == b->transparent && a->lasting == b->lasting
    && (a->window == b->window
        || (a->window && b->window && strcmp (a->window, b->window) == 0));
}

/* The device with the given name or unambiguous abbreviation of a name,
 * whatever its case. An exact name is preferred to an abbreviation. */
static int
_giza_match_device (const char *text, size_t length,
                    const giza_device_kind_t **kind)
{
  const giza_device_kind_t *match = NULL;
  int ambiguous = 0;
  int i, j;

  *kind = NULL;
  if (length == 0)
    return GIZA_DEVSPEC_NO_TYPE;

  for (i = 0; i < GIZA_NDEVICES; i++)
    {
      for (j = -1; j < GIZA_MAX_ALIASES; j++)
        {
          const char *name = j < 0 ? devices[i].kind.name : devices[i].aliases[j];

          if (!name)
            break;
          if (strncasecmp (name, text, length) != 0)
            continue;
          if (name[length] == '\0')
            {
              *kind = &devices[i].kind;
              return 0;
            }
          if (!match)
            match = &devices[i].kind;
          else if (!_giza_same_device (match, &devices[i].kind))
            ambiguous = 1;
        }
    }

  if (ambiguous)
    return GIZA_DEVSPEC_AMBIGUOUS;
  if (!match)
    return GIZA_DEVSPEC_UNKNOWN;
  *kind = match;
  return 0;
}

/* Position of the last '/' in the first length characters of text, or -1 */
static int
_giza_last_slash (const char *text, int length)
{
  int i;

  for (i = length - 1; i >= 0; i--)
    if (text[i] == '/')
      break;
  return i;
}

/* Remove blanks from the end of the first length characters of text */
static int
_giza_trimmed_length (const char *text, int length)
{
  while (length > 0 && isspace ((unsigned char) text[length - 1]))
    length--;
  return length;
}

/**
 * Whether a text has nothing but blanks
 */
int
_giza_is_blank (const char *text)
{
  return text[strspn (text, " ")] == '\0';
}

/* The device in PGPLOT_TYPE, for a specification whose name has the given length
 * and which gives no type. Without the variable the status is the one given. */
static int
_giza_match_default (int name_length, int status, const giza_device_kind_t **kind)
{
  const char *type = _giza_environment ("PGPLOT_TYPE");

  if (!type)
    return status;
  if (name_length >= GIZA_MAX_DEVSTRING)
    return GIZA_DEVSPEC_TOO_LONG;
  if (_giza_match_device (type, (size_t) _giza_trimmed_length (type, (int) strlen (type)),
                          kind) != 0)
    return GIZA_DEVSPEC_BAD_TYPE;
  return 0;
}

/* Remove any quotes around a file name */
static void
_giza_unquote (const char **text, int *length)
{
  if (*length >= 2 && (*text)[0] == '"' && (*text)[*length - 1] == '"')
    {
      (*text)++;
      *length -= 2;
    }
}

/* Copy a file name, unless it is too long to hold */
static void
_giza_copy_file_name (giza_device_spec_t *spec, const char *text, int length)
{
  if (length < (int) sizeof (spec->file))
    {
      memcpy (spec->file, text, (size_t) length);
      spec->file[length] = '\0';
    }
}

/**
 * Parses a device specification: "file/TYPE", optionally followed by
 * "/APPEND". The file name may be quoted and either part may be empty.
 * TYPE may be abbreviated, in any case. If there is no '/', or the text
 * after the last one contains a dot, the file extension gives the type
 * and the whole of the text is the file name. If it gives none, the type is
 * the one in PGPLOT_TYPE.
 *
 * Returns 0 if understood, and otherwise one of GIZA_DEVSPEC_...
 */
int
_giza_parse_device (const char *text, giza_device_spec_t *spec)
{
  int length, slash, dot, status;
  size_t i;

  spec->file[0] = '\0';
  spec->kind = NULL;
  spec->append = 0;
  spec->extension = 0;

  while (isspace ((unsigned char) *text))
    text++;
  length = _giza_trimmed_length (text, (int) strlen (text));

  slash = _giza_last_slash (text, length);
  if (slash >= 0 && length - slash - 1 == 6
      && strncasecmp (text + slash + 1, "APPEND", 6) == 0)
    {
      spec->append = 1;
      length = _giza_trimmed_length (text, slash);
      slash = _giza_last_slash (text, length);
    }

  if (slash >= 0
      && !memchr (text + slash + 1, '.', (size_t) (length - slash - 1)))
    {
      const char *type = text + slash + 1;
      const size_t type_length = (size_t) (length - slash - 1);

      length = slash;
      _giza_unquote (&text, &length);
      if (length >= GIZA_MAX_DEVSTRING)
        return GIZA_DEVSPEC_TOO_LONG;
      _giza_copy_file_name (spec, text, length);
      return _giza_match_device (type, type_length, &spec->kind);
    }

  _giza_unquote (&text, &length);
  _giza_copy_file_name (spec, text, length);

  for (dot = length - 1; dot >= 0; dot--)
    if (text[dot] == '.')
      break;
  if (dot < 0)
    return _giza_match_default (length, GIZA_DEVSPEC_NO_TYPE, &spec->kind);

  for (i = 0; i < sizeof (extensions) / sizeof (extensions[0]); i++)
    {
      const int extension_length = (int) strlen (extensions[i].extension);

      if (length - dot != extension_length
          || strncasecmp (text + dot, extensions[i].extension,
                          (size_t) extension_length) != 0)
        continue;
      if (dot >= GIZA_MAX_DEVSTRING)
        return GIZA_DEVSPEC_TOO_LONG;
      status = _giza_match_device (extensions[i].name,
                                   strlen (extensions[i].name), &spec->kind);
      if (status == 0)
        spec->extension = extension_length;
      return status;
    }

  return _giza_match_default (length, GIZA_DEVSPEC_UNKNOWN, &spec->kind);
}

/**
 * Reports why the device specification was not understood
 */
void
_giza_report_device_error (const char *source, const char *text, int status)
{
  const char *slash = strrchr (text, '/');

  if (slash && strncasecmp (slash + 1, "cairo", 5) == 0)
    _giza_error (source, "Device /cairo cannot be opened with giza_open_device; use giza_open_device_cairo instead");
  else if (status == GIZA_DEVSPEC_AMBIGUOUS)
    _giza_error (source, "Ambiguous device type, device not opened: \"%s\"", text);
  else if (status == GIZA_DEVSPEC_TOO_LONG)
    _giza_error (source, "Device name too long, device not opened: \"%s\"", text);
  else if (status == GIZA_DEVSPEC_NO_TYPE)
    _giza_error (source, "No device type given, device not opened: \"%s\"", text);
  else if (status == GIZA_DEVSPEC_BAD_TYPE)
    _giza_error (source, "PGPLOT_TYPE is \"%s\", which is not a device type, device not opened: \"%s\"",
                 _giza_environment ("PGPLOT_TYPE"), text);
  else
    _giza_error (source, "Unknown device type, device not opened: \"%s\"", text);
}

/**
 * The kind of device that PGPLOT's name for a driver gives, or NULL
 */
const giza_device_kind_t *
_giza_device_kind (int type)
{
  int i;

  for (i = 0; i < GIZA_NDEVICES; i++)
    if (devices[i].kind.type == type)
      return &devices[i].kind;
  return NULL;
}

/* Whether no earlier entry opens the same device */
static int
_giza_is_listed (int i)
{
  int j;

  for (j = 0; j < i; j++)
    if (_giza_same_device (&devices[j].kind, &devices[i].kind))
      return 0;
  return 1;
}

/**
 * The number of devices in the list given by _giza_device_listing
 */
int
_giza_device_count (void)
{
  int i, count = 0;

  for (i = 0; i < GIZA_NDEVICES; i++)
    count += _giza_is_listed (i);
  return count;
}

/**
 * The nth available device, counting from 1.
 *
 * Output:
 *  -type  :- the type, with its '/'. Holds GIZA_DEVLIST_TYPE characters.
 *  -descr :- a description. Holds GIZA_DEVLIST_DESCR characters.
 *  -inter :- 1 for an interactive device, 0 otherwise
 *
 * Returns 0, or 1 if there is no nth device, in which case the outputs
 * are those of PGPLOT's pgqdt.f
 */
int
_giza_device_listing (int n, char *type, char *descr, int *inter)
{
  int i;

  for (i = 0; i < GIZA_NDEVICES; i++)
    {
      if (!_giza_is_listed (i) || --n != 0)
        continue;
      snprintf (type, GIZA_DEVLIST_TYPE, "/%s", devices[i].kind.name);
      snprintf (descr, GIZA_DEVLIST_DESCR, "%s", devices[i].descr);
      *inter = devices[i].kind.type == GIZA_DEVICE_XW
        || devices[i].kind.type == GIZA_DEVICE_OSXCOCOA
        || devices[i].kind.type == GIZA_DEVICE_SCREEN;
      return 0;
    }

  snprintf (type, GIZA_DEVLIST_TYPE, "error");
  descr[0] = '\0';
  *inter = 1;
  return 1;
}
