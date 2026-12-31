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
 *
 * A file that a device adds to is read when that is opened, and once more when it is
 * closed, as other programs can add to it in the meantime. The new one is written beside it
 * and then takes its name, so that there is always a complete file. The old one is locked
 * from when it is read until then.
 *
 * Other programs can do the same at any time, also with a file that does not exist yet. So the
 * name of a file that is added to is only created in order to lock the file, and only removed
 * by the device that created it, while that has the lock and the file is still empty. Nothing
 * is created with that name when the device is opened.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-drivers-private.h"
#include "giza-io-private.h"
#include "giza-output-file-private.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef HAVE_FLOCK
#include <sys/file.h>
#endif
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
  int has_sharp_image;           /* so that each pixel of all images is an area in one color */
  size_t nmatched;               /* characters of IMAGE_ELEMENT at the end of what is written */
  giza_saved_pages_t pages;      /* what is drawn on them, if the file gets a list of that */
};

/* The file that the current device adds to, while it is closed */
struct giza_target
{
  FILE *file;                    /* the old one, which is locked until this is closed */
  char *path;                    /* where it is, and not where a link to it is */
  struct stat info;
  int is_locked;                 /* its file system has locks */
  int is_new;                    /* it was created here, so that there is one to lock */
  int is_kept;                   /* there is something in it, which stays if anything fails */
  int failed;                    /* something did */
};

/* Why a file cannot be added to if it is none of the GIZA_SAVED_ errors. An error of the
 * system is its errno with a minus sign. */
#define NOT_ORDINARY 100

/* How cairo starts an image in an SVG file, and what makes viewers show the pixels of one as
 * areas in one color. They let the colors run into each other without it. SVG 1.1 has the
 * first, and viewers that know the newer value take that. */
#define IMAGE_ELEMENT "<image "
#define WITH_AREAS "image-rendering=\"optimizeSpeed\" style=\"image-rendering:pixelated\" "

/* The name of a new file until it takes the place of the old one, as mkstemp needs it */
#define TEMPORARY_NAME "giza-XXXXXX"

/* The most symbolic links from one to the next that are followed */
#define MAX_LINKS 32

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
 * Keeps an error of the current device, unless there is one already
 */
void
_giza_set_write_error (const char *name, const char *reason)
{
  if (write_error[0] != '\0')
    return;

  snprintf (write_error, sizeof (write_error), "%s: %s", name, reason);
  write_error_device = id;
}

/**
 * Reports that a file of the current device could not be written. The first
 * such error is kept, as the calls that write files return nothing. If there is
 * a file that the device adds to, that is not replaced any more.
 */
