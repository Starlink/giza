/* giza - a scientific plotting library built on cairo
 *
 * When a device writes its file. One on which nothing is drawn or erased leaves
 * the file that is there, and no file is changed before it can be completed: at the end
 * of its page if it has only one, and otherwise when the device is closed.
 */
#include "check.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-output-files.dir"

/* What is in the files that are there before a device is opened, and when they
 * were written: long ago */
#define OLD_TEXT "an older plot\n"
#define OLD_TIME 1000000000

/* What a file is afterwards */
enum
{
  NONE,       /* there is none */
  OLD,        /* that which was there, untouched */
  BLANK,      /* a complete document without the plot */
  PLOT,       /* a complete document with the plot */
  ERROR       /* anything else */
};
static const char *state_names[] = {
  "no file", "the old file", "a blank page", "a plot", "neither a plot nor blank"
};

typedef struct
{
  const char *name;       /* of the file */
  const char *pages[3];   /* the files of three pages, or NULL if they are all in one */
  const char *type;
  int style;
} device_t;

static const device_t devices[] = {
  {"p.ps", {NULL, NULL, NULL}, "CPS", GIZA_PAGE_STYLE_PGPLOT},
  {"p.ps", {NULL, NULL, NULL}, "PS", GIZA_PAGE_STYLE_PGPLOT},
  {"p.ps", {NULL, NULL, NULL}, "VCPS", GIZA_PAGE_STYLE_PGPLOT},
  {"p.pdf", {NULL, NULL, NULL}, "PDF", GIZA_PAGE_STYLE_PGPLOT},
  {"p.pdf", {NULL, NULL, NULL}, "VPDF", GIZA_PAGE_STYLE_PGPLOT},
  {"p.svg", {"p.svg", "p_2.svg", "p_3.svg"}, "SVG", GIZA_PAGE_STYLE_PGPLOT},
  {"p.svg", {"p.svg", "p_2.svg", "p_3.svg"}, "VSVG", GIZA_PAGE_STYLE_PGPLOT},
  {"p.png", {"p.png", "p_2.png", "p_3.png"}, "PNG", GIZA_PAGE_STYLE_PGPLOT},
  {"p.png", {"p.png", "p_2.png", "p_3.png"}, "TPNG", GIZA_PAGE_STYLE_PGPLOT},
  {"p.eps", {"p_0000.eps", "p_0001.eps", "p_0002.eps"}, "EPS", GIZA_PAGE_STYLE_PGPLOT},
  {"p.ps", {NULL, NULL, NULL}, "CPS", GIZA_PAGE_STYLE_GIZA},
  {"p.ps", {NULL, NULL, NULL}, "VCPS", GIZA_PAGE_STYLE_GIZA},
  {"p.pdf", {NULL, NULL, NULL}, "PDF", GIZA_PAGE_STYLE_GIZA},
  {"p.svg", {"p_0000.svg", "p_0001.svg", "p_0002.svg"}, "SVG", GIZA_PAGE_STYLE_GIZA},
  {"p.png", {"p_0000.png", "p_0001.png", "p_0002.png"}, "PNG", GIZA_PAGE_STYLE_GIZA},
  {"p.png", {"p_0000.png", "p_0001.png", "p_0002.png"}, "TPNG", GIZA_PAGE_STYLE_GIZA},
  {"p.eps", {"p_0000.eps", "p_0001.eps", "p_0002.eps"}, "EPS", GIZA_PAGE_STYLE_GIZA},
};
#define NDEVICES (sizeof (devices) / sizeof (devices[0]))

/* What a program does with a device after opening it, a letter for each call:
 * p PGPAGE, d draw, 0 draw in the background color, e PGERAS, u PGUPDT,
 * b PGBBUF and PGEBUF, w PGPAP, s PGSCR, PGSVP and PGSWIN, h PGHIST,
 * c PGCLOS, x end the program */
typedef struct
{
  const char *what;
  const char *calls;
  int fresh;              /* the file afterwards if there was none before */
  int kept;               /* the same if there was one */
  int pages;              /* how many pages it has if it is written */
} case_t;

