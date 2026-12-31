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
 */

#ifndef GIZA_OUTPUT_FILE_PRIVATE_H
#define GIZA_OUTPUT_FILE_PRIVATE_H

#include "giza-drawing-file-private.h"
#include <stddef.h>

/* Buffer sizes for the path of a directory, and of a file of a device in it */
#define GIZA_MAX_DIRECTORY 4096
#define GIZA_MAX_PATH (GIZA_MAX_DIRECTORY + GIZA_MAX_PAGE_NAME)

/* The files of the current device. Their names are those that it was given. */
int  _giza_prepare_output_file (const char *name);
void _giza_output_path (const char *name, char *path, size_t size);
int  _giza_output_file_exists (const char *name);
int  _giza_writes_blank_file (const char *name);

/* A file that the current device adds to, whose pages the caller frees. It is read when the
 * device is opened, and again when it is closed. From then on until _giza_close_target it is
 * locked, and a surface with its name replaces it when that is finished. */
int  _giza_prepare_added_file (const char *name, giza_saved_file_t *saved);
int  _giza_open_target (const char *name, giza_saved_file_t *saved);
void _giza_close_target (void);
void _giza_close_files_left (int device);   /* by a jump, when the device is not open any more */

/* What giza_query_device returns for "write error" */
void _giza_keep_write_error (const char *name, const char *reason);   /* prints it */
void _giza_set_write_error (const char *name, const char *reason);    /* does not */
const char *_giza_get_write_error (void);
void _giza_forget_write_error (void);

/* A surface whose file is opened and written when it is finished */
typedef cairo_surface_t *(*giza_create_surface_t) (cairo_write_func_t write, void *closure,
                                                   double width, double height);
cairo_surface_t *_giza_create_output_surface (const char *name, giza_create_surface_t create,
                                              double width, double height);
void _giza_keep_images_sharp (void);   /* all in an SVG file, until it is finished */
void _giza_save_page (void);   /* for the list in the file, after the page is painted */
void _giza_finish_output (cairo_surface_t *surface, int is_written);

/* The same for the surface of the current device, which is such a one for all of
 * Giza's own pages in a file but those of PNG */
int  _giza_create_output (const char *name, giza_create_surface_t create);
void _giza_rename_output (const char *old_name, const char *name);
void _giza_close_output (void);

#endif
