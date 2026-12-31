/* giza - a scientific plotting library built on cairo
 *
 * /APPEND for PDF and SVG files in PGPLOT's page style: a device adds to the page that is in
 * the file, and whatever goes wrong the file is either the old one or the new one.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-drivers-private.h"

#include <cairo/cairo-pdf.h>
#include <cairo/cairo-svg.h>
#include <cpgplot.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <giza.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-append.dir"

/* The most seconds that a process of this test can take, and that one can wait for others */
#define MAX_SECONDS 50

/* How many lines each of two processes adds, with a device for each */
#define NLINES 20

/* How many processes start one file at the same time, and how many times */
#define NPROCESSES 8
#define NROUNDS 40

#define DELETE_IT ". Delete it or give another name\n"

/* A kind of file */
typedef struct
{
  int type;
  const char *name;              /* of the file, for both devices */
  const char *device, *upright;
  const char *extension;
} kind_t;

static const kind_t kinds[] = {
  { GIZA_DEVICE_PDF, "p.pdf", "PDF", "VPDF", ".pdf" },
  { GIZA_DEVICE_SVG, "p.svg", "SVG", "VSVG", ".svg" }
};
#define NKINDS (sizeof (kinds) / sizeof (kinds[0]))

typedef struct
{
  char *data;                    /* with a zero byte at the end, or NULL if there is no file */
  size_t length;
} bytes_t;

/*************************************************************
 *
 *  Files
 *
 *************************************************************/

static int
exists (const char *path)
{
  return access (path, F_OK) == 0;
}

static bytes_t
read_file (const char *name)
{
  bytes_t file = { slurp (name), 0 };
  struct stat info;

  if (file.data && stat (name, &info) == 0)
    file.length = (size_t) info.st_size;
  return file;
}

static void
write_file (const char *name, const void *data, size_t length)
{
  FILE *file = fopen (name, "wb");

  CHECK (file && fwrite (data, 1, length, file) == length && fclose (file) == 0);
}

/* Whether a file has the same bytes as before, which are freed */
static int
is_unchanged (const char *name, bytes_t before)
{
  bytes_t now = read_file (name);
  const int same = before.data && now.data && now.length == before.length
    && memcmp (now.data, before.data, now.length) == 0;

  free (before.data);
  free (now.data);
  return same;
}

/* The number of files in the current directory, without that of catch_messages */
static int
count_files (void)
{
  DIR *directory = opendir (".");
  const struct dirent *entry;
  int n = 0;

  CHECK (directory != NULL);
  while (directory && (entry = readdir (directory)))
    n += entry->d_name[0] != '.' && strcmp (entry->d_name, "messages.txt") != 0;
  if (directory)
    closedir (directory);
  return n;
}

/* Removes all files in the current directory */
static void
remove_files (void)
{
  DIR *directory = opendir (".");
  const struct dirent *entry;

  while (directory && (entry = readdir (directory)))
    if (entry->d_name[0] != '.')
      remove (entry->d_name);
  if (directory)
    closedir (directory);
  CHECK (count_files () == 0);
}

/* The pages in the list of a file, of which there are none if it has no list */
static giza_saved_file_t
read_pages (const kind_t *kind, const char *name)
{
  bytes_t file = read_file (name);
  giza_saved_file_t saved = { 0, NULL };

  CHECK (file.data && _giza_saved_get (kind->type, (unsigned char *) file.data, file.length,
                                       &saved) == 0);
  free (file.data);
  return saved;
}

/* The number of steps on the last page of a file, or only of those with some color index */
static int
count_steps (const kind_t *kind, const char *name, int colour)
{
  giza_saved_file_t saved = read_pages (kind, name);
  int i, n = 0;

  if (saved.npages > 0)
    {
      const giza_drawing_t *drawing = saved.pages[saved.npages - 1].drawing;

      for (i = 0; i < drawing->nsteps; i++)
        n += colour < 0 || drawing->steps[i].pen->colour_index == colour;
    }
  _giza_saved_free (&saved);
  return n;
}

static int
count_pages (const kind_t *kind, const char *name)
{
  giza_saved_file_t saved = read_pages (kind, name);
  const int npages = saved.npages;

  _giza_saved_free (&saved);
  return npages;
}

/* Whether the last page of a file has some size in inches */
static int
has_size (const kind_t *kind, const char *name, double width, double height)
{
  giza_saved_file_t saved = read_pages (kind, name);
  const giza_saved_page_t *page = saved.npages > 0 ? &saved.pages[saved.npages - 1] : NULL;
  const int same = page && fabs (page->width - width) < 1.e-9
    && fabs (page->height - height) < 1.e-9;

  if (page && !same)
    fprintf (stderr, "%s: %g by %g inches\n", name, page->width, page->height);
  _giza_saved_free (&saved);
  return same;
}

/* Removes what follows a word up to a character, as many times as it is there */
static void
remove_after (bytes_t *file, const char *word, char end)
{
  const size_t size = strlen (word);
  size_t i, n = 0;
  int removing = 0;

  for (i = 0; i < file->length; i++)
    {
      removing = removing && file->data[i] != end;
      if (!removing)
        file->data[n++] = file->data[i];
      if (!removing && n >= size && memcmp (file->data + n - size, word, size) == 0)
        removing = 1;
    }
  file->length = n;
}

/* Whether the first n bytes of a file end with a word */
static int
ends_with (const bytes_t *file, size_t n, const char *word)
{
  const size_t size = strlen (word);

  return n >= size && memcmp (file->data + n - size, word, size) == 0;
}

/* Removes the numbers from the names of elements, such as clip-12, or surface12 before Cairo
 * 1.17.6. Cairo goes on counting them from one file to the next. */
static void
remove_numbers (bytes_t *file)
{
  size_t i, n = 0;
  int removing = 0;

  for (i = 0; i < file->length; i++)
    {
      removing = isdigit ((unsigned char) file->data[i])
        && (removing || (n > 1 && file->data[n - 1] == '-'
                         && isalpha ((unsigned char) file->data[n - 2]))
            || ends_with (file, n, "surface") || ends_with (file, n, "image"));
      if (!removing)
        file->data[n++] = file->data[i];
    }
  file->length = n;
}