static const case_t cases[] = {
  /* nothing is drawn */
  {"open and close", "c", NONE, OLD, 1},
  {"settings only", "sc", NONE, OLD, 1},
  {"flushed", "uc", NONE, OLD, 1},
  {"buffered", "bc", NONE, OLD, 1},
  {"size set", "wc", NONE, OLD, 1},
  {"page started", "pc", BLANK, OLD, 1},
  {"page started twice", "ppc", BLANK, OLD, 1},
  {"page started and flushed", "puc", BLANK, OLD, 1},
  {"never closed", "x", NONE, OLD, 1},
  {"page started, never closed", "px", NONE, OLD, 1},
  /* the page is erased */
  {"erased", "ec", BLANK, BLANK, 1},
  {"page started and erased", "pec", BLANK, BLANK, 1},
  {"erased and drawn", "edc", PLOT, PLOT, 1},
  {"cleared by a program", "0c", BLANK, BLANK, 1},
  /* there is a plot */
  {"drawn", "dc", PLOT, PLOT, 1},
  {"page started and drawn", "pdc", PLOT, PLOT, 1},
  {"a histogram", "hc", PLOT, PLOT, 1},
  {"size set and drawn", "wdc", PLOT, PLOT, 1},
  {"drawn, never closed", "pdx", NONE, OLD, 1},
  {"two pages", "pdpdc", PLOT, PLOT, 2},
};

static int
exists (const char *path)
{
  return access (path, F_OK) == 0;
}

/* Leave a file of long ago */
static void
write_old (const char *path)
{
  const struct timeval times[2] = { {OLD_TIME, 0}, {OLD_TIME, 0} };
  FILE *fp = fopen (path, "wb");

  CHECK (fp != NULL);
  if (!fp)
    return;
  fputs (OLD_TEXT, fp);
  fclose (fp);
  CHECK (utimes (path, times) == 0);
}

static int
ends_with (const char *text, size_t length, const char *end)
{
  while (length > 0 && text[length - 1] == '\n')
    length--;
  return length >= strlen (end)
    && memcmp (text + length - strlen (end), end, strlen (end)) == 0;
}

/* Whether an image has anything red, as the plot is */
static int
image_state (const char *path)
{
  cairo_surface_t *image = cairo_image_surface_create_from_png (path);
  int state = ERROR;

  if (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS)
    {
      const unsigned char *data = cairo_image_surface_get_data (image);
      const int stride = cairo_image_surface_get_stride (image);
      const int width = cairo_image_surface_get_width (image);
      const int height = cairo_image_surface_get_height (image);
      int x, y;

      state = BLANK;
      for (y = 0; y < height; y++)
        for (x = 0; x < width; x++)
          {
            unsigned int pixel;

            memcpy (&pixel, data + y * stride + 4 * x, sizeof (pixel));
            if ((pixel & 0xffffff) == 0xff0000)
              state = PLOT;
          }
    }
  cairo_surface_destroy (image);
  return state;
}

/* What a file is. What is on the pages of a PDF file is compressed, so one that
 * is complete is what it should be. */
static int
state_of (const char *path, int expected, int pages)
{
  char *text = slurp (path);
  struct stat info;
  size_t length;
  int state = ERROR;

  if (!text || stat (path, &info) != 0)
    {
      free (text);
      return exists (path) ? ERROR : NONE;
    }
  length = (size_t) info.st_size;

  if (strcmp (text, OLD_TEXT) == 0 && info.st_mtime == OLD_TIME)
    state = OLD;
  else if (strncmp (text, "%!PS", 4) == 0 && ends_with (text, length, "%%EOF"))
    {
      char line[32];

      snprintf (line, sizeof (line), "%%%%Pages: %d\n", pages);
      if (count (text, line) == 1)
        /* the plot is black on /PS */
        state = count (text, "\n1 0 0 rg\n") + count (text, "\n0 g\n") > 0 ? PLOT : BLANK;
    }
  else if (strncmp (text, "%PDF", 4) == 0 && ends_with (text, length, "%%EOF"))
    state = expected == PLOT ? PLOT : BLANK;
  else if (strncmp (text, "<?xml", 5) == 0 && ends_with (text, length, "</svg>"))
    state = count (text, "rgb(100%, 0%, 0%)") + count (text, "rgb(100%,0%,0%)") > 0
      ? PLOT : BLANK;
  else if (memcmp (text, "\211PNG", 4) == 0)
    state = image_state (path);
  free (text);
  return state;
}

static void
draw (int ci)
{
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., 1., 0., 1.);
  cpgsci (ci);
  cpgrect (0.25, 0.75, 0.25, 0.75);
}

static void
set_up (void)
{
  cpgscr (3, 0.2, 0.4, 0.6);
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (0., 10., 0., 10.);
  cpgslw (3);
  cpgsch (1.5);
}

static void
draw_histogram (void)
{
  const float data[] = { 1.f, 3.f, 3.f, 5.f, 7.f };

  cpgsci (2);
  cpgswin (0., 10., 0., 5.);
  cpghist (5, data, 0., 10., 5, 3);
}

