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
 * PGPLOT's pages. Included by giza-private.h, which defines giza_device_t.
 */
#ifndef GIZA_PAGE_PRIVATE_H
#define GIZA_PAGE_PRIVATE_H

/* Thickness of line width 1 unless the device has one of PGPLOT's pages */
#define GIZA_LINE_UNIT_MM 0.25

/* The page of a device. All but line_unit_mm is zero in Giza's own style. */
typedef struct {
  double width, height;              /* drawing area as the caller sees it, inches */
  double default_width, default_height; /* that which PGPAP starts from, inches */
  double area_width, area_height;    /* PGPLOT_PS_WIDTH and _HEIGHT, inches; not PNG */
  double paper_width, paper_height;  /* PostScript only, inches */
  double hoffset, voffset;           /* PostScript only, inches */
  double units_per_inch;             /* 1000, or 85 for PNG */
  double line_unit_mm;               /* thickness of line width 1: 0.127, or 0.25 in Giza style */
  int raster;                        /* PNG and windows: in pixels, and not recorded */
  int listed;                        /* not PNG: what is drawn is kept as a list of steps */
  int in_parts;                      /* SVG: many marks, painted in parts and not recorded */
  int holes;                         /* PDF and SVG: nothing is drawn where the page is cleared */
  int erased;                        /* the page has been erased, so it is output if blank */
  int rotated;                       /* landscape PostScript */
  int full_bbox;                     /* PGPLOT_PS_BBOX=MAX */
  int gray;                          /* PS and VPS, unless PGPLOT_PS_COLOR is set */
  /* PDF and SVG with /APPEND: what is drawn is added to the last page of the file when the
   * device is closed. In a window, it is added to what is there until the page changes. The
   * rest is only set with this. */
  int adds;
  int continued;                     /* there was something on that page when it was opened, or
                                      * the window program has got something for it since */
  int advanced;                      /* PGPAGE was called, and clears the page the next time */
  int cleared;                       /* it did so: what the file has on that page goes */
} giza_page_t;

/* The resolution of a recording. Cairo measures what is on a recording in
 * whole units of its own, and rounds the scale at which it is painted to 1/256
 * when it finds the part of a PostScript page to clip to, so this has to be a
 * power of 2 no larger than 256. */
#define GIZA_RECORDED_PER_POINT 16.

/* Buffer size for the name of a page's file: a prefix, an extension
 * and a page number */
#define GIZA_MAX_PAGE_NAME (GIZA_MAX_DEVSTRING + GIZA_MAX_EXTENSION + 16)

/* The number of marks in a part of a page that has a recording, or a message to the window
 * program, of its own. With so many it takes some hundredths of a second to write a recording
 * to an SVG file. */
#define MARKS_IN_PART 1000

struct giza_drawing;   /* the list of steps, in giza-drawing-private.h */

/* The last page with something on it that PGPAGE has ended on a device with /APPEND. The file
 * gets this one if nothing is drawn on the page after it. */
typedef struct {
  struct giza_drawing *drawing;      /* NULL if there is none */
  double width, height;              /* inches */
  int cleared;                       /* as in giza_page_t */
} giza_ended_page_t;

/* The page, and a drawing of it. All but the first two and the last are only
 * for one that is recorded. */
void _giza_page_init (giza_page_t *page, const giza_device_kind_t *kind,
                      double width, double height, int units); /* 0, 0, 0 for the default size */
cairo_surface_t *_giza_page_begin (const giza_page_t *page);  /* recording or image */
void _giza_page_file_size (const giza_page_t *page, double *width, double *height); /* points */
void _giza_page_paint (const giza_page_t *page, cairo_surface_t *drawing, cairo_surface_t *file);
cairo_status_t _giza_page_paint_parts (const giza_page_t *page, const struct giza_drawing *drawing,
                                       cairo_surface_t *file);  /* SVG */
void _giza_page_extend_box (const giza_page_t *page, cairo_surface_t *drawing,
                            const struct giza_drawing *list, int box[4]);
void _giza_page_filename (const char *name, int page_number, char *out, int len);

/* The current device, when its file is made of such pages. Its paint_page
 * paints the drawing on its file as the next page. */
int  _giza_open_paged_device (const char *extension, double width, double height,
                              int units, void (*paint_page) (void));
int  _giza_begin_paged_device (void);   /* the first page; 0, or -1 after a message */
void _giza_new_drawing (void);          /* an empty page of the device's size */
void _giza_free_drawing (void);
void _giza_change_paged_device (void);
void _giza_end_paged_device (void);
void _giza_next_page_filename (char *out, int len);
void _giza_finish_page_file (int page_number);
int _giza_page_is_drawn (void);
int _giza_page_keeps_size (void);
void _giza_keep_page_error (cairo_status_t status);
void _giza_default_page_size (double *width, double *height); /* inches */

const char *_giza_environment (const char *name); /* NULL if blank or not set */

#endif