/* Whether two files show the same with the same marks, and have the same list. The dates in
 * them, and the checksums with those, can be different. */
static int
same_plots (const kind_t *kind, const char *a, const char *b)
{
  bytes_t files[2] = { read_file (a), read_file (b) };
  int i, same;

  for (i = 0; i < 2 && files[i].data; i++)
    if (kind->type == GIZA_DEVICE_PDF)
      {
        remove_after (&files[i], "Date (", ')');
        remove_after (&files[i], "/LastModified (", ')');
        remove_after (&files[i], "/Checksum <", '>');
      }
    else
      {
        remove_after (&files[i], " checksum=\"", '"');
        remove_numbers (&files[i]);
      }
  same = files[0].data && files[1].data && files[0].length == files[1].length
    && memcmp (files[0].data, files[1].data, files[0].length) == 0;
  free (files[0].data);
  free (files[1].data);
  return same;
}

/* The steps of the last page of a file on an image with 100 pixels to the inch */
static cairo_surface_t *
draw_file (const kind_t *kind, const char *name)
{
  giza_saved_file_t saved = read_pages (kind, name);
  const giza_saved_page_t *page = saved.npages > 0 ? &saved.pages[saved.npages - 1] : NULL;
  cairo_surface_t *image =
    cairo_image_surface_create (CAIRO_FORMAT_ARGB32, page ? (int) ceil (100. * page->width) : 1,
                                page ? (int) ceil (100. * page->height) : 1);
  cairo_t *context = cairo_create (image);

  cairo_scale (context, 0.1, 0.1);
  if (page)
    _giza_drawing_replay (page->drawing, context);
  CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
  cairo_destroy (context);
  cairo_surface_flush (image);
  _giza_saved_free (&saved);
  return image;
}

static int
same_pixels (const kind_t *kind, const char *a, const char *b)
{
  cairo_surface_t *first = draw_file (kind, a), *second = draw_file (kind, b);
  const int width = cairo_image_surface_get_width (first);
  const int height = cairo_image_surface_get_height (first);
  const size_t size = (size_t) cairo_image_surface_get_stride (first) * (size_t) height;
  const int same = width > 1 && width == cairo_image_surface_get_width (second)
    && height == cairo_image_surface_get_height (second)
    && memcmp (cairo_image_surface_get_data (first), cairo_image_surface_get_data (second),
               size) == 0;

  cairo_surface_destroy (first);
  cairo_surface_destroy (second);
  return same;
}

/*************************************************************
 *
 *  Devices
 *
 *************************************************************/

/* Opens a device with the window from 0 to 1 on all of the page */
static int
open_file (const char *name, const char *device, const char *option)
{
  char specification[128];
  int opened;

  snprintf (specification, sizeof (specification), "%s/%s%s", name, device, option);
  opened = cpgopen (specification);
  if (opened > 0)
    {
      cpgsvp (0.f, 1.f, 0.f, 1.f);
      cpgswin (0.f, 1.f, 0.f, 1.f);
    }
  return opened;
}

static int
open_again (const kind_t *kind)
{
  return open_file (kind->name, kind->device, "/APPEND");
}

/* A line that no other one is above, in a color of its own */
static void
draw_line (int colour, float y)
{
  cpgsci (colour);
  cpgmove (0.1f, y);
  cpgdraw (0.9f, y);
}

/* Adds a line to a file */
static void
add_line (const kind_t *kind, int colour, float y)
{
  CHECK (open_again (kind) > 0);
  draw_line (colour, y);
  cpgclos ();
}

/* Writes a file with a line in color 2 */
static void
write_plot (const kind_t *kind)
{
  CHECK (open_file (kind->name, kind->device, "") > 0);
  draw_line (2, 0.2f);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 2) == 1);
}

static int
has_error (const char *file)
{
  char value[512];
  int length = sizeof (value);

  cpgqinf ("WRITE ERROR", value, &length);
  return strncmp (value, file, strlen (file)) == 0;
}

static int
has_no_error (void)
{
  char value[512] = "not changed";
  int length = sizeof (value);

  cpgqinf ("WRITE ERROR", value, &length);
  return value[0] == '\0';
}

/* Closes the device, which has to give one message with some text, as the file could not be
 * written, and no other. The file has to have the bytes that it had before. */
static void
close_with_error (const kind_t *kind, const char *reason)
{
  const bytes_t before = read_file (kind->name);
  const int nfiles = count_files ();
  char *messages;

  catch_messages ();
  cpgclos ();
  messages = caught_messages ();
  if (count (messages, reason) != 1 || count (messages, kind->name) != 1
      || count (messages, "the file was not changed") != 1 || count (messages, "\n") != 1)
    {
      fprintf (stderr, "%s, not \"%s\" but: %s", kind->name, reason, messages);
      failures++;
    }
  free (messages);
  CHECK (has_error (kind->name));
  CHECK (is_unchanged (kind->name, before));
  CHECK (count_files () == nfiles);
}

/* The device cannot be opened, with one message that ends in some text, and the file has the
 * bytes that it had before */
static void
check_refused (const kind_t *kind, const char *file, const char *message)
{
  const bytes_t before = read_file (file);
  const int nfiles = count_files ();
  char *messages;
  int opened;

  catch_messages ();
  opened = open_file (file, kind->device, "/APPEND");
  if (opened > 0)
    cpgclos ();
  messages = caught_messages ();
  if (opened > 0 || count (messages, message) != 1 || count (messages, "\n") != 1)
    {
      fprintf (stderr, "%s, %s, not \"%s\" but: %s\n", file,
               opened > 0 ? "opened" : "not opened", message, messages);
      failures++;
    }
  free (messages);
  if (before.data)
    CHECK (is_unchanged (file, before));
  CHECK (count_files () == nfiles);
}

/*************************************************************
 *
 *  What is on the page
 *
 *************************************************************/

/* One of three parts of a plot, which goes over what the ones before it have drawn. Each of them
 * leaves the attributes as they are on a new device. */
