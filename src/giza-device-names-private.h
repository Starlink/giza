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
 * Device names and device specifications of the form "file/TYPE".
 * Included by giza-private.h, which defines GIZA_MAX_DEVSTRING.
 *
 * As in PGPLOT, the variable PGPLOT_TYPE has the type for a specification that gives
 * none, and PGPLOT_DEV has the specification for a blank one.
 */
#ifndef GIZA_DEVICE_NAMES_PRIVATE_H
#define GIZA_DEVICE_NAMES_PRIVATE_H

/* A type of device, as known by name */
typedef struct {
  const char *name;   /* upper case, no slash, e.g. "VCPS" */
  int type;           /* GIZA_DEVICE_... */
  int mono;           /* 1 for PS and VPS */
  int transparent;    /* 1 for TPNG */
  const char *window; /* of the window program: the name that a blank one stands for, or NULL
                       * if it has none and goes with the device */
  int lasting;        /* 1 if the window stays when the device is closed */
} giza_device_kind_t;

/* The longest extension which can give the type, with its '.' and a
 * terminator */
#define GIZA_MAX_EXTENSION 8

/* A parsed device specification */
typedef struct {
  /* "" if none was given. Without its extension, if that gave the type,
     it is shorter than GIZA_MAX_DEVSTRING. */
  char file[GIZA_MAX_DEVSTRING + GIZA_MAX_EXTENSION];
  const giza_device_kind_t *kind;  /* NULL unless the status is 0 */
  int append;
  int extension;  /* length of the extension of file which gave the type, or 0 */
} giza_device_spec_t;

/* Reasons for not understanding a device specification */
#define GIZA_DEVSPEC_UNKNOWN   1
#define GIZA_DEVSPEC_AMBIGUOUS 2
#define GIZA_DEVSPEC_NO_TYPE   3
#define GIZA_DEVSPEC_TOO_LONG  4
#define GIZA_DEVSPEC_BAD_TYPE  5  /* the value of PGPLOT_TYPE is not a type */

/* Buffer sizes for _giza_device_listing */
#define GIZA_DEVLIST_TYPE  16
#define GIZA_DEVLIST_DESCR 64

int _giza_is_blank (const char *text);
int _giza_parse_device (const char *text, giza_device_spec_t *spec); /* 0 if understood */
void _giza_prompt_for_device (giza_device_spec_t *spec);
void _giza_report_device_error (const char *source, const char *text, int status);
const giza_device_kind_t *_giza_device_kind (int type);
int _giza_device_count (void);
int _giza_device_listing (int n, char *type, char *descr, int *inter);

#endif
