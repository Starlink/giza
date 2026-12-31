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

#include <cairo/cairo.h>

#define GIZA_TINY 0.1e-30
#define GIZA_ZERO_FLOAT 2.e-30
#define GIZA_ZERO_DOUBLE 3.e-300
#define GIZA_DEG_TO_RAD 0.0174532925
#define GIZA_MAX_DEVICES 128
#define GIZA_MAX_DEVSTRING 256

#include "giza-device-names-private.h"
#include "giza-page-private.h"

#define MIN(X,Y) ((X) < (Y) ? (X) : (Y))
#define MAX(X,Y) ((X) < (Y) ? (Y) : (X))

/* Structures: */

/* giza window structure */
typedef struct
{
  double xmin;
  double xmax;
  double ymin;
  double ymax;
  cairo_matrix_t userCoords;
  cairo_matrix_t normCoords;
} giza_window_t;

/* giza viewport structure */
typedef struct
{
  double xmin;
  double xmax;
  double ymin;
  double ymax;
} giza_viewport_t;

typedef struct
{
  int fs;
  double angle;
  double cutback;
} giza_arrow_t;

/* Keep track of font memory */
typedef struct
{
  /* The font primary key */
  char*               family;
  cairo_font_slant_t  slant;
  cairo_font_weight_t weight;
  /* Keep own reference count for memory management.
   * There is a reason for that, see giza-set-font.c
   * in _giza_cache_get_font() */
  unsigned int        refCount;
  cairo_font_face_t*  font;
  double              capital; /* height of its capital letters at font size 1, 0 until
                                * measured, and negative if it has none */
  int                 from_file; /* the family is the name of the file that it is from */
  int                 system_only; /* it was not looked for whether there is such a file */
} giza_font_t;

/* The font that was chosen by its number, as PGSCF does. The print fonts are only for
 * a device with one of PGPLOT's pages. */
typedef struct
{
  int number;
  giza_font_t *font;  /* what was selected for the number. If the device has another
                       * font, that was chosen by name. */
  int print_font;     /* the font in psdriv.f's list that is number 1, or 0 if the
                       * numbers are those of Giza's own fonts */
  int page_print_font; /* the same at the start of a page, from PGPLOT_PS_FONT */
} giza_numbered_font_t;

/* What _giza_save_font keeps */
typedef struct
{
  giza_font_t *font;
  double capital;   /* the height of its capitals as in giza_device_t, or 0 if the
                     * device did not have one of PGPLOT's pages */
  int number;
  int by_number;    /* the font is that of the number */
} giza_saved_font_t;

/* type definition for the motion callback function */
typedef void (*giza_callback_t)(double *x, double *y, int *mode);

typedef struct giza_output giza_output_t;
typedef struct giza_target giza_target_t;

/* A rectangle in the units of the device. Nothing is in it if x1 is not less
 * than x2, or y1 not less than y2. */
typedef struct {
  double x1, y1, x2, y2;
} giza_box_t;

/* The pen of PGPLOT's interface: a point in the units of the device, and where the lower left
 * corner of the page was when it was put there */
typedef struct {
  double x, y;
  double left, bottom;
} giza_pen_t;

/* Store variables relating to the current device */
typedef struct
{
  int type;
  const giza_device_kind_t *kind; /* the name it was opened by; NULL for /cairo */
  int append;      /* /APPEND was given: PDF and SVG files in PGPLOT's page style, and
                    * windows that stay, are added to (page.adds), and other devices ignore it */
  int width;
  int height;
  double deviceUnitsPermm;
  double deviceUnitsPerPixel;
  int isInteractive;
  char prefix[GIZA_MAX_DEVSTRING];  /* the name that file names are made from */
  /* the extension which gave the type, removed from prefix, or "". With one
   * of PGPLOT's pages, also the extension of a default name. */
  char extension[GIZA_MAX_EXTENSION];
  int named;       /* prefix was given with the type, and is not a default */
  int pgNum;
  int CurrentTrans;
  double defaultBackgroundAlpha;
  int deviceOpen;  /* Indicates if a device is open and ready to be drawn to. */
  int external_cairo; /* Caller owns context/surface (GIZA_DEVICE_CAIRO) */
  int cairo_context_bound; /* cairo_save active on external context */
  int cairo_deferred_init; /* context-dependent init pending first bind */
  int drawn;       /* Flag if anything has been drawn yet */
  int started;     /* giza_change_page has been called since the device was opened */
  int marked;      /* it has been drawn on or erased since then, on any page and if
                    * only in the color of the background */
  int resize;      /* Flag that device has been resized */
  int prompting;   /* Turn prompting on/off for interactive device */
  int buf;         /* Buffering on/off */
  int batches;     /* calls of PGBBUF without one of PGEBUF, for a window of the window program */
  int firstPage;   /* To skip asking on first page (see PGADVS in PGPLOT source code)*/
  /* viewport and window settings for this device */
  giza_viewport_t VP;
  giza_window_t Win;
  /* sub-panel info */
  int nx;         /* number of sub-panels */
  int ny;
  int ix;     /* which panel we are in */
  int iy;
  int altpanelorder;
  double panelwidth;
  double panelheight;
  /* graphics settings for this device */
  int fs;
  double hatch_angle;
  double hatch_spacing;
  double hatch_phase;
  double lw;
  double ls;
  /* On PGPLOT's pages, where the next line starts in the pattern of the line style, as
   * in GRIPAT and GRPOFF of PGPLOT: the dash or gap, counting from 0, and how far into
   * it. That can be more than its length if the line has become thinner. */
  int dash;
  double dash_offset;
  giza_pen_t pen;     /* giza-pen-private.h */
  double ch;
  int ci;
  struct giza_colours *colours; /* giza-colour-private.h; NULL if not open */
  int text_background;
  int clip;
  giza_box_t clip_box;  /* on PGPLOT's pages, the clip of the context */
  giza_arrow_t Arrow;
  giza_font_t* Font; /* This device's current font */
  double capital;    /* that of the font, or if it has none, of the font before it or
                      * the one that borrows from it */
  giza_numbered_font_t numbered;
  /* cairo objects and settings */
  cairo_t *context;
  cairo_surface_t *surface;
  giza_output_t *output;  /* giza-output-file.c; how surface, or the one in file, is
                           * written, or NULL if cairo opens the file itself */
  giza_target_t *target;  /* giza-output-file.c; the old file that is added to, while it is
                           * read and replaced, or NULL */
  giza_page_t page;
  /* set if surface is one of PGPLOT's pages: puts it in its file */
  void (*paint_page) (void);
  /* giza-drawing-private.h; what is drawn on the page, if page.listed is set.
   * Until the page is complete surface is then only used to measure text. */
  struct giza_drawing *drawing;
  giza_ended_page_t ended;
  struct giza_screen_device *screen;  /* giza-driver-screen-private.h; the window for the
                                       * steps of the page, or NULL */
  cairo_surface_t *file;  /* the file's surface, or NULL between files */
  char *directory;        /* where the device was opened, for the names of its files;
                           * NULL if they are used as they are */
  int pages;              /* number of pages painted */
  int bbox[4];            /* PostScript only: the box around what is on them */
  cairo_font_extents_t fontExtents;
  double fontAngle;
  int number_format;
  giza_callback_t motion_callback;
  int itf; /* image transfer function */
} giza_device_t;