void
_giza_keep_write_error (const char *name, const char *reason)
{
  giza_target_t *target = Dev[id].target;
  char text[sizeof (write_error)];

  if (target)
    target->failed = 1;
  snprintf (text, sizeof (text), "%s%s", reason,
            target && target->is_kept ? "; the file was not changed" : "");
  _giza_error ("giza_close_device", "Error writing output file \"%s\": %s", name, text);
  _giza_set_write_error (name, text);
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

/* Keeps the directory in which the current device is opened, and finds the path of a file that
 * is to be there */
static void
_giza_start_path (const char *name, char *path, size_t size)
{
  free (Dev[id].directory);
  Dev[id].directory = _giza_working_directory ();
  _giza_output_path (name, path, size);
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

  _giza_start_path (name, path, sizeof (path));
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

/* Writes some bytes, or keeps them until the file is opened, unless there is an error */
static void
_giza_put_output (giza_output_t *output, const void *data, size_t length)
{
  if (length == 0 || output->error)
    return;

  if (!output->file)
    _giza_hold_output (output, data, length);
  else if (fwrite (data, 1, length, output->file) != length)
    output->error = errno ? errno : EIO;
}

/* Called by cairo to write to a file. It can write an element in several parts. */
static cairo_status_t
_giza_write_output (void *closure, const unsigned char *data, unsigned int length)
{
  giza_output_t *output = closure;
  unsigned int i, start = 0;

  if (!output || output->error)
    return CAIRO_STATUS_WRITE_ERROR;

  for (i = 0; i < length && output->has_sharp_image; i++)
    {
      if (data[i] == IMAGE_ELEMENT[output->nmatched])
        output->nmatched++;
      else
        output->nmatched = data[i] == IMAGE_ELEMENT[0];
      if (output->nmatched == strlen (IMAGE_ELEMENT))
        {
          _giza_put_output (output, data + start, i + 1 - start);
          _giza_put_output (output, WITH_AREAS, strlen (WITH_AREAS));
          output->nmatched = 0;
          start = i + 1;
        }
    }
  _giza_put_output (output, data + start, length - start);
  return output->error ? CAIRO_STATUS_WRITE_ERROR : CAIRO_STATUS_SUCCESS;
}

/* Replaces the path of a symbolic link by that of the file which it leads to, and that need not
 * exist. Links to a directory in the path stay. Returns 0, or -1. */
static int
_giza_follow_links (char *path, size_t size)
{
  int i;

  for (i = 0; i < MAX_LINKS; i++)
    {
      char target[GIZA_MAX_PATH];
      const char *slash = strrchr (path, '/');
      const ssize_t length = readlink (path, target, sizeof (target));
      size_t start = 0;

      if (length < 0)
        /* another type of file, or none */
        return errno == EINVAL || errno == ENOENT ? 0 : -1;

      /* one that is relative is so to the directory of the link */
      if (slash && target[0] != '/')
        start = (size_t) (slash - path) + 1;
      if (start + (size_t) length >= size)
        {
          errno = ENAMETOOLONG;
          return -1;
        }
      memcpy (path + start, target, (size_t) length);
      path[start + (size_t) length] = '\0';
    }
  errno = ELOOP;
  return -1;
}

/* Creates a file with a name of its own beside another one, whose path is not that of a symbolic
 * link. Returns it, open to be written, or -1. */
static int
_giza_create_beside (const char *path, char *name, size_t size)
{
  const char *slash = strrchr (path, '/');
  const int length = slash ? (int) (slash - path) + 1 : 0;

  if ((size_t) snprintf (name, size, "%.*s" TEMPORARY_NAME, length, path) >= size)
    {
      errno = ENAMETOOLONG;
      return -1;
    }
  return mkstemp (name);
}

/* Whether a file can take the place of the one with some path, which need not exist. That is not
 * touched, and no other one is left. */
static int
_giza_can_replace (const char *path)
{
  char target[GIZA_MAX_PATH], name[GIZA_MAX_PATH];
  int file;

  snprintf (target, sizeof (target), "%s", path);
  if (_giza_follow_links (target, sizeof (target)) != 0)
    return 0;
  file = _giza_create_beside (target, name, sizeof (name));
  if (file < 0)
    return 0;
  close (file);
  unlink (name);
  return 1;
}

/* Reads the pages of a file that is open. There are none if it has no bytes. Returns 0, or why
 * nothing can be added to them. */
static int
_giza_read_pages (FILE *file, giza_saved_file_t *saved)
{
  unsigned char *data = NULL;
  size_t length = 0, size = 0;
  struct stat info;
  int error = 0;

  if (fstat (fileno (file), &info) != 0)
    return -errno;
  do
    {
      /* one byte more than there should be, to find the end */
      const size_t larger = length == 0 ? (size_t) info.st_size + 1 : 2 * size;
      unsigned char *longer = realloc (data, larger);

      if (!longer)
        error = GIZA_SAVED_NO_MEMORY;
      else
        {
          data = longer;
          size = larger;
          length += fread (data + length, 1, size - length, file);
          if (ferror (file))
            error = errno ? -errno : -EIO;
        }
    }
  while (!error && length == size);

  if (!error && length > 0)
    error = _giza_saved_get (Dev[id].type, data, length, saved);
  free (data);

  /* there is one page in each SVG file */
  if (!error && saved->npages > 1
      && (Dev[id].type == GIZA_DEVICE_SVG || Dev[id].type == GIZA_DEVICE_VSVG))
    {
      _giza_saved_free (saved);
      error = GIZA_SAVED_DAMAGED;
    }
  return error;
}

/**
 * Prepares the current device to add to a file, and reads its pages. There are none if it does
 * not exist or is empty.
 *
 * Returns 0, or -1 with a message if it cannot be added to. The file stays as it is.
 */
int
_giza_prepare_added_file (const char *name, giza_saved_file_t *saved)
{
  char path[GIZA_MAX_PATH];
  struct stat info;
  const char *reason;
  int error = 0;

  saved->npages = 0;
  saved->pages = NULL;
  _giza_start_path (name, path, sizeof (path));
  if (stat (path, &info) == 0 && !S_ISREG (info.st_mode))
    error = NOT_ORDINARY;
  else
    {
      /* another program can have removed it since, if that had created it to lock it */
      FILE *file = fopen (path, "r+b");

      if ((!file && errno != ENOENT) || !_giza_can_replace (path))
        error = -errno;
      else if (file)
        error = _giza_read_pages (file, saved);
      if (file)
        fclose (file);
    }

  switch (error)
    {
    case 0:
      return 0;
    case NOT_ORDINARY:
      reason = "which is not an ordinary file";
      break;
    case GIZA_SAVED_FOREIGN:
      reason = "which has no saved drawing: another program wrote or changed it, or the plot"
        " was too large to save";
      break;
    case GIZA_SAVED_DAMAGED:
      reason = "whose saved drawing cannot be read";
      break;
    case GIZA_SAVED_NEWER:
      reason = "which was written by a newer version of Giza";
      break;
    default:
      _giza_error ("giza_open_device", "Cannot open output file \"%s\": %s", name,
                   strerror (error < 0 ? -error : ENOMEM));
      return -1;
    }
  _giza_error ("giza_open_device", "Cannot add to \"%s\", %s. Delete it or give another name",
               name, reason);
  return -1;
}

/* Locks a file until it is closed, which waits for others that have locked it. Returns 0 if
 * its file system has no locks. */
static int
_giza_lock (FILE *file)
{
#ifdef HAVE_FLOCK
  int status;

  do
    status = flock (fileno (file), LOCK_EX);
  while (status != 0 && errno == EINTR);
  return status == 0;
#else
  (void) file;
  return 0;
#endif
}

/* Opens and locks the file with some path, and finds out where it is. It is created if there is
 * none, so that programs which start a file at the same time wait for each other too.
 *
 * Returns 0, or why nothing can be added to it. */
static int
_giza_lock_target (const char *path, giza_target_t *target)
{
  for (;;)
    {
      char place[GIZA_MAX_PATH];
      struct stat there;
      FILE *old;
      int file;

      snprintf (place, sizeof (place), "%s", path);
      target->is_new = 0;
      target->is_kept = 1;
      if (_giza_follow_links (place, sizeof (place)) != 0)
        return -errno;
      if (stat (place, &there) == 0 && !S_ISREG (there.st_mode))
        return NOT_ORDINARY;

      file = open (place, O_RDWR | O_NONBLOCK | O_CLOEXEC);
      if (file < 0 && errno == ENOENT)
        {
          target->is_kept = 0;
          file = open (place, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
          if (file < 0 && errno == EEXIST)
            /* another program was faster */
            continue;
          target->is_new = file >= 0;
        }
      if (file < 0)
        return -errno;

      target->file = fdopen (file, "r+b");
      target->path = strdup (place);
      if (!target->file || !target->path)
        {
          if (!target->file)
            close (file);
          return GIZA_SAVED_NO_MEMORY;
        }
      target->is_locked = _giza_lock (target->file);

      /* while this waited for the lock another program can have replaced or removed the file */
      if (fstat (file, &target->info) != 0)
        return -errno;
      if (stat (place, &there) == 0)
        {
          if (there.st_dev == target->info.st_dev && there.st_ino == target->info.st_ino)
            {
              target->is_kept = there.st_size > 0;
              return 0;
            }
        }
      else if (errno != ENOENT)
        return -errno;

      old = target->file;
      target->file = NULL;
      fclose (old);
      free (target->path);
      target->path = NULL;
    }
}

/* Closes the file that a device adds to, if there is one, whether there is a new one in its place
 * or not. It is removed if it was only created to be locked and is still there. That needs the
 * lock, without which another program could give its own file the name at the same moment. */
static void
_giza_close_target_of (int device)
{
  giza_target_t *target = Dev[device].target;
  struct stat there;

  if (!target)
    return;

  /* a jump out of this leaves nothing that could be closed twice */
  Dev[device].target = NULL;
  if (target->is_new && target->is_locked
      && stat (target->path, &there) == 0 && there.st_size == 0
      && there.st_dev == target->info.st_dev && there.st_ino == target->info.st_ino)
    unlink (target->path);
  if (target->file)
    fclose (target->file);
  free (target->path);
  free (target);
}

/**
 * Closes the file that the current device adds to
 */
void
_giza_close_target (void)
{
  _giza_close_target_of (id);
}

/**
 * Closes the files that a jump out of the function that closed a device has left. That ends the
 * lock of one that it added to, for which this program would wait if it added to that again, also
 * with another device that is open. What was not yet written to a new file would otherwise be
 * written when the program ends, which can be into another plot that has the same name.
 */
void
_giza_close_files_left (void)
{
  int i;

  for (i = 0; i < GIZA_MAX_DEVICES; i++)
    if (!Dev[i].deviceOpen)
      {
        giza_output_t *output = Dev[i].output;
        FILE *file = output ? output->file : NULL;

        if (file)
          {
            output->file = NULL;
            fclose (file);
          }
        _giza_close_target_of (i);
      }
}

/**
 * Locks the file that the current device adds to, and reads its pages. There are none if it is
 * new or empty.
 *
 * Returns 0, or -1 if it cannot be added to, which is kept as an error. It is closed then.
 */
int
_giza_open_target (const char *name, giza_saved_file_t *saved)
{
  char path[GIZA_MAX_PATH];
  const char *reason;
  int error = GIZA_SAVED_NO_MEMORY;

  saved->npages = 0;
  saved->pages = NULL;
  _giza_output_path (name, path, sizeof (path));
  Dev[id].target = calloc (1, sizeof (*Dev[id].target));
  if (Dev[id].target)
    error = _giza_lock_target (path, Dev[id].target);
  if (!error)
    error = _giza_read_pages (Dev[id].target->file, saved);

  switch (error)
    {
    case 0:
      if (!Dev[id].target->is_locked)
        _giza_warning ("giza_close_device", "\"%s\" is on a file system without locks, so "
                       "what another program adds to it at the same time can be lost", name);
      return 0;
    case NOT_ORDINARY:
      reason = "it is not an ordinary file now";
      break;
    case GIZA_SAVED_FOREIGN:
      reason = "it has no saved drawing now, as another program wrote or changed it";
      break;
    case GIZA_SAVED_DAMAGED:
      reason = "its saved drawing cannot be read now";
      break;
    case GIZA_SAVED_NEWER:
      reason = "a newer version of Giza has written it";
      break;
    default:
      reason = strerror (error < 0 ? -error : ENOMEM);
      break;
    }
  _giza_keep_write_error (name, reason);
  _giza_close_target ();
  return -1;
}

/* Gives a new file the permissions of another one. If the user cannot give it the same group,
 * its own one gets none. */
static int
_giza_copy_permissions (int file, const struct stat *info)
{
  mode_t mode = info->st_mode & 07777;
  struct stat now;

  if (fstat (file, &now) != 0)
    return -1;
  if (now.st_gid != info->st_gid && fchown (file, (uid_t) -1, info->st_gid) != 0)
    mode &= ~(mode_t) (S_ISGID | S_IRWXG);
  return (now.st_mode & 07777) == mode ? 0 : fchmod (file, mode);
}

/* Waits until a file is on the disk, if its file system can say so */
static int
_giza_sync (int file)
{
  return fsync (file) == 0 || errno == EINVAL || errno == ENOTSUP || errno == EOPNOTSUPP
    ? 0 : -1;
}

/* Writes what was held to a new file, which then takes the place of the one that is added to.
 * That stays as it is if anything fails. */
static void
_giza_replace_target (giza_output_t *output, const giza_target_t *target)
{
  char name[GIZA_MAX_PATH];
  const int created = _giza_create_beside (target->path, name, sizeof (name));
  FILE *file = created < 0 ? NULL : fdopen (created, "wb");
  int is_written = file && fwrite (output->held, 1, output->length, file) == output->length
    && fflush (file) == 0 && _giza_copy_permissions (created, &target->info) == 0
    && _giza_sync (created) == 0;

  if (!is_written)
    output->error = errno ? errno : EIO;
  if ((file ? fclose (file) : created < 0 ? 0 : close (created)) != 0 && is_written)
    output->error = errno ? errno : EIO;
  if (!output->error && rename (name, target->path) != 0)
    output->error = errno;
  if (output->error && created >= 0)
    unlink (name);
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

/**
 * Lets viewers show each pixel of the images as an area in one color, if the current device
 * writes an SVG file. Cairo writes the images when the surface is finished, so that this is
 * also for those that are drawn before the call.
 */
void
_giza_keep_images_sharp (void)
{
  if (Dev[id].output && _giza_is_svg (Dev[id].type))
    Dev[id].output->has_sharp_image = 1;
}

/* Forgets what is to be written to the file */
static void
_giza_free_output (void)
{
  giza_output_t *output = Dev[id].output;

  Dev[id].output = NULL;
  if (output)
    {
      free (output->held);
      _giza_saved_free_pages (&output->pages);
    }
  free (output);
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

/* Adds the list of what is drawn to the file, all of which is held. Returns whether that is to
 * be written. It is without a list if this fails, but not if it would replace a file that is
 * added to, as nothing could be added any more. */
static int
_giza_add_list (giza_output_t *output)
{
  const int error = _giza_saved_put_pages (Dev[id].type, &output->held, &output->length,
                                           &output->pages);

  if (error && Dev[id].target && Dev[id].target->is_kept)
    {
      _giza_keep_write_error (output->name,
                              error == GIZA_SAVED_FONT_FILE
                              ? "the plot has text in a font from a file, which cannot be saved"
                              : error == GIZA_SAVED_TOO_MUCH || error == GIZA_SAVED_NO_MEMORY
                              ? "the plot would be too large to save"
                              : "the new file does not have the form that was expected");
      return 0;
    }
  if (error)
    _giza_warning ("giza_close_device", "The file \"%s\" has no list of what is drawn, "
                   "without which nothing can be added to it: %s", output->name,
                   error == GIZA_SAVED_TOO_MUCH ? "it could take too much to draw it again"
                   : error == GIZA_SAVED_FONT_FILE ? "it has text in a font from a file"
                   : error == GIZA_SAVED_NO_MEMORY
                   ? cairo_status_to_string (CAIRO_STATUS_NO_MEMORY)
                   : "it does not have the form that was expected");
  return 1;
}

/**
 * Finishes and destroys a surface that _giza_create_output_surface has made, and
 * writes its file if asked to. If there already is an error, which for
 * PostScript is so if cairo cannot create its temporary file, a file that is
 * there stays as it is. So it does if there is one at the end of a file that gets a list,
 * as cairo has to complete that before it can be written. One that the device adds to is
 * replaced only if there has been no error at all.
 */
void
_giza_finish_output (cairo_surface_t *surface, int is_written)
{
  giza_output_t *output = Dev[id].output;
  const giza_target_t *target = Dev[id].target;
  const int has_list = output->pages.npages > 0;
  cairo_status_t status;

  if (has_list)
    cairo_surface_finish (surface);
  if (is_written && !output->error
      && cairo_surface_status (surface) == CAIRO_STATUS_SUCCESS
      && !(target && target->is_kept && target->failed)
      && (!has_list || _giza_add_list (output)))
    {
      if (target)
        _giza_replace_target (output, target);
      else
        _giza_start_output (output);
    }

  cairo_surface_finish (surface);
  status = cairo_surface_status (surface);
  cairo_surface_destroy (surface);

  if (output->file)
    {
      FILE *file = output->file;

      /* if a jump leaves this while it writes, the file can still be closed */
      if (fflush (file) != 0 && !output->error)
        output->error = errno ? errno : EIO;
      output->file = NULL;
      if (fclose (file) != 0 && !output->error)
        output->error = errno ? errno : EIO;
    }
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
