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
 * The file that a device writes: where it is, and whether it is written.
 *
 * It is checked when the device is opened, and written when its last page is
 * complete. Until then a file that is there stays as it is.
 */

#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-io-private.h"
#include "giza-output-file-private.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The file of a surface that cairo writes to a stream. It is opened when the
 * surface is finished, and what cairo writes before that is held in memory. */
struct giza_output
{
  char name[GIZA_MAX_PAGE_NAME];
  FILE *file;                    /* NULL until it is opened */
  unsigned char *held;
  size_t length, size;           /* of what is held, and of the memory for it */
  int error;                     /* errno of the first failure, or 0 */
  giza_saved_pages_t pages;      /* what is drawn on them, if the file gets a list of that */
};

/* The first file that could not be written, as "name: reason", or an empty
 * string, and the device that it belongs to */
static char write_error[GIZA_MAX_PAGE_NAME + 128];
static int write_error_device;

/* The working directory, which the caller frees. NULL if a file cannot be
 * found by its name, as when the program may not look into a directory above. */
static char *
_giza_working_directory (void)
{
  char path[GIZA_MAX_DIRECTORY];
  struct stat here, there;

  if (getcwd (path, sizeof (path)) && stat (".", &here) == 0
      && stat (path, &there) == 0
      && here.st_dev == there.st_dev && here.st_ino == there.st_ino)
    return strdup (path);
  return NULL;
}

/**
 * Reports that a file of the current device could not be written. The first
 * such error is kept, as the calls that write files return nothing.
 */
void
_giza_keep_write_error (const char *name, const char *reason)
{
  _giza_error ("giza_close_device", "Error writing output file \"%s\": %s",
               name, reason);
  if (write_error[0] != '\0')
    return;

  snprintf (write_error, sizeof (write_error), "%s: %s", name, reason);
  write_error_device = id;
}

/**
 * The error that is kept, or an empty string if there is none
 */
const char *
_giza_get_write_error (void)
{
  return write_error;
}

/**
 * Forgets the error that is kept, as the current device is being opened. An
 * error of another device that is still open has not been asked for yet, and stays.
 */
void
_giza_forget_write_error (void)
{
  if (write_error_device == id || !Dev[write_error_device].deviceOpen)
    write_error[0] = '\0';
}

/**
 * The path of a file of the current device. A name that is relative is so to
 * the directory in which the device was opened, where the program may no longer
 * be.
 */
void
_giza_output_path (const char *name, char *path, size_t size)
{
  if (name[0] == '/' || !Dev[id].directory)
    snprintf (path, size, "%s", name);
  else
    snprintf (path, size, "%s/%s", Dev[id].directory, name);
}

/**
 * Whether a file of the current device exists
 */
int
_giza_output_file_exists (const char *name)
{
  char path[GIZA_MAX_PATH];

  _giza_output_path (name, path, sizeof (path));
  return access (path, F_OK) == 0;
}

/* Whether a file that exists can be written. It is not changed. */
static int
_giza_can_write (const char *path, const struct stat *info)
{
  int file;

  /* opening a pipe would wait for its reader, and closing it end the reading */
  if (S_ISFIFO (info->st_mode))
    return access (path, W_OK) == 0;

  file = open (path, O_WRONLY | O_NOCTTY);
  if (file < 0)
    return 0;
  close (file);
  return 1;
}

/* Whether a file that does not exist can be created. None is left. */
static int
_giza_can_create (const char *path)
{
  struct stat info;
  char *target;
  int file = open (path, O_WRONLY | O_CREAT | O_EXCL, 0666);

  if (file >= 0)
    {
      close (file);
      unlink (path);
      return 1;
    }
  if (errno != EEXIST)
    return 0;

  /* another program was faster, or it is a link to a file that does not exist */
  if (stat (path, &info) == 0)
    return _giza_can_write (path, &info);
  file = open (path, O_WRONLY | O_CREAT, 0666);
  if (file < 0)
    return 0;
  close (file);
  target = realpath (path, NULL);
  if (target)
    unlink (target);
  free (target);
  return 1;
}

/**
 * Prepares the current device to write a file, which stays as it is for now.
 *
 * Returns 0, or -1 with a message if it cannot be written.
 */
int
_giza_prepare_output_file (const char *name)
{
  char path[GIZA_MAX_PATH];
  struct stat info;
  int ok;

  free (Dev[id].directory);
  Dev[id].directory = _giza_working_directory ();
  _giza_output_path (name, path, sizeof (path));

  if (stat (path, &info) == 0)
    ok = _giza_can_write (path, &info);
  else
    ok = errno == ENOENT && _giza_can_create (path);
  if (ok)
    return 0;

  _giza_error ("giza_open_device", "Cannot open output file \"%s\": %s",
               name, strerror (errno));
  return -1;
}

/**
 * Whether a file of the current device that has nothing to show is written: it
 * is if the page was erased, or was drawn on without a trace. If a page was only
 * started, the file is not to replace another.
 */
int
_giza_writes_blank_file (const char *name)
{
  return Dev[id].marked
    || (Dev[id].started && !_giza_output_file_exists (name));
}

/* Keeps what comes before the file is opened */
static void
_giza_hold_output (giza_output_t *output, const unsigned char *data, size_t length)
{
  if (length > output->size - output->length)
    {
      const size_t size = 2 * output->size + length;
      unsigned char *held = realloc (output->held, size);

      if (!held)
        {
          output->error = ENOMEM;
          return;
        }
      output->held = held;
      output->size = size;
    }
  memcpy (output->held + output->length, data, length);
  output->length += length;
}

