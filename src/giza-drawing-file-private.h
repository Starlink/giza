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
 * The list of steps that a PDF or SVG file carries: as bytes, and in the file.
 */
#ifndef GIZA_DRAWING_FILE_PRIVATE_H
#define GIZA_DRAWING_FILE_PRIVATE_H

#include "giza-drawing-private.h"
#include <stddef.h>
#include <stdint.h>

/* What the functions return that can fail; 0 if they do not */
#define GIZA_SAVED_DAMAGED 1     /* the list cannot be read, and nobody changed the file */
#define GIZA_SAVED_NEWER 2       /* this version of giza does not know the version of it */
#define GIZA_SAVED_FOREIGN 3     /* there is none, or the file is no longer as giza wrote it */
#define GIZA_SAVED_NO_MEMORY 4
#define GIZA_SAVED_TOO_MUCH 5    /* a list cannot have such pages, by giza-drawing-limits.c */
#define GIZA_SAVED_FONT_FILE 6   /* nor text in a font from a file, which others do not have */

/* The units of a recording in one of the device, as in _giza_page_begin */
#define GIZA_RECORDED_PER_UNIT 1.152

/* The pages of a file */
typedef struct {
  double width, height;          /* inches */
  giza_drawing_t *drawing;
} giza_saved_page_t;

typedef struct {
  int npages;
  giza_saved_page_t *pages;
} giza_saved_file_t;

/* A list as bytes, whose memory the caller frees. What is decoded is freed with
 * _giza_saved_free, and has at least one page. It is empty after an error. Only what is
 * written can be TOO_MUCH; a list that is read is DAMAGED then. Without a file these
 * two have the rules for an SVG file, which are the stricter ones. */
int _giza_saved_encode (const giza_saved_file_t *saved, unsigned char **data, size_t *length);
int _giza_saved_decode (const unsigned char *data, size_t length, giza_saved_file_t *saved);
void _giza_saved_free (giza_saved_file_t *saved);   /* also the drawings; leaves it empty */

/* The list in the bytes of a whole file. The type is that of the device, of which
 * GIZA_DEVICE_PDF, _VPDF, _SVG and _VSVG can have one. A file that gets a list is one that
 * cairo has completed; its memory can move, and the file stays as it was after an error. */
int _giza_saved_put (int type, unsigned char **file, size_t *length,
                     const giza_saved_file_t *saved);
int _giza_saved_get (int type, const unsigned char *file, size_t length,
                     giza_saved_file_t *saved);

/* What a font is but for its size and angle */
typedef struct {
  char *family;
  cairo_font_slant_t slant;
  cairo_font_weight_t weight;
} giza_face_t;

/* The most of these that a list can have */
#define GIZA_MAX_FACES 256

/* Elements of data in the largest path that is written without its place, which is more than a
 * marker has. Each step that has it gets a path of its own when it is read. */
#define GIZA_MAX_SHAPE 64

/* What it takes to draw the steps of a list. It is that of no page if all of it is 0. */
typedef struct {
  double bytes;                  /* of memory that all steps take, one after the other */
  double bytes_in_svg;           /* that an SVG file takes and others do not */
  double limit;                  /* the most that these can be, or 0 if that is not known */
  double kept;                   /* memory that there is as long as the list */
  double page;                   /* and until the current page is written */
  double page_in_svg;            /* and more than that in an SVG file */
  double step;                   /* and for one step of it, or to read a part of it */
  double most;                   /* the most that a page before it had, and one of its steps */
  double most_in_svg;            /* the same in an SVG file */
  double width, height;          /* of the page, in the units of the device */
  int is_bitmap;                 /* whether it is drawn on the pixels of a bitmap */
  uint64_t *drawn;               /* a hash table of the characters of each font of the page */
  size_t ndrawn, size;
  int nfaces;
  giza_face_t faces[GIZA_MAX_FACES];
} giza_costs_t;

