/* giza - a scientific plotting library built on cairo
 *
 * PGQINF ('WRITE ERROR', ...), which says after a device is closed whether a
 * file could not be written. The calls that write it return nothing. An older
 * file is kept if there cannot be a new one.
 */
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-write-error.dir"

/* The size in bytes of the largest file that can be written while there is a
 * limit, which is less than that of the plot in any format */
#define LIMIT 1000

/* What is in a file that is there before a device is opened */
#define OLD_TEXT "an older plot\n"

/* The number of lines in the plot */
#define NLINES 500

typedef struct
{
  const char *name;       /* of the file */
  const char *second;     /* that of a second page, or NULL if it is in the same file */
  const char *type;
  int style;
} device_t;

static const device_t devices[] = {
  {"p.ps", NULL, "PS", GIZA_PAGE_STYLE_PGPLOT},
  {"p.pdf", NULL, "PDF", GIZA_PAGE_STYLE_PGPLOT},
  {"p.svg", "p.svg_2", "SVG", GIZA_PAGE_STYLE_PGPLOT},
  {"p.png", "p.png_2", "PNG", GIZA_PAGE_STYLE_PGPLOT},
  {"p.ps", NULL, "PS", GIZA_PAGE_STYLE_GIZA},
  {"p.pdf", NULL, "PDF", GIZA_PAGE_STYLE_GIZA},
  {"p.svg", "p_0001.svg", "SVG", GIZA_PAGE_STYLE_GIZA},
  {"p.png", "p_0001.png", "PNG", GIZA_PAGE_STYLE_GIZA},
  {"p.eps", "p_0001.eps", "EPS", GIZA_PAGE_STYLE_GIZA},
};
#define NDEVICES (sizeof (devices) / sizeof (devices[0]))

static void
set_limit (rlim_t size)
{
  struct rlimit limit;

  CHECK (getrlimit (RLIMIT_FSIZE, &limit) == 0);
  limit.rlim_cur = size;
  CHECK (setrlimit (RLIMIT_FSIZE, &limit) == 0);
}

/* Between these two calls there is a limit for files, and one of them has to
 * be too large */
static void
start_limit (void)
{
  catch_messages ();
  set_limit (LIMIT);
}

static void
end_limit (const char *file)
{
  char *text;

  set_limit (RLIM_INFINITY);
  text = caught_messages ();
  CHECK (count (text, "Error writing output file") >= 1 && count (text, file) >= 1);
  free (text);
}

static int
open_device (const device_t *device)
{
  char specification[64];

  CHECK (giza_set_page_style (device->style) == 0);
  snprintf (specification, sizeof (specification), "%s/%s", device->name, device->type);
  return cpgopen (specification);
}

/* A number from 0 to 1 without a pattern that a format could compress */
static float
next_number (void)
{
  static unsigned int state = 1;

  state = 1103515245u * state + 12345u;
  return (float) ((state >> 16) & 0x7fff) / 32767.f;
}

/* Draw something that is larger than the limit in any format */
static void
draw_lines (void)
{
  int i;

  cpgsvp (0.f, 1.f, 0.f, 1.f);
  cpgswin (0.f, 1.f, 0.f, 1.f);
  cpgmove (0.f, 0.f);
  for (i = 0; i < NLINES; i++)
    cpgdraw (next_number (), next_number ());
}

/* Whether the error is there, and starts with the name of the file */
static int
has_error (const char *item, const char *file)
{
  char value[256];
  int length = sizeof (value);

  cpgqinf (item, value, &length);
  CHECK (length == (int) strlen (value));
  return strncmp (value, file, strlen (file)) == 0
    && strncmp (value + strlen (file), ": ", 2) == 0
    && strlen (value) > strlen (file) + 2;
}

static int
has_no_error (void)
{
  char value[256] = "not changed";
  int length = sizeof (value);

  cpgqinf ("WRITE ERROR", value, &length);
  return length == 0 && value[0] == '\0';
}

/* The error is kept from when the device is closed until the next one is
 * opened */
static void
check_device (const device_t *device)
{
  char start[4];
  int length = sizeof (start);

  start_limit ();
  CHECK (open_device (device) > 0);
  draw_lines ();
  cpgclos ();
  end_limit (device->name);
  CHECK (has_error ("WRITE ERROR", device->name));
  CHECK (has_error ("write error", device->name));

  /* as much of it as there is room for */
  cpgqinf ("WRITE ERROR", start, &length);
  CHECK (length == 3 && strncmp (start, device->name, 3) == 0);

  CHECK (open_device (device) > 0);
  CHECK (has_no_error ());
  draw_lines ();
  cpgclos ();
  CHECK (has_no_error ());
}

/* If more than one file cannot be written the error is that of the first */
static void
check_two_pages (const device_t *device)
{
  if (!device->second)
    return;

  CHECK (open_device (device) > 0);
  draw_lines ();
  cpgpage ();
  start_limit ();
  draw_lines ();
  cpgpage ();
  draw_lines ();
  cpgclos ();
  end_limit (device->second);
  CHECK (has_error ("WRITE ERROR", device->second));
}

/* Opening a device does not hide the error of another one that is still open */
static void
check_two_devices (const device_t *pages, const device_t *other)
{
  int first;

  start_limit ();
  first = open_device (pages);
  draw_lines ();
  cpgpage ();
  end_limit (pages->name);

  CHECK (first > 0 && open_device (other) > 0);
  draw_lines ();
  cpgclos ();
  cpgslct (first);
  cpgclos ();
  CHECK (has_error ("WRITE ERROR", pages->name));

  CHECK (open_device (other) > 0);
  CHECK (has_no_error ());
  cpgclos ();
}

/* Cairo needs a temporary file for a PostScript plot. Without one there is no
 * new plot, and the file with an older one is not touched. */
static void
check_no_temporary_file (void)
{
  const device_t *device = &devices[0];
  const char *directory = getenv ("TMPDIR");
  char *saved = directory ? strdup (directory) : NULL;
  char *text;
  FILE *file = fopen (device->name, "w");

  CHECK (file && fputs (OLD_TEXT, file) >= 0 && fclose (file) == 0);

  setenv ("TMPDIR", "missing", 1);
  file = tmpfile ();
  if (file)
    /* the system does not use the variable, so there is nothing to check */
    fclose (file);
  else
    {
      catch_messages ();
      CHECK (open_device (device) > 0);
      draw_lines ();
      cpgclos ();
      text = caught_messages ();
      CHECK (count (text, device->name) == 1 && count (text, "\n") == 1);
      free (text);

      CHECK (has_error ("WRITE ERROR", device->name));
      text = slurp (device->name);
      CHECK (text && strcmp (text, OLD_TEXT) == 0);
      free (text);
    }

  if (saved)
    setenv ("TMPDIR", saved, 1);
  else
    unsetenv ("TMPDIR");
  free (saved);
}

int
main (void)
{
  size_t i;

  /* a file that is too large is then an error and not the end of the program */
  signal (SIGXFSZ, SIG_IGN);

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (has_no_error ());
  for (i = 0; i < NDEVICES; i++)
    {
      check_device (&devices[i]);
      check_two_pages (&devices[i]);
    }
  check_two_devices (&devices[2], &devices[1]);
  check_no_temporary_file ();
  return failures > 0;
}