static void
draw_part (int part)
{
  static const float transform[6] = { 0.1f, 0.1f, 0.f, 0.1f, 0.f, 0.1f };
  static const float x[3] = { 0.3f, 0.6f, 0.45f }, y[3] = { 0.5f, 0.55f, 0.9f };
  float image[24], xs[50], ys[50];
  int i;

  switch (part)
    {
    case 0:
      for (i = 0; i < 24; i++)
        image[i] = (float) (i % 7);
      cpgimag (image, 6, 4, 1, 6, 1, 4, 0.f, 6.f, transform);
      cpgsci (1);
      cpgsch (2.f);
      cpgptxt (0.5f, 0.8f, 20.f, 0.5f, "First \\gb\\u2\\d");
      cpgsch (1.f);
      break;
    case 1:
      cpgsci (4);
      cpgslw (5);
      cpgsls (2);
      cpgline (3, x, y);
      cpgsls (1);
      cpgsfs (3);
      cpgpoly (3, x, y);
      cpgsfs (1);
      cpgslw (1);
      break;
    default:
      /* a hole in all that is there */
      cpgsci (0);
      cpgrect (0.35f, 0.5f, 0.3f, 0.7f);
      for (i = 0; i < 50; i++)
        {
          xs[i] = 0.02f * (float) i;
          ys[i] = xs[i] * xs[i];
        }
      cpgsci (3);
      cpgpt (50, xs, ys, 17);
      break;
    }
}

/* Devices that are opened one after the other draw what one device does. They can begin with
 * PGPAGE, as every program for PGPLOT does. */
static void
check_parts (const kind_t *kind, int has_page)
{
  char whole[16];
  int i;

  remove_files ();
  snprintf (whole, sizeof (whole), "whole%s", kind->extension);
  CHECK (open_file (whole, kind->device, "") > 0);
  for (i = 0; i < 3; i++)
    draw_part (i);
  cpgclos ();

  for (i = 0; i < 3; i++)
    {
      CHECK (open_again (kind) > 0);
      if (has_page)
        cpgpage ();
      draw_part (i);
      cpgclos ();
      CHECK (has_no_error ());
    }
  CHECK (count_pages (kind, kind->name) == 1);
  CHECK (same_pixels (kind, whole, kind->name));
  CHECK (same_plots (kind, whole, kind->name));
  CHECK (count_files () == 2);
}

/* The first PGPAGE goes on with the page that is there, and each later one starts it again */
static void
check_pages (const kind_t *kind)
{
  bytes_t before;

  remove_files ();
  write_plot (kind);
  CHECK (open_again (kind) > 0);
  cpgpage ();
  draw_line (3, 0.3f);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 2) == 1 && count_steps (kind, kind->name, 3) == 1);

  CHECK (open_again (kind) > 0);
  cpgpage ();
  draw_line (4, 0.4f);
  cpgpage ();
  draw_line (5, 0.5f);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 5) == 1 && count_steps (kind, kind->name, -1) == 1);
  CHECK (count_pages (kind, kind->name) == 1 && count_files () == 1);

  /* also if nothing is drawn between them */
  CHECK (open_again (kind) > 0);
  cpgpage ();
  cpgpage ();
  draw_line (6, 0.6f);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 6) == 1 && count_steps (kind, kind->name, -1) == 1);

  /* a page on which nothing is drawn is not output, so the one before it stays */
  CHECK (open_again (kind) > 0);
  cpgpage ();
  draw_line (7, 0.7f);
  cpgpage ();
  cpgpage ();
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 6) == 1 && count_steps (kind, kind->name, 7) == 1);
  before = read_file (kind->name);
  CHECK (open_again (kind) > 0);
  cpgpage ();
  cpgpage ();
  cpgclos ();
  CHECK (is_unchanged (kind->name, before));

  /* what is drawn before the first PGPAGE stays as well */
  CHECK (open_again (kind) > 0);
  draw_line (8, 0.8f);
  cpgpage ();
  draw_line (9, 0.9f);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 7) == 1 && count_steps (kind, kind->name, 8) == 1);
  CHECK (count_steps (kind, kind->name, 9) == 1 && count_steps (kind, kind->name, -1) == 4);

  /* PGERAS clears the page at once */
  CHECK (open_again (kind) > 0);
  cpgeras ();
  draw_line (10, 0.1f);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 10) == 1 && count_steps (kind, kind->name, 9) == 0);
  CHECK (count_files () == 1);
}

/* With panels a new page starts after the last one */
static void
check_panels (const kind_t *kind)
{
  int i;

  remove_files ();
  write_plot (kind);
  CHECK (open_again (kind) > 0);
  cpgsubp (2, 1);
  for (i = 0; i < 2; i++)
    {
      cpgpage ();
      draw_line (3 + i, 0.3f);
    }
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 2) == 1 && count_steps (kind, kind->name, 3) == 1);
  CHECK (count_steps (kind, kind->name, 4) == 1);

  CHECK (open_again (kind) > 0);
  cpgsubp (2, 1);
  for (i = 0; i < 3; i++)
    {
      cpgpage ();
      draw_line (5 + i, 0.3f);
    }
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 7) == 1 && count_steps (kind, kind->name, -1) == 1);

  /* the first PGPAGE goes on to the second panel, and the next one starts a clear page */
  CHECK (open_again (kind) > 0);
  cpgsubp (2, 1);
  cpgpanl (1, 1);
  cpgpage ();
  draw_line (8, 0.3f);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 7) == 1 && count_steps (kind, kind->name, 8) == 1);

  CHECK (open_again (kind) > 0);
  cpgsubp (2, 1);
  cpgpanl (1, 1);
  for (i = 0; i < 2; i++)
    {
      cpgpage ();
      draw_line (9 + i, 0.3f);
    }
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 10) == 1 && count_steps (kind, kind->name, -1) == 1);
}