int  _giza_is_sound_page (double width, double height);   /* inches */
int  _giza_is_sound_place (double x);              /* a coordinate */
int  _giza_is_sound_step (const giza_step_t *step);
void _giza_start_costs (giza_costs_t *costs, size_t length);
void _giza_start_page_costs (giza_costs_t *costs, double width, double height);
int  _giza_add_font_costs (giza_costs_t *costs, const giza_step_font_t *font);
void _giza_add_picture_costs (giza_costs_t *costs, int width, int height);
void _giza_add_record_costs (giza_costs_t *costs, size_t length, int has_points);
int  _giza_add_step_costs (giza_costs_t *costs, const giza_step_t *step, uint32_t font);
int  _giza_end_page_costs (giza_costs_t *costs, const giza_drawing_t *drawing);
void _giza_free_costs (giza_costs_t *costs);
int  _giza_costs_are_fine (const giza_costs_t *costs, int is_svg, size_t length);

/* Bytes that are added one after the other */
typedef struct {
  unsigned char *data;
  size_t length, size;           /* of what is there, and of the memory for it */
  int failed;                    /* something is missing, for lack of memory */
} giza_bytes_t;

/* The same for a file whose pages are added one by one, as each is completed, so that
 * their drawings do not have to be kept. It is empty if all of it is 0. */
typedef struct {
  int npages;
  giza_bytes_t pages;
  giza_costs_t costs;
  int refused;                   /* 0, or TOO_MUCH or FONT_FILE if a list cannot have them */
  int has_even_odd;              /* a step has this rule, which an older giza does not know */
} giza_saved_pages_t;

/* FNV-1a of some bytes, with the checksum of what is before them */
#define GIZA_CHECKSUM_START UINT32_C (2166136261)
uint32_t _giza_checksum (uint32_t sum, const unsigned char *data, size_t length);

int _giza_saved_add_page (giza_saved_pages_t *pages, const giza_saved_page_t *page);
int _giza_saved_put_pages (int type, unsigned char **file, size_t *length,
                           const giza_saved_pages_t *pages);
void _giza_saved_free_pages (giza_saved_pages_t *pages);

/* What giza-drawing-container.c and giza-screen-protocol.c share with giza-drawing-file.c */
int  _giza_is_svg (int type);    /* whether a device of this type writes SVG files */
giza_saved_pages_t _giza_add_pages (const giza_saved_file_t *saved);
int  _giza_put_list (giza_bytes_t *bytes, const giza_saved_pages_t *pages, int is_svg);
int  _giza_read_list (const unsigned char *data, size_t length, int is_svg,
                      giza_saved_file_t *saved);
int  _giza_reserve (giza_bytes_t *bytes, size_t length);    /* 0: no memory */
void _giza_put_bytes (giza_bytes_t *bytes, const void *data, size_t length);
void _giza_put_byte (giza_bytes_t *bytes, int value);
void _giza_put_32 (giza_bytes_t *bytes, uint32_t value);     /* the lowest byte first */
void _giza_put_real (giza_bytes_t *bytes, double value);
void _giza_set_32 (unsigned char *data, uint32_t value);     /* the same in 4 bytes */
uint32_t _giza_get_32 (const unsigned char *data);

/* What is left of some bytes. After an error every function returns 0, or NULL, and reads
 * nothing more, so that the error can be looked at later. A number that says how much there
 * is of something is compared with what is left before there is memory for it. */
typedef struct {
  const unsigned char *data;
  size_t left;
  int error;                     /* 0, or one of those above */
} giza_reader_t;

void _giza_reject (giza_reader_t *reader, int error);
const unsigned char *_giza_take (giza_reader_t *reader, size_t length);
giza_reader_t _giza_take_part (giza_reader_t *reader, size_t length);
int  _giza_read_byte (giza_reader_t *reader, int limit);     /* the most that it can be */
uint32_t _giza_read_32 (giza_reader_t *reader);
double _giza_read_real (giza_reader_t *reader);              /* always finite */

#endif