extern giza_device_t Dev[GIZA_MAX_DEVICES];
extern int id;

/* Struct containing global settings for giza */
typedef struct
{
  int autolog;
} giza_settings_t;

extern giza_settings_t Sets;

int _giza_check_device_open (char *source);
int _giza_check_device_ready (char *source);
void _giza_init_character_height (void);
void _giza_scale_character_size (double scalefac);
double _giza_char_height (void);
double _giza_char_width (void);
int _giza_nint (double x);
int _giza_equal (double x1, double x2);
void _giza_set_font (const char *font, cairo_font_slant_t slant, cairo_font_weight_t weight);
double _giza_set_in_range (double val, double val1, double val2);
void _giza_get_markerheight (double *mheight);
double _giza_symbol_width (int symbol);
double _giza_line_thickness (double lw);
int _giza_read_pgplot_cursor (float *x, float *y, char *ch); /* PGCURS */
int _giza_read_pgplot_band (int mode, int posn, float xref, float yref, float *x, float *y,
                            char *ch); /* PGBAND */
void _giza_set_pgplot_line_width (int lw);
void _giza_set_fortran_line_width (int lw);
void _giza_get_fortran_line_width (int *lw);
void _giza_draw_pgplot_histogram (int n, const float *dat, float min, float max, int nbin,
                                  int flag); /* PGHIST */
void _giza_draw_bin_tops (int n, const float *x, const float *dat, int centre); /* PGBIN */
void _giza_draw_cross_sections (const float *data, int nxv, int nyv, int ix1, int ix2, int iy1,
                                int iy2, const float *x, int ioff, float bias, int centre,
                                float *ylims); /* PGHI2D */
void _giza_draw_pgplot_pixels (const int *ia, int idim, int jdim, int i1, int i2, int j1,
                               int j2, float x1, float x2, float y1, float y2); /* PGPIXL */
void _giza_erase_page (void); /* PGERAS */
void _giza_format_time (char *text, int size);
void _giza_query_pgplot (const char *item, char *value, int size); /* PGQINF */
int _giza_is_in_array (int sizex, int sizey, int i2, int j2); /* PGIMAG and PGGRAY */
void _giza_draw_pgcons (int sizex, int sizey, const float *data, int i1, int i2, int j1,
                        int j2, int ncont, const float *cont, const float *affine);
void _giza_draw_pgconb (int sizex, int sizey, const float *data, int i1, int i2, int j1,
                        int j2, int ncont, const float *cont, const float *affine,
                        float blank);
void _giza_set_pgplot_environment (float xmin, float xmax, float ymin, float ymax,
                                   int just, int axis); /* PGENV */
/* giza_set_environment_float, or the same for PGENV */
typedef void giza_environment_t (float xmin, float xmax, float ymin, float ymax, int just,
                                 int axis);
void _giza_draw_pgplot_function_x (float (*func)(float *x), int n, float xmin, float xmax,
                                   int flag); /* PGFUNX */
void _giza_draw_pgplot_function_y (float (*func)(float *y), int n, float ymin, float ymax,
                                   int flag); /* PGFUNY */
void _giza_draw_pgplot_function_t (float (*funcx)(float *t), float (*funcy)(float *t), int n,
                                   float tmin, float tmax, int flag); /* PGFUNT */
void _giza_draw_symbol_device (double xd, double yd, int symbol);
void _giza_set_alpha (double alpha);
void _giza_get_alpha (double *alpha);
void _giza_get_log_file (char *string, int len);
void _giza_write_log_file (cairo_surface_t *surface);
void _giza_init(void);