/* Only the last page of a PDF file is added to */
static void
check_earlier_pages (void)
{
  const kind_t *kind = &kinds[0];
  giza_saved_file_t before, after;
  int i;

  remove_files ();
  CHECK (open_file (kind->name, kind->device, "") > 0);
  for (i = 0; i < 3; i++)
    {
      cpgpap (5.f + (float) i, 0.5f);
      cpgpage ();
      cpgsvp (0.f, 1.f, 0.f, 1.f);
      draw_part (i);
    }
  cpgclos ();
  before = read_pages (kind, kind->name);
  CHECK (before.npages == 3);

  add_line (kind, 5, 0.5f);
  after = read_pages (kind, kind->name);
  CHECK (after.npages == 3);
  for (i = 0; i < 3 && before.npages == 3 && after.npages == 3; i++)
    {
      const giza_drawing_t *a = before.pages[i].drawing, *b = after.pages[i].drawing;
      int j, same = 1;

      CHECK (before.pages[i].width == after.pages[i].width
             && before.pages[i].height == after.pages[i].height);
      CHECK (b->nsteps == a->nsteps + (i == 2));
      for (j = 0; j < a->nsteps && j < b->nsteps; j++)
        same = same && _giza_same_step (&a->steps[j], &b->steps[j]);
      CHECK (same);
    }
  _giza_saved_free (&before);
  _giza_saved_free (&after);
}

/* The page keeps its size as long as there is something on it */
static void
check_sizes (const kind_t *kind)
{
  char *messages;
  float x1, x2, y1, y2;

  remove_files ();
  write_plot (kind);
  CHECK (has_size (kind, kind->name, 10.5, 7.8));
  setenv ("PGPLOT_PS_WIDTH", "4000", 1);
  setenv ("PGPLOT_PS_HEIGHT", "6000", 1);
  CHECK (open_again (kind) > 0);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  CHECK (fabsf (x2 - 10.5f) < 1.e-4f && fabsf (y2 - 7.8f) < 1.e-4f);
  draw_line (3, 0.3f);
  cpgclos ();
  CHECK (has_size (kind, kind->name, 10.5, 7.8));
  CHECK (count_steps (kind, kind->name, 2) == 1 && count_steps (kind, kind->name, 3) == 1);

  /* also with the device for an upright page */
  CHECK (open_file (kind->name, kind->upright, "/APPEND") > 0);
  draw_line (4, 0.4f);
  cpgclos ();
  CHECK (has_size (kind, kind->name, 10.5, 7.8) && count_steps (kind, kind->name, -1) == 3);

  /* and if the program asks for another size, but not if that is the same */
  catch_messages ();
  CHECK (open_again (kind) > 0);
  cpgpap (10.5f, 7.8f / 10.5f);
  draw_line (5, 0.5f);
  cpgpap (5.f, 1.f);
  cpgpage ();
  draw_line (6, 0.6f);
  cpgclos ();
  messages = caught_messages ();
  CHECK (count (messages, "keeps its size") == 1 && count (messages, "\n") == 1);
  free (messages);
  CHECK (has_size (kind, kind->name, 10.5, 7.8) && count_steps (kind, kind->name, -1) == 5);

  /* a page that is cleared can get another one */
  CHECK (open_again (kind) > 0);
  cpgpage ();
  cpgpage ();
  cpgpap (5.f, 1.f);
  cpgpage ();
  draw_line (7, 0.7f);
  cpgclos ();
  CHECK (has_size (kind, kind->name, 5., 5.) && count_steps (kind, kind->name, -1) == 1);

  /* one that is empty in the file has that of the device, whether it was erased or is white
   * all over */
  CHECK (open_again (kind) > 0);
  cpgeras ();
  cpgclos ();
  CHECK (has_size (kind, kind->name, 5., 5.));
  add_line (kind, 8, 0.8f);
  CHECK (has_size (kind, kind->name, 6., 4.) && count_steps (kind, kind->name, 8) == 1);
  setenv ("PGPLOT_PS_WIDTH", "3000", 1);
  CHECK (open_again (kind) > 0);
  cpgsci (0);
  cpgrect (0.f, 1.f, 0.f, 1.f);
  cpgclos ();
  CHECK (has_size (kind, kind->name, 6., 4.) && count_steps (kind, kind->name, -1) == 0);
  add_line (kind, 9, 0.9f);
  CHECK (has_size (kind, kind->name, 6., 3.) && count_steps (kind, kind->name, -1) == 1);

  unsetenv ("PGPLOT_PS_WIDTH");
  unsetenv ("PGPLOT_PS_HEIGHT");
}

/* Without /APPEND the plot is a new one */
static void
check_replaced (const kind_t *kind)
{
  remove_files ();
  write_plot (kind);
  add_line (kind, 3, 0.3f);
  CHECK (open_file (kind->name, kind->device, "") > 0);
  draw_line (4, 0.4f);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 4) == 1 && count_steps (kind, kind->name, -1) == 1);
  add_line (kind, 5, 0.5f);
  CHECK (count_steps (kind, kind->name, 4) == 1 && count_steps (kind, kind->name, 5) == 1);
}

/* If nothing is drawn the file is not even written again */
static void
check_nothing (const kind_t *kind)
{
  struct stat before, after;
  bytes_t file;

  remove_files ();
  write_plot (kind);
  file = read_file (kind->name);
  CHECK (stat (kind->name, &before) == 0);
  CHECK (open_again (kind) > 0);
  cpgclos ();
  CHECK (open_again (kind) > 0);
  cpgpage ();
  cpgsci (5);
  cpgsvp (0.2f, 0.8f, 0.2f, 0.8f);
  cpgupdt ();
  cpgclos ();
  CHECK (stat (kind->name, &after) == 0 && before.st_ino == after.st_ino);
  CHECK (is_unchanged (kind->name, file));

  /* a file that does not exist is written as without /APPEND */
  remove_files ();
  CHECK (open_again (kind) > 0);
  CHECK (count_files () == 0);
  cpgclos ();
  CHECK (count_files () == 0);
  CHECK (open_again (kind) > 0);
  cpgpage ();
  cpgclos ();
  CHECK (count_steps (kind, kind->name, -1) == 0 && count_files () == 1);

  /* and an empty one is as good as none */
  write_file (kind->name, "", 0);
  add_line (kind, 3, 0.3f);
  CHECK (count_steps (kind, kind->name, 3) == 1 && count_steps (kind, kind->name, -1) == 1);
}

