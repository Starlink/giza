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
 * The calls that put ink on a page, and the list of steps that they add to if
 * the current device has one: Dev[id].drawing.
 */
#ifndef GIZA_DRAWING_PRIVATE_H
#define GIZA_DRAWING_PRIVATE_H

#include <cairo/cairo.h>
#include <stddef.h>
#include <stdint.h>

/* The most dashes and gaps in the pattern of a line */
#define GIZA_MAX_DASHES 8

typedef enum {
  GIZA_STEP_LINE,
  GIZA_STEP_FILL,
  GIZA_STEP_TEXT,
  GIZA_STEP_IMAGE,
  GIZA_STEP_CLEAR   /* the whole page gets the color, whatever the clip is */
} giza_step_kind_t;

/* Steps share each of the following. It is freed with the last of them. */

/* How a step is drawn */
typedef struct {
  int references;
  int colour_index;
  double colour[4];        /* red, green, blue and alpha when it was drawn */
  cairo_operator_t op;
  giza_box_t clip;
  cairo_matrix_t matrix;   /* from the units of lines, text and images to the device's */
  double line_width;       /* this and the dashes are in the units of the matrix */
  cairo_line_cap_t cap;
  cairo_line_join_t join;
  double miter_limit;
  int ndashes;             /* 0 for a solid line */
  double dashes[GIZA_MAX_DASHES];
  double dash_offset;
} giza_step_pen_t;

/* The font of some text, by the name that giza_set_font knows it by */
typedef struct {
  int references;
  char *family;
  int from_file;           /* the name is that of a file, which only this program knows */
  cairo_font_slant_t slant;
  cairo_font_weight_t weight;
  cairo_matrix_t matrix;   /* its size and angle */
} giza_step_font_t;

/* A path in the units of the device, whatever the matrix of the pen is. The memory for
 * its data is not cairo's, so that a line can get longer. */
typedef struct {
  int references;
  cairo_path_t cairo;
  int size;                /* number of elements of data that there is memory for */
  int last;                /* where its last move, line or curve starts in data */
} giza_step_path_t;

/* An image, with one unit of the matrix to a pixel */
typedef struct {
  int references;
  cairo_surface_t *pixels; /* CAIRO_FORMAT_ARGB32 */
  uint16_t *indices;       /* color index of each pixel, row by row; NULL if not known */
  cairo_extend_t extend;
  cairo_filter_t filter;
  int see_through;         /* some of its pixels are transparent by themselves */
} giza_step_image_t;

/* A part of some text that was written by one call, which is one character in most
 * cases. Each has its own place, as the width of a character can depend on the surface
 * that it is drawn on. */
typedef struct {
  double x, y;             /* where it starts, in the units of the device */
  int start, length;       /* its bytes in the text of the step */
} giza_step_piece_t;

typedef struct {
  giza_step_kind_t kind;
  cairo_fill_rule_t rule;    /* fill, and line with an outline: which places are inside. That
                                of letters and of the regions of errors is WINDING, and
                                that of polygons EVEN_ODD */
  giza_step_pen_t *pen;
  giza_step_path_t *path;    /* line and fill */
  giza_step_path_t *outline; /* line: NULL, or only what is inside of it is drawn */
  giza_step_font_t *font;    /* text */
  char *text;                /* text, in UTF-8: each piece as a string with its zero byte */
  int npieces;
  giza_step_piece_t *pieces; /* what the text is made of */
  giza_step_image_t *image;  /* image */
} giza_step_t;

/* The number of a dash that no line ends in */
#define GIZA_NO_DASH -1

/* What is drawn on a page, from first to last */
typedef struct giza_drawing {
  giza_step_t *steps;
  int nsteps;
  int size;                /* number of steps that there is memory for */
  int holes;               /* areas that are filled in color 0 are left out if that is white */
  int hole_removed;        /* a hole that no step needed any more, which counts as ink */
  double text_x, text_y;   /* where the text that was written last ends */
  int dash;                /* the same for the pattern of the last step if that is a */
  double dash_offset;      /* dashed line, as in giza_device_t; or GIZA_NO_DASH */
  cairo_status_t status;   /* why the first step that is missing could not be kept */
} giza_drawing_t;