/* Called by cairo to write to a file */
static cairo_status_t
_giza_write_output (void *closure, const unsigned char *data, unsigned int length)
{
  giza_output_t *output = closure;

  if (!output || output->error)
    return CAIRO_STATUS_WRITE_ERROR;

  if (!output->file)
    _giza_hold_output (output, data, length);
  else if (fwrite (data, 1, length, output->file) != length)
    output->error = errno ? errno : EIO;
  return output->error ? CAIRO_STATUS_WRITE_ERROR : CAIRO_STATUS_SUCCESS;
}

/* Opens the file, which replaces one that is there, and writes what was held */
static void
_giza_start_output (giza_output_t *output)
{
  char path[GIZA_MAX_PATH];

  _giza_output_path (output->name, path, sizeof (path));
  output->file = fopen (path, "wb");
  if (!output->file || (output->length > 0
                        && fwrite (output->held, 1, output->length, output->file)
                        != output->length))
    output->error = errno ? errno : EIO;
  free (output->held);
  output->held = NULL;
  output->length = output->size = 0;
}

/**
 * Creates a surface for a file of the current device with this name. The
 * function is that of cairo for a type of file that is written to a stream. As
 * with cairo's own functions, the surface has the status of an error if there
 * is one. Without memory for the output that is so when it is written to.
 */
cairo_surface_t *
_giza_create_output_surface (const char *name, giza_create_surface_t create,
                             double width, double height)
{
  giza_output_t *output = calloc (1, sizeof (*output));

  if (output)
    snprintf (output->name, sizeof (output->name), "%s", name);
  Dev[id].output = output;
  return create (_giza_write_output, output, width, height);
}

/* Forgets what is to be written to the file */
static void
_giza_free_output (void)
{
  if (Dev[id].output)
    {
      free (Dev[id].output->held);
      _giza_saved_free_pages (&Dev[id].output->pages);
    }
  free (Dev[id].output);
  Dev[id].output = NULL;
}

/**
 * Creates the surface of the current device, for a file with this name, in the
 * same way.
 *
 * Returns 0, or -1 with a message if it fails.
 */
int
_giza_create_output (const char *name, giza_create_surface_t create)
{
  cairo_status_t status;

  Dev[id].surface = _giza_create_output_surface (name, create,
                                                 Dev[id].width, Dev[id].height);
  status = Dev[id].output ? cairo_surface_status (Dev[id].surface)
                          : CAIRO_STATUS_NO_MEMORY;
  if (status == CAIRO_STATUS_SUCCESS)
    return 0;

  _giza_error ("giza_open_device", "Cannot create output file \"%s\": %s",
               name, cairo_status_to_string (status));
  cairo_surface_destroy (Dev[id].surface);
  Dev[id].surface = NULL;
  _giza_free_output ();
  return -1;
}

/**
 * Gives the file of the current device a new name if it has another one
 */
void
_giza_rename_output (const char *old_name, const char *name)
{
  giza_output_t *output = Dev[id].output;

  if (output && strcmp (output->name, old_name) == 0)
    snprintf (output->name, sizeof (output->name), "%s", name);
}

/**
 * Keeps the steps of the current page, which has just been painted on its file, for the
 * list that the file gets when it is finished. If this is done for one page of a file it has
 * to be done for each. Without memory for it, or for the steps, the file gets no list.
 */
void
_giza_save_page (void)
{
  const giza_saved_page_t page =
    { Dev[id].page.width, Dev[id].page.height, Dev[id].drawing };

  if (Dev[id].output)
    _giza_saved_add_page (&Dev[id].output->pages, &page);
}

/* Adds the list of what is drawn to the file, all of which is held. It is written without
 * one if this fails. */
static void
_giza_add_list (giza_output_t *output)
{
  const int error = _giza_saved_put_pages (Dev[id].type, &output->held, &output->length,
                                           &output->pages);

  if (error)
    _giza_warning ("giza_close_device", "The file \"%s\" has no list of what is drawn, "
                   "without which nothing can be added to it: %s", output->name,
                   error == GIZA_SAVED_TOO_MUCH ? "it could take too much to draw it again"
                   : error == GIZA_SAVED_FONT_FILE ? "it has text in a font from a file"
                   : error == GIZA_SAVED_NO_MEMORY
                   ? cairo_status_to_string (CAIRO_STATUS_NO_MEMORY)
                   : "it does not have the form that was expected");
}

/**
 * Finishes and destroys a surface that _giza_create_output_surface has made, and
 * writes its file if asked to. If there already is an error, which for
 * PostScript is so if cairo cannot create its temporary file, a file that is
 * there stays as it is. So it does if there is one at the end of a file that gets a list,
 * as cairo has to complete that before it can be written.
 */
void
_giza_finish_output (cairo_surface_t *surface, int is_written)
{
  giza_output_t *output = Dev[id].output;
  const int has_list = output->pages.npages > 0;
  cairo_status_t status;

  if (has_list)
    cairo_surface_finish (surface);
  if (is_written && !output->error
      && cairo_surface_status (surface) == CAIRO_STATUS_SUCCESS)
    {
      if (has_list)
        _giza_add_list (output);
      _giza_start_output (output);
    }

  cairo_surface_finish (surface);
  status = cairo_surface_status (surface);
  cairo_surface_destroy (surface);

  if (output->file && fclose (output->file) != 0 && !output->error)
    output->error = errno ? errno : EIO;
  if (output->error || status != CAIRO_STATUS_SUCCESS)
    _giza_keep_write_error (output->name,
                            output->error ? strerror (output->error)
                                          : cairo_status_to_string (status));
  _giza_free_output ();
}

/**
 * Does so with the surface of the current device. A file with nothing in it to
 * show may not be written.
 */
void
_giza_close_output (void)
{
  _giza_finish_output (Dev[id].surface, _giza_writes_blank_file (Dev[id].output->name));
  Dev[id].surface = NULL;
}