/* Giza's own pages and other files are written as without /APPEND */
static void
check_ignored (void)
{
  static const char *const devices[] = { "p.ps/PS/APPEND", "p.png/PNG/APPEND" };
  size_t i;

  remove_files ();
  for (i = 0; i < 2; i++)
    {
      char name[16];
      bytes_t file;

      snprintf (name, sizeof (name), "%.*s", (int) (strchr (devices[i], '/') - devices[i]),
                devices[i]);
      write_file (name, "an older plot", 13);
      CHECK (cpgopen (devices[i]) > 0);
      draw_line (3, 0.3f);
      cpgclos ();
      file = read_file (name);
      CHECK (file.length > 13 && count (file.data, "an older plot") == 0);
      free (file.data);
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  for (i = 0; i < NKINDS; i++)
    {
      write_file (kinds[i].name, "an older plot", 13);
      CHECK (open_again (&kinds[i]) > 0);
      draw_line (3, 0.3f);
      cpgclos ();
      CHECK (has_no_error ());
    }
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
}

/*************************************************************
 *
 *  Files that cannot be added to
 *
 *************************************************************/

/* A file that cairo writes for another program */
static void
write_foreign (const kind_t *kind)
{
  cairo_surface_t *surface = kind->type == GIZA_DEVICE_PDF
    ? cairo_pdf_surface_create (kind->name, 200., 100.)
    : cairo_svg_surface_create (kind->name, 200., 100.);
  cairo_t *context = cairo_create (surface);

  cairo_move_to (context, 10., 10.);
  cairo_line_to (context, 90., 90.);
  cairo_stroke (context);
  cairo_destroy (context);
  cairo_surface_destroy (surface);
}

/* A plot of Giza that has no list */
static void
write_without_list (const kind_t *kind)
{
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  CHECK (open_file (kind->name, kind->device, "") > 0);
  draw_line (2, 0.2f);
  cpgclos ();
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
}

/* A plot of which half is missing, as when a disk was full */
static void
write_half (const kind_t *kind)
{
  bytes_t file;

  write_plot (kind);
  file = read_file (kind->name);
  write_file (kind->name, file.data, file.length / 2);
  free (file.data);
}

/* A plot with version 3 of the list, which is in the last byte of this text or, as base 64, in
 * its last character */
static void
write_newer (const kind_t *kind)
{
  const char *start = kind->type == GIZA_DEVICE_PDF ? "GIZADRAW\1" : "R0laQURSQVcB";
  const size_t length = strlen (start);
  bytes_t file;
  size_t i;

  write_plot (kind);
  file = read_file (kind->name);
  for (i = 0; i + length < file.length && memcmp (file.data + i, start, length) != 0; i++)
    ;
  CHECK (i + length < file.length);
  if (i + length < file.length)
    {
      file.data[i + length - 1] += 2;
      write_file (kind->name, file.data, file.length);
    }
  free (file.data);
}

typedef struct
{
  void (*write) (const kind_t *kind);
  const char *message;           /* at the end of that when the device is opened */
  const char *reason;            /* if the file has become so when it is closed */
} refused_t;

#define NO_LIST "which has no saved drawing: another program wrote or changed it, or the plot was" \
  " too large to save" DELETE_IT
#define NO_LIST_NOW "it has no saved drawing now"

static const refused_t refused[] = {
  { write_foreign, NO_LIST, NO_LIST_NOW },
  { write_without_list, NO_LIST, NO_LIST_NOW },
  { write_half, NO_LIST, NO_LIST_NOW },
  { write_newer, "which was written by a newer version of Giza" DELETE_IT,
    "a newer version of Giza has written it" },
};
#define NREFUSED (sizeof (refused) / sizeof (refused[0]))

static void
check_unreadable (const kind_t *kind)
{
  char message[256];
  size_t i;

  for (i = 0; i < NREFUSED; i++)
    {
      int device;

      remove_files ();
      refused[i].write (kind);
      snprintf (message, sizeof (message), "Cannot add to \"%s\", %s", kind->name,
                refused[i].message);
      check_refused (kind, kind->name, message);

      /* the file is so only when the device is closed */
      remove_files ();
      write_plot (kind);
      device = open_again (kind);
      CHECK (device > 0);
      draw_line (3, 0.3f);
      CHECK (rename (kind->name, "other") == 0);
      refused[i].write (kind);
      cpgslct (device);
      close_with_error (kind, refused[i].reason);
    }

  remove_files ();
  snprintf (message, sizeof (message), "Cannot add to \"%s\", which is not an ordinary file%s",
            kind->name, DELETE_IT);
  CHECK (mkfifo (kind->name, 0666) == 0);
  {
    const int nfiles = count_files ();
    char *messages;

    catch_messages ();
    CHECK (open_again (kind) <= 0);
    messages = caught_messages ();
    CHECK (count (messages, message) == 1 && count (messages, "\n") == 1);
    free (messages);
    CHECK (count_files () == nfiles);
  }
  remove_files ();
  CHECK (mkdir (kind->name, 0777) == 0);
  check_refused (kind, kind->name, message);
  remove_files ();
}

/* A step that a list cannot have, such as a letter of ten inches, leaves the file as it is. If
 * there is none, the plot is written without a list. */
static void
check_limits (const kind_t *kind)
{
  int is_new;

  for (is_new = 0; is_new < 2; is_new++)
    {
      remove_files ();
      if (!is_new)
        write_plot (kind);
      CHECK (open_again (kind) > 0);
      draw_line (3, 0.3f);
      cpgsch (60.f);
      cpgptxt (0.1f, 0.1f, 0.f, 0.f, "I");
      if (is_new)
        {
          char *messages;

          catch_messages ();
          cpgclos ();
          messages = caught_messages ();
          CHECK (count (messages, "has no list of what is drawn") == 1);
          CHECK (count (messages, "\n") == 1);
          free (messages);
          CHECK (has_no_error () && exists (kind->name) && count_files () == 1);
        }
      else
        {
          close_with_error (kind, "the plot would be too large to save");
          add_line (kind, 4, 0.4f);
          CHECK (count_steps (kind, kind->name, 2) == 1);
          CHECK (count_steps (kind, kind->name, 4) == 1);
        }
    }
}

/* If cairo cannot draw something that is added, the error has cairo's own reason. The images
 * have a matrix that puts all pixels in one place, and more columns than cairo can draw. */
static void
check_errors (const kind_t *kind)
{
  static const float no_place[6] = { 0.f }, place[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };
  static const float data[32768] = { 1.f };
  const int width = sizeof (data) / sizeof (data[0]);

  remove_files ();
  write_plot (kind);
  CHECK (open_again (kind) > 0);
  cpggray (data, 2, 2, 1, 2, 1, 2, 1.f, 0.f, no_place);
  close_with_error (kind, cairo_status_to_string (CAIRO_STATUS_INVALID_MATRIX));

  CHECK (open_again (kind) > 0);
  cpgswin (0.5f, (float) width + 0.5f, 0.5f, 1.5f);
  cpggray (data, width, 1, 1, width, 1, 1, 1.f, 0.f, place);
  close_with_error (kind, cairo_status_to_string (CAIRO_STATUS_INVALID_SIZE));

  add_line (kind, 4, 0.4f);
  CHECK (has_no_error ());
  CHECK (count_steps (kind, kind->name, 2) == 1 && count_steps (kind, kind->name, 4) == 1);
}

/*************************************************************
 *
 *  How the file is replaced
 *
 *************************************************************/

static void
set_limit (rlim_t size)
{
  struct rlimit limit;

  CHECK (getrlimit (RLIMIT_FSIZE, &limit) == 0);
  limit.rlim_cur = size;
  CHECK (setrlimit (RLIMIT_FSIZE, &limit) == 0);
}

/* The system refuses the last byte of the new file */
static void
check_full_disk (const kind_t *kind)
{
  bytes_t file;

  remove_files ();
  write_plot (kind);
  add_line (kind, 3, 0.3f);
  file = read_file (kind->name);
  write_plot (kind);

  CHECK (open_again (kind) > 0);
  draw_line (3, 0.3f);
  set_limit (file.length - 1);
  close_with_error (kind, strerror (EFBIG));
  set_limit (RLIM_INFINITY);

  /* with one byte more it fits */
  CHECK (open_again (kind) > 0);
  CHECK (has_no_error ());
  draw_line (3, 0.3f);
  set_limit (file.length);
  cpgclos ();
  set_limit (RLIM_INFINITY);
  CHECK (has_no_error () && count_steps (kind, kind->name, 3) == 1);

  /* and nothing is left of a file that is new */
  remove_files ();
  CHECK (open_again (kind) > 0);
  draw_line (3, 0.3f);
  set_limit (100);
  catch_messages ();
  cpgclos ();
  free (caught_messages ());
  set_limit (RLIM_INFINITY);
  CHECK (has_error (kind->name) && count_files () == 0);
  free (file.data);
}

/* A link stays one, and the file that it leads to is replaced, with the permissions of the old
 * one */
static void
check_link (const kind_t *kind)
{
  struct stat info;
  char target[32];

  remove_files ();
  snprintf (target, sizeof (target), "below/target%s", kind->extension);
  CHECK (mkdir ("below", 0777) == 0);
  CHECK (symlink (target, kind->name) == 0);
  write_plot (kind);
  CHECK (chmod (target, 0640) == 0);
  add_line (kind, 3, 0.3f);
  CHECK (lstat (kind->name, &info) == 0 && S_ISLNK (info.st_mode));
  CHECK (lstat (target, &info) == 0 && S_ISREG (info.st_mode));
  CHECK ((info.st_mode & 07777) == 0640);
  CHECK (count_steps (kind, target, 2) == 1 && count_steps (kind, target, 3) == 1);

  /* one that leads nowhere yet */
  CHECK (unlink (target) == 0);
  add_line (kind, 4, 0.4f);
  CHECK (lstat (kind->name, &info) == 0 && S_ISLNK (info.st_mode));
  CHECK (count_steps (kind, target, 4) == 1 && count_steps (kind, target, -1) == 1);
  CHECK (count_files () == 2);

  /* a new file has the permissions that any other has */
  unlink (kind->name);
  add_line (kind, 4, 0.4f);
  CHECK (stat (target, &info) == 0);
  {
    const mode_t mode = info.st_mode;

    CHECK (stat (kind->name, &info) == 0 && info.st_mode == mode);
  }
  unlink (target);
  CHECK (rmdir ("below") == 0);
}

/* If the new file cannot have the group of the old one, its own group gets no rights. This
 * needs a file with a group that the user cannot give to a file here. One in /tmp is such a
 * file where new files get the group of their directory, as on macOS. Otherwise nothing is
 * checked. */
static void
check_group (const kind_t *kind)
{
  char elsewhere[] = "/tmp/test-append-XXXXXX";
  const int file = mkstemp (elsewhere);
  struct stat old, now;
  bytes_t plot;

  if (file < 0)
    return;
  close (file);
  remove_files ();
  CHECK (chown (".", (uid_t) -1, getegid ()) == 0);
  write_plot (kind);
  if (stat (elsewhere, &old) == 0 && stat (kind->name, &now) == 0
      && now.st_gid != old.st_gid && chown (kind->name, (uid_t) -1, old.st_gid) != 0)
    {
      plot = read_file (kind->name);
      write_file (elsewhere, plot.data, plot.length);
      free (plot.data);
      CHECK (chmod (elsewhere, 0664) == 0);
      if (rename (elsewhere, kind->name) == 0)
        {
          add_line (kind, 3, 0.3f);
          CHECK (count_steps (kind, kind->name, 3) == 1);
          CHECK (stat (kind->name, &now) == 0 && now.st_gid != old.st_gid);
          CHECK ((now.st_mode & 07777) == 0604);
        }
    }
  unlink (elsewhere);
}

/* It is an error when the device is opened if the file cannot be replaced later */
static void
check_protected (const kind_t *kind)
{
  char path[32], message[128];

  /* nothing is refused to the superuser */
  if (geteuid () == 0)
    return;

  remove_files ();
  CHECK (mkdir ("below", 0777) == 0);
  write_plot (kind);
  snprintf (path, sizeof (path), "below/%s", kind->name);
  CHECK (rename (kind->name, path) == 0);
  snprintf (message, sizeof (message), "Cannot open output file \"%s\": %s\n", path,
            strerror (EACCES));

  CHECK (chmod ("below", 0555) == 0);
  check_refused (kind, path, message);
  CHECK (chmod ("below", 0777) == 0);

  CHECK (chmod (path, 0444) == 0);
  check_refused (kind, path, message);
  CHECK (chmod (path, 0666) == 0);
  unlink (path);

  /* there is no file, by its own name and by that of a link to it from another directory */
  CHECK (chmod ("below", 0555) == 0);
  check_refused (kind, path, message);
  CHECK (symlink (path, kind->name) == 0);
  snprintf (message, sizeof (message), "Cannot open output file \"%s\": %s\n", kind->name,
            strerror (EACCES));
  check_refused (kind, kind->name, message);
  CHECK (unlink (kind->name) == 0);
  CHECK (chmod ("below", 0777) == 0);
  CHECK (rmdir ("below") == 0);
}

/* What another device has done to the file in the meantime is there */
static void
check_changed (const kind_t *kind)
{
  int first, second;

  remove_files ();
  write_plot (kind);
  first = open_again (kind);
  draw_line (3, 0.3f);
  second = open_again (kind);
  draw_line (4, 0.4f);
  cpgslct (first);
  cpgclos ();
  cpgslct (second);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 3) == 1 && count_steps (kind, kind->name, 4) == 1);
  CHECK (count_steps (kind, kind->name, -1) == 3);

  /* there is no file any more */
  CHECK (open_again (kind) > 0);
  draw_line (5, 0.5f);
  CHECK (unlink (kind->name) == 0);
  cpgclos ();
  CHECK (has_no_error ());
  CHECK (count_steps (kind, kind->name, 5) == 1 && count_steps (kind, kind->name, -1) == 1);

  /* there was none, and the page is large enough for both plots */
  remove_files ();
  first = open_again (kind);
  draw_line (3, 0.3f);
  setenv ("PGPLOT_PS_WIDTH", "9000", 1);
  setenv ("PGPLOT_PS_HEIGHT", "6000", 1);
  second = open_again (kind);
  unsetenv ("PGPLOT_PS_WIDTH");
  unsetenv ("PGPLOT_PS_HEIGHT");
  draw_line (4, 0.4f);
  cpgclos ();
  cpgslct (first);
  cpgclos ();
  CHECK (count_steps (kind, kind->name, 3) == 1 && count_steps (kind, kind->name, 4) == 1);
  CHECK (has_size (kind, kind->name, 10.5, 9.));
}