/* Ink. The path, color, line style and font are those of the current context. */
void _giza_ink_stroke (int keep_path);
void _giza_ink_stroke_inside (const cairo_path_t *outline);  /* hatching */
void _giza_keep_end_of_dashes (void);        /* after a dashed line */
void _giza_ink_fill (int keep_path);         /* a polygon */
void _giza_ink_fill_around (void);           /* a region whose parts can overlap */
void _giza_ink_text (const char *text);      /* moves the current point past it */
/* the indices, which can be NULL, are freed or become part of the step */
void _giza_ink_image (cairo_surface_t *image, uint16_t *indices, cairo_extend_t extend,
                      cairo_filter_t filter, int see_through);
void _giza_ink_clear (void);

/* The clip, which steps and dashed lines have to know exactly. Cairo rounds what it
 * returns. A rectangle is in the units of the current matrix. */
void _giza_clip_reset (void);
void _giza_clip_rectangle (double x, double y, double width, double height);
/* the limits of what is in both the current path and the clip, rounded outward */
void _giza_clip_limits_inside_path (double *x1, double *y1, double *x2, double *y2);

/* cairo_save and cairo_restore of the current context, for use around a change
 * of the clip, which is kept in the argument */
void _giza_save_context (giza_box_t *clip);
void _giza_restore_context (const giza_box_t *clip);

giza_drawing_t *_giza_drawing_create (int holes);   /* NULL if there is no memory */
void _giza_drawing_destroy (giza_drawing_t *drawing);
int  _giza_drawing_length (const giza_drawing_t *drawing);   /* number of steps */
int  _giza_drawing_has_ink (const giza_drawing_t *drawing);  /* anything inside its clip */
/* draws the steps, whose units are those that the context has when this is called */
void _giza_drawing_replay (const giza_drawing_t *drawing, cairo_t *context);
void _giza_drawing_paint (const giza_drawing_t *drawing, cairo_t *context);  /* on an image */
/* removes the steps that cannot be seen from a list with holes; returns their number */
int  _giza_drawing_prune (giza_drawing_t *drawing);
/* removes the steps that are under later ones from a list without holes; the same */
int  _giza_drawing_forget_covered (giza_drawing_t *drawing);
int  _giza_has_sharp_image (const giza_drawing_t *drawing);
size_t _giza_drawing_bytes (const giza_drawing_t *drawing);  /* memory that the steps take */
void _giza_drawing_trim (giza_drawing_t *drawing);   /* gives back that for steps that are gone */

/* Parts of these that the files about drawings share */
void _giza_release_pen (giza_step_pen_t *pen);   /* one step less has it; can be NULL */
void _giza_release_font (giza_step_font_t *font);
void _giza_release_path (giza_step_path_t *path);
void _giza_release_image (giza_step_image_t *image);
int  _giza_drawing_add (giza_drawing_t *drawing, giza_step_t step);   /* 0: no memory */
void _giza_clear_step (giza_step_t *step);     /* frees what it has */
size_t _giza_text_size (const giza_step_t *step);   /* bytes of all pieces */
int  _giza_same_step (const giza_step_t *a, const giza_step_t *b);
int  _giza_same_area (const giza_step_t *a, const giza_step_t *b);   /* two fills */
int  _giza_image_is_opaque (cairo_surface_t *pixels);
int  _giza_drop_erased (giza_drawing_t *drawing);   /* what is before a clear; how many */
int  _giza_is_blank_clear (const giza_step_t *step);   /* no ink on a page with holes */
int  _giza_lines_of_curve (double x0, double y0, const cairo_path_data_t *p);   /* number */
double _giza_pen_radius (const giza_step_pen_t *pen);
int  _giza_count_marks (const giza_step_t *step);   /* what cairo draws one by one */

/* Where later steps leave holes. It is used while the steps are drawn in their order. */
typedef struct giza_holes giza_holes_t;
giza_holes_t *_giza_holes_create (const giza_drawing_t *drawing);  /* NULL to paint them */
int  _giza_holes_pass (giza_holes_t *holes, int step);  /* whether this step is a hole */
void _giza_holes_clip (giza_holes_t *holes, int step, cairo_t *context);
void _giza_holes_destroy (giza_holes_t *holes);         /* can be NULL */

/* A drawing that is drawn in parts, each with a context of its own. They are those of
 * _giza_drawing_replay when they are painted one over the other. */
typedef struct {
  const giza_drawing_t *drawing;
  giza_holes_t *holes;
  int next;                /* the step that the next part starts with */
  int on_image;            /* long lines are drawn in the way that is fast on pixels */
} giza_replay_t;
void _giza_replay_start (giza_replay_t *replay, const giza_drawing_t *drawing);
int  _giza_replay_part (giza_replay_t *replay, cairo_t *context, int most);  /* marks in it */
void _giza_replay_end (giza_replay_t *replay);

#endif