static void
make_calls (const char *calls)
{
  for (; *calls; calls++)
    switch (*calls)
      {
      case 'p': cpgpage (); break;
      case 'd': draw (2); break;
      case '0': draw (0); break;
      case 'e': cpgeras (); break;
      case 'u': cpgupdt (); break;
      case 'b': cpgbbuf (); cpgebuf (); break;
      case 'w': cpgpap (5., 0.5); break;
      case 's': set_up (); break;
      case 'h': draw_histogram (); break;
      case 'c': cpgclos (); break;
      }
}

/* Open a device in its page style */
static int
open_device (const device_t *device)
{
  char specification[64];

  CHECK (giza_set_page_style (device->style) == 0);
  snprintf (specification, sizeof (specification), "%s/%s", device->name, device->type);
  return cpgopen (specification);
}

/* Run a program that opens a device and ends without closing it */
static void
run_unclosed (const device_t *device, const char *calls)
{
  const pid_t child = fork ();
  int status = 1;

  if (child == 0)
    {
      const int opened = open_device (device) > 0;

      make_calls (calls);
      _exit (!opened);
    }
  CHECK (child > 0 && waitpid (child, &status, 0) == child && status == 0);
}

static void
file_is (const device_t *device, const char *what, const char *path, int expected, int pages)
{
  const int state = state_of (path, expected, pages);

  if (state != expected)
    {
      fprintf (stderr, "%s style, /%s, %s: %s is %s, not %s\n",
               device->style == GIZA_PAGE_STYLE_PGPLOT ? "PGPLOT's" : "Giza's",
               device->type, what, path, state_names[state], state_names[expected]);
      failures++;
    }
}

/* Remove what a device may have written */
static void
remove_files (const device_t *device)
{
  int i;

  unlink (device->name);
  for (i = 0; i < 3 && device->pages[i]; i++)
    unlink (device->pages[i]);
}

/* Check the files of two pages, both with a plot. That without a number is not
 * one of them if the others have one. */
static void
two_pages_are (const device_t *device, const char *what, int other)
{
  if (!device->pages[0])
    {
      file_is (device, what, device->name, PLOT, 2);
      return;
    }
  file_is (device, what, device->pages[0], PLOT, 1);
  file_is (device, what, device->pages[1], PLOT, 1);
  if (strcmp (device->pages[0], device->name) != 0)
    file_is (device, what, device->name, other, 1);
}

/* One line of the table, for a file that is there already or not */
static void
check_case (const device_t *device, const case_t *test, int old)
{
  const int expected = old ? test->kept : test->fresh;
  char what[80];

  snprintf (what, sizeof (what), "%s, %s", test->what, old ? "file there" : "no file");
  remove_files (device);
  if (old)
    write_old (device->name);

  if (strchr (test->calls, 'x'))
    run_unclosed (device, test->calls);
  else
    {
      CHECK (open_device (device) > 0);
      make_calls (test->calls);
    }

  if (test->pages > 1)
    two_pages_are (device, what, old ? OLD : NONE);
  else
    {
      file_is (device, what, device->name, expected, 1);
      if (device->pages[1])
        file_is (device, what, device->pages[1], NONE, 1);
    }
}

/* A program that ends without closing the device, after some pages of which only the last
 * is not complete. If each page has a file, those of the others are there. A file for all
 * of them would not be complete, so there is none, and an older one stays. */
static void
check_unclosed_pages (const device_t *device, int pages, int old)
{
  char what[80];
  int i;

  snprintf (what, sizeof (what), "%d pages, never closed, %s", pages,
            old ? "file there" : "no file");
  remove_files (device);
  if (old)
    write_old (device->name);
  run_unclosed (device, pages == 2 ? "pdpdx" : "pdpdpdx");

  for (i = 0; i < 3 && device->pages[i]; i++)
    file_is (device, what, device->pages[i], i < pages - 1 ? PLOT : NONE, 1);
  if (!device->pages[0] || strcmp (device->pages[0], device->name) != 0)
    file_is (device, what, device->name, old ? OLD : NONE, 1);
}

/* Two devices with the same file. Only the one that is drawn on writes it, and
 * of two that are, that which is closed last. */