/*************************************************************
 *
 *  Several processes
 *
 *************************************************************/

/* Waits for a process, but not forever, and returns its status */
static int
wait_for (pid_t child)
{
  const struct timespec moment = { 0, 5000000 };
  const time_t end = time (NULL) + MAX_SECONDS;
  int status = -1;
  pid_t done;

  if (child <= 0)
    return -1;
  while ((done = waitpid (child, &status, WNOHANG)) == 0 && time (NULL) <= end)
    nanosleep (&moment, NULL);
  if (done == child)
    return status;
  kill (child, SIGKILL);
  waitpid (child, &status, 0);
  fprintf (stderr, "a process took too long\n");
  return -1;
}

/* Starts a process that adds lines to a file as soon as it can read a byte, or there is no
 * other that could write one */
static pid_t
start_lines (const kind_t *kind, int colour, int nlines, const int start[2])
{
  const pid_t child = fork ();
  char byte;
  int i;

  if (child != 0)
    return child;

  alarm (MAX_SECONDS);
  failures = 0;
  close (start[1]);
  CHECK (read (start[0], &byte, 1) >= 0);
  for (i = 0; i < nlines; i++)
    {
      add_line (kind, colour, (float) (NPROCESSES * i + colour) / (NPROCESSES * (nlines + 2)));
      CHECK (has_no_error ());
    }
  _exit (failures > 0);
}

