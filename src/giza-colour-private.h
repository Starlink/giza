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

#include "giza-shared.h"

#define GIZA_CTAB_SAVE_MAX 10
#define GIZA_CTAB_MAXSIZE 256

/* The spare color indices */
#define GIZA_FIRST_SPARE_COLOUR (GIZA_COLOUR_INDEX_MAX + 1)
#define GIZA_N_SPARE_COLOURS (GIZA_COLOUR_INDEX_LAST - GIZA_COLOUR_INDEX_MAX)

typedef struct
{
  int n;
  double controlPoints[GIZA_CTAB_MAXSIZE];
  double red[GIZA_CTAB_MAXSIZE];
  double green[GIZA_CTAB_MAXSIZE];
  double blue[GIZA_CTAB_MAXSIZE];
} giza_ctab;

/* The colors of a device */
typedef struct giza_colours
{
  /* red, green, blue and alpha of each colour index */
  double index[GIZA_COLOUR_INDEX_LAST - GIZA_COLOUR_INDEX_MIN + 1][4];
  char spare_is_set[GIZA_N_SPARE_COLOURS]; /* since the device was opened */
  int index_min, index_max; /* the indices that giza_set_colour_table sets */
  giza_ctab table;          /* the colour table, or ramp, that images use */
  giza_ctab saved[GIZA_CTAB_SAVE_MAX];
  int nsaved;
} giza_colours_t;

int _giza_new_colours (int newId);
void _giza_keep_colours (void);
void _giza_free_colours (void);
giza_colours_t *_giza_colours (void);

void _giza_set_range_from_colour_table (int cimin, int cimax);
void _giza_init_colour_index (void);
void _giza_init_spare_colours (void);
int _giza_next_spare_colour (void);
void _giza_init_pgplot_colours (void); /* PGOPEN */
int _giza_find_colour (const char *name, int pgplot, float rgb[3], int *has_names);
int _giza_look_up_colour (const char *name, float rgb[3]); /* 0, or 1 after a warning */
void _giza_set_screen_colours (void); /* 0 and 1, if the device is in a window that has them */
int _giza_set_colour_by_name (int ci, const char *name); /* PGSCRN; 0 if known */
void _giza_device_rgb (double *red, double *green, double *blue);
int _giza_background_is_clear (void);
void _giza_set_source (int ci);
void _giza_init_colour_table (void);
void _giza_draw_wedge (const char *side, float disp, float width, float fg, float bg,
                       const char *label); /* PGWEDG */
void _giza_hls_to_rgb (double hue, double lightness, double saturation,
                       double *red, double *green, double *blue);