static void
check_twice (const device_t *device)
{
  int drawn, other, first;

  for (first = 0; first < 2; first++)
    {
      unlink (device->name);
      drawn = open_device (device);
      other = open_device (device);
      CHECK (drawn > 0 && other > 0);
      cpgslct (other);
      cpgpage ();
      cpgslct (drawn);
      cpgpage ();
      draw (2);
      cpgslct (first ? other : drawn);
      cpgclos ();
      cpgslct (first ? drawn : other);
      cpgclos ();
      file_is (device, "drawn on one of two devices", device->name, PLOT, 1);
    }

  drawn = open_device (device);
  other = open_device (device);
  cpgslct (drawn);
  draw (2);
  cpgslct (other);
  cpgeras ();
  cpgslct (drawn);
  cpgclos ();
  file_is (device, "two devices, first closed", device->name, PLOT, 1);
  cpgslct (other);
  cpgclos ();
  file_is (device, "two devices, both closed", device->name, BLANK, 1);
}

/* A device whose file cannot be written is not opened, and the message has the
 * name of the file. Nothing is made or changed. */
static void
check_refused (const device_t *device, const char *what, const char *file)
{
  device_t refused = *device;
  char *text;
  int opened;

  catch_messages ();
  refused.name = file;
  opened = open_device (&refused);
  if (opened > 0)
    cpgclos ();
  text = caught_messages ();
  if (opened > 0 || count (text, file) != 1 || count (text, "\n") != 1)
    {
      fprintf (stderr, "/%s, %s: %s, with the message: %s\n", device->type, what,
               opened > 0 ? "opened" : "not opened", text);
      failures++;
    }
  free (text);
}

static void
check_unwritable (const device_t *device)
{
  char inside[64];

  snprintf (inside, sizeof (inside), "missing/%s", device->name);
  check_refused (device, "directory missing", inside);
  CHECK (!exists ("missing"));

  /* the file name is that of a directory */
  snprintf (inside, sizeof (inside), "directory/%s", device->name);
  mkdir ("directory", 0777);
  mkdir (inside, 0777);
  check_refused (device, "name of a directory", inside);
  CHECK (rmdir (inside) == 0);

  /* nothing is refused to the superuser */
  if (geteuid () == 0)
    return;

  CHECK (chmod ("directory", 0555) == 0);
  check_refused (device, "directory protected", inside);
  CHECK (chmod ("directory", 0777) == 0);
  CHECK (!exists (inside));

  write_old (inside);
  CHECK (chmod (inside, 0444) == 0);
  check_refused (device, "file protected", inside);
  file_is (device, "file protected", inside, OLD, 1);
  unlink (inside);
}

/* If the file of the second page cannot be written, the message has the name of
 * that file, and the first page is there */
static void
check_second_page (const device_t *device)
{
  char *text;

  if (!device->pages[1])
    return;

  remove_files (device);
  mkdir (device->pages[1], 0777);
  catch_messages ();
  CHECK (open_device (device) > 0);
  make_calls ("pdpdc");
  text = caught_messages ();
  if (count (text, device->pages[1]) != 1 || count (text, "\n") != 1)
    {
      fprintf (stderr, "%s style, /%s: second page not written, with the message: %s\n",
               device->style == GIZA_PAGE_STYLE_GIZA ? "Giza's" : "PGPLOT's",
               device->type, text);
      failures++;
    }
  free (text);
  CHECK (rmdir (device->pages[1]) == 0);
  file_is (device, "second page not written", device->pages[0], PLOT, 1);
}

/* An error while a file is written is reported with its name: the system refuses more than
 * some bytes, or for a file of all pages, a directory has taken its name */
static void
check_write_error (const device_t *device)
{
  struct rlimit limit, small;
  int directory;

  CHECK (getrlimit (RLIMIT_FSIZE, &limit) == 0);
  small = limit;
  small.rlim_cur = 300;

  for (directory = 0; directory < (device->pages[0] ? 1 : 2); directory++)
    {
      char *text;

      remove_files (device);
      catch_messages ();
      CHECK (open_device (device) > 0);
      if (directory)
        CHECK (mkdir (device->name, 0777) == 0);
      else
        CHECK (setrlimit (RLIMIT_FSIZE, &small) == 0);
      make_calls (device->pages[0] ? "pdc" : "pdpdc");
      CHECK (setrlimit (RLIMIT_FSIZE, &limit) == 0);
      text = caught_messages ();
      if (count (text, device->name) != 1 || count (text, "\n") != 1)
        {
          fprintf (stderr, "%s style, /%s: %s, with the message: %s\n",
                   device->style == GIZA_PAGE_STYLE_GIZA ? "Giza's" : "PGPLOT's",
                   device->type, directory ? "name of a directory" : "file too large",
                   text);
          failures++;
        }
      free (text);
      if (directory)
        CHECK (rmdir (device->name) == 0);
    }
}

static sigjmp_buf way_out;

static void
jump_out (int number)
{
  (void) number;
  siglongjmp (way_out, 1);
}