/* Two programs add to the same file, one after the other or at the same time. There is none to
 * begin with. */
static void
check_processes (const kind_t *kind, int at_once)
{
  pid_t children[2];
  int start[2], i;

  remove_files ();
  fflush (stderr);
  CHECK (pipe (start) == 0);
  for (i = 0; i < 2; i++)
    {
      children[i] = start_lines (kind, 2 + i, NLINES, start);
      if (!at_once)
        {
          CHECK (write (start[1], "x", 1) == 1);
          CHECK (wait_for (children[i]) == 0);
        }
    }
  close (start[0]);
  close (start[1]);
  for (i = 0; i < 2 && at_once; i++)
    CHECK (wait_for (children[i]) == 0);

  CHECK (count_steps (kind, kind->name, 2) == NLINES);
  CHECK (count_steps (kind, kind->name, 3) == NLINES);
  CHECK (count_steps (kind, kind->name, -1) == 2 * NLINES);
  CHECK (count_pages (kind, kind->name) == 1 && count_files () == 1);
}

/* Many programs start the same file, which can also be the one that a link leads to. Each of
 * them opens its device, and what each has drawn is there. */
static void
check_new_file (const kind_t *kind)
{
  pid_t children[NPROCESSES];
  int start[2], round, i, nfailed = 0;

  for (round = 0; round < NROUNDS; round++)
    {
      const int is_link = round % 2, before = failures;

      remove_files ();
      if (is_link)
        CHECK (symlink ("target", kind->name) == 0);
      fflush (stderr);
      CHECK (pipe (start) == 0);
      for (i = 0; i < NPROCESSES; i++)
        children[i] = start_lines (kind, 2 + i, 1, start);
      close (start[0]);
      close (start[1]);
      for (i = 0; i < NPROCESSES; i++)
        CHECK (wait_for (children[i]) == 0);

      for (i = 0; i < NPROCESSES; i++)
        CHECK (count_steps (kind, kind->name, 2 + i) == 1);
      CHECK (count_steps (kind, kind->name, -1) == NPROCESSES);
      CHECK (count_files () == 1 + is_link);
      nfailed += failures > before;
    }
  if (nfailed > 0)
    fprintf (stderr, "%s: %d of %d rounds failed\n", kind->name, nfailed, NROUNDS);
}