/* The handler of a signal jumps out of closing a device while its file is written, and the program
 * goes on. The device is closed then, and the same file can be written again. */
static void
check_jump (const device_t *device)
{
  pid_t child;
  int status = 1, i;

  remove_files (device);
  fflush (stderr);
  child = fork ();
  if (child == 0)
    {
      struct rlimit limit, small;

      failures = 0;
      alarm (20);
      CHECK (getrlimit (RLIMIT_FSIZE, &limit) == 0);
      small = limit;
      small.rlim_cur = 300;
      CHECK (open_device (device) > 0);
      signal (SIGXFSZ, jump_out);
      if (sigsetjmp (way_out, 1) == 0)
        {
          /* this has to differ from the plot that is written then */
          cpgpage ();
          for (i = 0; i < 100; i++)
            {
              cpgmove (0.f, 0.01f * (float) i);
              cpgdraw (1.f, 0.01f * (float) (37 * i % 100));
            }
          CHECK (setrlimit (RLIMIT_FSIZE, &small) == 0);
          cpgclos ();
          fprintf (stderr, "/%s: nothing jumped\n", device->type);
          failures++;
        }
      CHECK (setrlimit (RLIMIT_FSIZE, &limit) == 0);
      cpgend ();
      CHECK (open_device (device) > 0);
      make_calls ("pdc");
      /* this writes what is left for files that are still open */
      exit (failures > 0);
    }
  CHECK (child > 0 && waitpid (child, &status, 0) == child && status == 0);

  /* a PNG file is one of cairo, which nobody can close after a jump */
  if (!strstr (device->type, "PNG"))
    file_is (device, "after a jump", device->name, PLOT, 1);
}

/* A plot is written through a symbolic link, whether its target exists or not,
 * and opening the device leaves no file there */
static void
check_link (const device_t *device)
{
  char target[64];

  snprintf (target, sizeof (target), "target-%s", device->name);
  unlink (device->name);
  unlink (target);
  CHECK (symlink (target, device->name) == 0);

  CHECK (open_device (device) > 0);
  file_is (device, "link to no file, opened", target, NONE, 1);
  cpgclos ();
  file_is (device, "link to no file, closed", target, NONE, 1);

  CHECK (open_device (device) > 0);
  draw (2);
  cpgclos ();
  file_is (device, "link to no file", target, PLOT, 1);

  write_old (target);
  CHECK (open_device (device) > 0);
  cpgpage ();
  cpgclos ();
  file_is (device, "link to a file", target, OLD, 1);
  unlink (device->name);
}

/* The file is where the program was when it opened the device */
static void
check_directory (const device_t *device)
{
  char path[64], name[64];
  int length = sizeof (name);

  remove_files (device);
  mkdir ("elsewhere", 0777);

  CHECK (open_device (device) > 0);
  CHECK (chdir ("elsewhere") == 0);
  cpgqinf ("FILE", name, &length);
  CHECK (strcmp (name, device->name) == 0);
  make_calls ("pdpdc");
  file_is (device, "in another directory", device->name, NONE, 1);
  CHECK (chdir ("..") == 0);
  two_pages_are (device, "directory changed", NONE);

  /* also if there is a file which is to be left alone */
  snprintf (path, sizeof (path), "elsewhere/%s", device->name);
  unlink (path);
  write_old (device->name);
  CHECK (open_device (device) > 0);
  CHECK (chdir ("elsewhere") == 0);
  make_calls ("pc");
  file_is (device, "in another directory", device->name, NONE, 1);
  CHECK (chdir ("..") == 0);
  file_is (device, "directory changed", device->name, OLD, 1);
}

int
main (void)
{
  size_t i, j;
  int pages;

  /* a file that is too large is then an error and not the end of the program */
  signal (SIGXFSZ, SIG_IGN);

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  for (i = 0; i < NDEVICES; i++)
    {
      for (j = 0; j < sizeof (cases) / sizeof (cases[0]); j++)
        {
          check_case (&devices[i], &cases[j], 0);
          check_case (&devices[i], &cases[j], 1);
        }
      for (pages = 2; pages <= 3; pages++)
        {
          check_unclosed_pages (&devices[i], pages, 0);
          check_unclosed_pages (&devices[i], pages, 1);
        }
      check_twice (&devices[i]);
      check_unwritable (&devices[i]);
      check_second_page (&devices[i]);
      check_write_error (&devices[i]);
      check_jump (&devices[i]);
      check_link (&devices[i]);
      check_directory (&devices[i]);
    }
  return failures > 0;
}