/* A program is killed when all but the last byte of the new file is there. The old file is as
 * before, and can be added to. */
static void
check_killed (const kind_t *kind)
{
  bytes_t before, file;
  pid_t child;
  int status;

  remove_files ();
  write_plot (kind);
  add_line (kind, 3, 0.3f);
  file = read_file (kind->name);
  write_plot (kind);
  before = read_file (kind->name);

  fflush (stderr);
  child = fork ();
  if (child == 0)
    {
      const struct rlimit none = { 0, 0 };

      alarm (MAX_SECONDS);
      setrlimit (RLIMIT_CORE, &none);
      signal (SIGXFSZ, SIG_DFL);
      open_again (kind);
      draw_line (3, 0.3f);
      set_limit (file.length - 1);
      cpgclos ();
      _exit (0);
    }
  status = wait_for (child);
  CHECK (WIFSIGNALED (status) && WTERMSIG (status) == SIGXFSZ);
  CHECK (is_unchanged (kind->name, before));
  CHECK (count_files () == 2);

  add_line (kind, 4, 0.4f);
  CHECK (has_no_error ());
  CHECK (count_steps (kind, kind->name, 2) == 1 && count_steps (kind, kind->name, 4) == 1);
  CHECK (count_steps (kind, kind->name, -1) == 2);
  free (file.data);
}

static sigjmp_buf way_out;

static void
jump_out (int number)
{
  (void) number;
  siglongjmp (way_out, 1);
}

/* The handler of a signal jumps out of closing a device while the new file is written. That one
 * stays, but the old one is as it was, and this program can add to it again: it does not wait for
 * the lock that it had itself. */
static void
check_jump (const kind_t *kind)
{
  bytes_t before;
  pid_t child;

  remove_files ();
  write_plot (kind);
  before = read_file (kind->name);

  fflush (stderr);
  child = fork ();
  if (child == 0)
    {
      struct rlimit limit;

      failures = 0;
      alarm (MAX_SECONDS);
      CHECK (getrlimit (RLIMIT_FSIZE, &limit) == 0);
      CHECK (open_again (kind) > 0);
      draw_line (3, 0.3f);
      signal (SIGXFSZ, jump_out);
      if (sigsetjmp (way_out, 1) == 0)
        {
          set_limit (before.length / 2);
          cpgclos ();
          failures++;
        }
      set_limit (limit.rlim_cur);
      CHECK (is_unchanged (kind->name, before));
      CHECK (count_files () == 2);
      cpgend ();
      add_line (kind, 4, 0.4f);
      CHECK (has_no_error ());
      exit (failures > 0);
    }
  CHECK (wait_for (child) == 0);
  CHECK (count_steps (kind, kind->name, 2) == 1 && count_steps (kind, kind->name, 4) == 1);
  CHECK (count_steps (kind, kind->name, 3) == 0 && count_steps (kind, kind->name, -1) == 2);
}

/* Two devices of a program add to the same file. A jump out of closing the first one leaves its lock,
 * for which the program does not wait when it closes the second one. */
static void
check_jump_of_two (const kind_t *kind)
{
  bytes_t before;
  pid_t child;

  remove_files ();
  write_plot (kind);
  before = read_file (kind->name);

  fflush (stderr);
  child = fork ();
  if (child == 0)
    {
      struct rlimit limit;
      int first, second;

      failures = 0;
      alarm (MAX_SECONDS / 5);
      CHECK (getrlimit (RLIMIT_FSIZE, &limit) == 0);
      first = open_again (kind);
      draw_line (3, 0.3f);
      second = open_again (kind);
      draw_line (4, 0.4f);
      CHECK (first > 0 && second > 0);
      cpgslct (first);
      signal (SIGXFSZ, jump_out);
      if (sigsetjmp (way_out, 1) == 0)
        {
          set_limit (before.length / 2);
          cpgclos ();
          failures++;
        }
      set_limit (limit.rlim_cur);
      cpgslct (second);
      cpgclos ();
      CHECK (has_no_error ());
      exit (failures > 0);
    }
  CHECK (wait_for (child) == 0);
  CHECK (count_steps (kind, kind->name, 2) == 1 && count_steps (kind, kind->name, 4) == 1);
  CHECK (count_steps (kind, kind->name, 3) == 0 && count_steps (kind, kind->name, -1) == 2);
  free (before.data);
}

int
main (void)
{
  size_t i;
  int j;

  /* a file that is too large is an error and not the end of the program */
  signal (SIGXFSZ, SIG_IGN);

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }
  unsetenv ("PGPLOT_PS_WIDTH");
  unsetenv ("PGPLOT_PS_HEIGHT");
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);

  for (i = 0; i < NKINDS; i++)
    {
      for (j = 0; j < 2; j++)
        check_parts (&kinds[i], j);
      check_pages (&kinds[i]);
      check_panels (&kinds[i]);
      check_sizes (&kinds[i]);
      check_replaced (&kinds[i]);
      check_nothing (&kinds[i]);
      check_unreadable (&kinds[i]);
      check_limits (&kinds[i]);
      check_errors (&kinds[i]);
      check_full_disk (&kinds[i]);
      check_link (&kinds[i]);
      check_group (&kinds[i]);
      check_protected (&kinds[i]);
      check_changed (&kinds[i]);
      for (j = 0; j < 2; j++)
        check_processes (&kinds[i], j);
      check_new_file (&kinds[i]);
      check_killed (&kinds[i]);
      check_jump (&kinds[i]);
      check_jump_of_two (&kinds[i]);
    }
  check_earlier_pages ();
  check_ignored ();
  return failures > 0;
}
