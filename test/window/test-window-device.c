/* giza - a scientific plotting library built on cairo
 *
 * The devices that draw in windows of the window program: /GWM and /XSERVE, whose windows stay
 * when the program has ended, and /XWINDOW unless that is Giza's own X window.
 *
 * Most checks start this program again with a device and a list of what to do with it. What it
 * says is in a file then, and what it has drawn in the picture of the window.
 */
#define TEST_NAME "test-window-device"
#include "window-programs.h"
#include "every-step.h"
#include "giza-drivers-private.h"
#include "giza-driver-xw-private.h"

#include <locale.h>

/* A plot in a file and in a window can differ in this part of the pixels */
#define MAX_DIFFERENT 0.01

/* Seconds from the start of a program that draws many markers until all of them are shown */
#define MANY_MARKERS "250000"
#define MANY_SECONDS 5.

/* The samples of a line that has so many pieces that it takes cairo long to draw all of them */
#define LONG_LINE 20000

#define PNG_FILE "test-window-device.png"
#define PROMPT "Press RETURN"

/*************************************************************
 *
 *  This program with arguments
 *
 *************************************************************/

/* The coordinates of the world are the pixels of the page, with y downwards */
static void
use_pixels (void)
{
  float x1, x2, y1, y2;

  cpgsvp (0.f, 1.f, 0.f, 1.f);
  cpgqvsz (3, &x1, &x2, &y1, &y2);
  cpgswin (0.f, x2, y2, 0.f);
}

/* A line that count_lines finds */
static void
line_across (int number)
{
  const float y = (float) (FIRST_ROW + ROWS_PER_LINE * number) + 0.5f;

  draw_line (0.f, y, 20000.f, y);
}

/* One of three parts of a plot, each of which sets all that it needs: axes with labels and an
 * image, lines with all patterns, and markers with an area in the color of the paper. */
static void
draw_part (int part)
{
  float x[200], y[200], image[40 * 30];
  const float tr[6] = { 5.8f, 0.1f, 0.f, -0.95f, 0.f, 0.06f };
  int i, symbol;

  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
  cpgswin (0.f, 10.f, -1.1f, 1.1f);
  if (part == 1)
    {
      for (i = 0; i < 40 * 30; i++)
        image[i] = (float) (i % 40) * (float) (i / 40);
      cpgbox ("BCNST", 0.f, 0, "BCNST", 0.f, 0);
      cpglab ("Time (s)", "Flux 10\\u-3\\d", "\\frA plot \\fiwith \\fnlines and \\ga");
      cpgimag (image, 40, 30, 1, 40, 1, 30, 0.f, 1131.f, tr);
    }
  for (i = 0; i < 200; i++)
    x[i] = 0.05f * (float) i;
  for (symbol = 1; symbol <= 5 && part == 2; symbol++)
    {
      for (i = 0; i < 200; i++)
        y[i] = sinf (x[i] + 0.3f * (float) symbol);
      cpgsci (symbol);
      cpgsls (symbol);
      cpgslw (symbol);
      cpgline (200, x, y);
    }
  cpgsls (1);
  cpgslw (1);
  for (symbol = -4; symbol < 40 && part == 3; symbol++)
    {
      cpgsci (1 + (symbol + 4) % 15);
      cpgpt1 (0.5f + 0.2f * (float) (symbol + 4), -0.8f, symbol);
    }
  if (part == 3)
    {
      cpgsci (0);
      cpgrect (1.f, 2.f, -0.2f, 0.2f);
    }
  cpgsci (1);
}

static void
draw_plot (void)
{
  int part;

  for (part = 1; part <= 3; part++)
    draw_part (part);
}

/* The page with steps of every kind */
static void
draw_steps (void)
{
  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
  cpgswin (0.f, 1.f, 0.f, 1.f);
  draw_page ();
}

/* A line through many samples of noise, in part outside of the viewport */
static void
draw_long_line (void)
{
  static float x[LONG_LINE], y[LONG_LINE];
  unsigned int noise = 1;
  int i;

  for (i = 0; i < LONG_LINE; i++)
    {
      noise = noise * 1103515245u + 12345u;
      x[i] = (float) i / LONG_LINE;
      y[i] = (float) (noise >> 16 & 0x7fff) / 32768.f;
    }
  cpgsvp (0.0625f, 0.9371f, 0.1234f, 0.8765f);
  cpgswin (0.01f, 1.02f, 0.05f, 0.98f);
  cpgslw (2);
  cpgline (LONG_LINE, x, y);
  cpgslw (1);
}

/* Small markers all over the page */
static void
draw_markers (int n)
{
  float *x = malloc ((size_t) n * sizeof (*x)), *y = malloc ((size_t) n * sizeof (*y));
  int i;

  for (i = 0; i < n; i++)
    {
      x[i] = (float) ((i * 7919L) % WIDTH) + 0.25f;
      y[i] = (float) ((i * 104729L) % HEIGHT) + 0.25f;
    }
  cpgsch (0.5f);
  cpgpt (n, x, y, 4);
  free (x);
  free (y);
}

static void
draw_image (int size)
{
  float *image = malloc ((size_t) size * (size_t) size * sizeof (*image));
  const float tr[6] = { 0.f, (float) WIDTH / (float) size, 0.f, 0.f, 0.f,
                        (float) HEIGHT / (float) size };
  int i;

  for (i = 0; i < size * size; i++)
    image[i] = (float) (i % size + i / size);
  cpgimag (image, size, size, 1, size, 1, size, 0.f, 2.f * (float) size, tr);
  free (image);
}

/* What the program can ask about its device */
static void
show_answer (const char *item)
{
  char value[300];
  int length = sizeof (value);

  cpgqinf (item, value, &length);
  printf ("%s [%s]\n", item, value);
}

static void
show_size (void)
{
  float x1, x2, y1, y2;

  cpgqvsz (3, &x1, &x2, &y1, &y2);
  printf ("size [%g %g]\n", x2, y2);
}

static void
show_colour (int ci)
{
  float red, green, blue;

  cpgqcr (ci, &red, &green, &blue);
  printf ("color %d [%g %g %g]\n", ci, red, green, blue);
}

/* Things that depend on which page the device has, and not on the current style of pages */
static void
show_rules (void)
{
  float x[4], y[4], width, height, red, green, blue;
  int line_width;

  cpgqtxt (100.f, 100.f, 0.f, 0.f, "10\\u6\\d ^x", x, y);
  cpgqcs (3, &width, &height);
  cpgslw (3);
  cpgqlw (&line_width);
  cpgslw (1);
  cpgscr (5, 0.25f, 0.5f, 0.75f);
  cpgscr (5, 1.5f, 0.f, 0.f);
  cpgqcr (5, &red, &green, &blue);
  printf ("text [%.2f %.2f %.2f %.2f] size [%.3f %.3f] width [%d] color [%g %g %g]\n", x[0],
          x[2], y[0], y[2], width, height, line_width, red, green, blue);
}

static void
open_device (const char *name)
{
  const int opened = cpgopen (name);

  printf ("opened [%d]\n", opened);
}

/* Something that this program does if an argument has its name. One of the others is a
 * function. */
typedef struct
{
  const char *name;
  void (*nothing) (void);
  void (*number) (int);
  void (*text) (const char *);
} action_t;

static void
set_asking (int on)
{
  cpgask (on != 0);
}

static void
set_font (const char *name)
{
  giza_set_font (name);
  printf ("font [%s]\n", Dev[id].Font && Dev[id].Font->from_file ? "from a file" : "by name");
}

/* So much red for color 0 */
static void
set_background (int percent)
{
  cpgscr (0, 0.01f * (float) percent, 0.f, 0.f);
}

static void
write_text (const char *text)
{
  cpgsch (3.f);
  cpgtext (50.f, 200.f, text);
  cpgsch (1.f);
}

/* Text with letters that are larger than a window can have */
static void
write_huge_text (void)
{
  cpgsch (2000.f);
  cpgtext (0.f, 0.f, "x");
  cpgsch (1.f);
}

/* A line with a point far away, and text there */
static void
go_far_away (void)
{
  const float x[3] = { 100.5f, 200.5f, 300.5f }, y[3] = { 100.5f, 1.e30f, 100.5f };

  cpgline (3, x, y);
  cpgtext (1.e8f, 100.f, "far");
  cpgpoly (3, x, y);
}

/* A dot, an area with three corners, and a rectangle */
static void
draw_point (void)
{
  cpgpt1 (300.f, 200.f, -1);
}

static void
draw_area (void)
{
  const float x[3] = { 100.f, 200.f, 300.f }, y[3] = { 100.f, 300.f, 100.f };

  cpgpoly (3, x, y);
}

static void
draw_rectangle (void)
{
  cpgrect (100.f, 300.f, 50.f, 150.f);
}

/* A line, a marker and a rectangle that lie outside of the viewport */
static void
draw_outside (void)
{
  cpgsvp (0.25f, 0.75f, 0.25f, 0.75f);
  cpgswin (0.f, 1.f, 0.f, 1.f);
  draw_line (1.5f, 0.5f, 1.7f, 0.5f);
  cpgpt1 (1.5f, 0.5f, 4);
  cpgrect (1.5f, 1.7f, 0.4f, 0.6f);
}

/* Text above the viewport of all these lines, by as many times its height */
static void
write_above (int lines)
{
  cpgsvp (0.25f, 0.75f, 0.25f, 0.75f);
  cpgmtxt ("T", (float) lines, 0.5f, 0.5f, "x");
}

/* Opens a device without the names of PGPLOT, and draws a short line in its left part */
static void
use_giza (const char *name)
{
  const double x[2] = { 0., 0.2 }, y[2] = { 0.5, 0.5 };

  printf ("opened [%d]\n", giza_open_device (name, "giza"));
  giza_line (2, x, y);
  giza_close_device ();
}

/* Opens a device with a size of its own */
static void
open_sized (const char *name)
{
  printf ("opened [%d]\n", giza_open_device_size (name, "giza", 400., 300., GIZA_UNITS_PIXELS));
}

static void
say (const char *text)
{
  printf ("%s\n", text);
  fflush (stdout);
}

static void
leave_now (void)
{
  fflush (stdout);
  _exit (0);
}

static void
set_paper (const char *text)
{
  float width = 0.f, height = 1.f;

  /* in pixels, or as PGPAP has them if the second is an aspect ratio */
  if (sscanf (text, "%fx%f", &width, &height) == 2)
    cpgpap (width / (float) UNITS_PER_INCH, height / width);
  else if (sscanf (text, "%f,%f", &width, &height) == 2)
    cpgpap (width, height);
}

/* PGPAP with the size that PGQINF gives for a page that fills the window */
static void
fill_window (void)
{
  char value[80];
  int length = sizeof (value);
  float width, height;

  cpgqinf ("WINDOW SIZE", value, &length);
  if (sscanf (value, "%f %f", &width, &height) == 2)
    cpgpap (width, height / width);
  else
    printf ("not filled\n");
}

/* Sets a locale that writes numbers with a comma. Returns zero if this machine has none. */
static int
write_commas (void)
{
  static const char *const locales[] = {
    "de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8", "es_ES.UTF-8", "es_ES.utf8"
  };
  size_t i;

  for (i = 0; i < sizeof (locales) / sizeof (locales[0]); i++)
    if (setlocale (LC_ALL, locales[i]) && strcmp (localeconv ()->decimal_point, ",") == 0)
      return 1;
  setlocale (LC_ALL, "C");
  return 0;
}

static void
show_with_comma (void)
{
  printf ("commas [%d %.1f]\n", write_commas (), 0.5);
}

/* Lines that are drawn one by one */
static void
lines_across (const char *text)
{
  int first = 0, n = 1, i;

  if (sscanf (text, "%d+%d", &first, &n) < 1)
    exit (2);
  for (i = 0; i < n; i++)
    line_across (first + i);
}

static const action_t actions[] = {
  { "above", NULL, write_above, NULL },
  { "area", draw_area, NULL, NULL },
  { "ask", NULL, set_asking, NULL },
  { "background", NULL, set_background, NULL },
  { "begin", cpgbbuf, NULL, NULL },
  { "close", cpgclos, NULL, NULL },
  { "color", NULL, cpgsci, NULL },
  { "commas", show_with_comma, NULL, NULL },
  { "end", cpgebuf, NULL, NULL },
  { "erase", cpgeras, NULL, NULL },
  { "exit", leave_now, NULL, NULL },
  { "finish", cpgend, NULL, NULL },
  { "far", go_far_away, NULL, NULL },
  { "fill", fill_window, NULL, NULL },
  { "font", NULL, NULL, set_font },
  { "giza", NULL, NULL, use_giza },
  { "huge", write_huge_text, NULL, NULL },
  { "image", NULL, draw_image, NULL },
  { "lines", NULL, NULL, lines_across },
  { "long", draw_long_line, NULL, NULL },
  { "markers", NULL, draw_markers, NULL },
  { "open", NULL, NULL, open_device },
  { "outside", draw_outside, NULL, NULL },
  { "page", cpgpage, NULL, NULL },
  { "paper", NULL, NULL, set_paper },
  { "part", NULL, draw_part, NULL },
  { "pixels", use_pixels, NULL, NULL },
  { "plot", draw_plot, NULL, NULL },
  { "point", draw_point, NULL, NULL },
  { "query", NULL, NULL, show_answer },
  { "rectangle", draw_rectangle, NULL, NULL },
  { "rgb", NULL, show_colour, NULL },
  { "rules", show_rules, NULL, NULL },
  { "say", NULL, NULL, say },
  { "select", NULL, cpgslct, NULL },
  { "size", show_size, NULL, NULL },
  { "sized", NULL, NULL, open_sized },
  { "steps", draw_steps, NULL, NULL },
  { "style", NULL, cpgsls, NULL },
  { "text", NULL, NULL, write_text },
  { "update", cpgupdt, NULL, NULL },
  { "wait", NULL, NULL, wait_for_file },
};

/* Does what the arguments say, one after the other. Each is a name, and = and a value if it
 * has one. The first is the style of pages of files. */
static int
do_actions (char **arguments, int n)
{
  int i;
  size_t j;

  giza_set_page_style (atoi (arguments[0]));
  for (i = 1; i < n; i++)
    {
      const size_t length = strcspn (arguments[i], "=");
      const char *value = arguments[i] + length + (arguments[i][length] == '=');

      for (j = 0; j < sizeof (actions) / sizeof (actions[0]); j++)
        if (strlen (actions[j].name) == length
            && strncmp (actions[j].name, arguments[i], length) == 0)
          break;
      if (j == sizeof (actions) / sizeof (actions[0]))
        {
          fprintf (stderr, "There is no action %s\n", arguments[i]);
          return 2;
        }
      if (actions[j].nothing)
        actions[j].nothing ();
      else if (actions[j].number)
        actions[j].number (atoi (value));
      else
        actions[j].text (value);
    }
  return failures;
}

/*************************************************************
 *
 *  Programs and what they say
 *
 *************************************************************/

#define PGPLOT_PAGES "1"
#define GIZA_PAGES "0"

/* Whether a program ends well, which leaves what it says in said */
static int
runs (const char *const *arguments)
{
  char output[100];
  int status;

  snprintf (output, sizeof (output), "%s/said", directory);
  status = wait_for (start (self, arguments, output));
  free (said);
  said = slurp (output);
  if (status != 0)
    fprintf (stderr, "status %d of a program that says: %.1000s\n", status, said);
  return status == 0;
}

#define RUNS(...) runs ((const char *const[]) { __VA_ARGS__, NULL })

/* The same with PGPLOT's pages in files, and a device to be opened */
#define DRAWS(device, ...) RUNS (PGPLOT_PAGES, "open=" device, __VA_ARGS__)

/* Whether the names of all windows with one are these, in this order and each with a newline */
static int
windows_are (const char *names)
{
  char *output;
  const int good = COMMAND (output, "list") == 0 && output && strcmp (output, names) == 0;

  if (!good)
    fprintf (stderr, "the windows are: %s\n", output);
  free (output);
  return good;
}

static int
has_no_window (void)
{
  int private_ones, named, closed;

  count_windows (&private_ones, &named, &closed);
  return private_ones == 0 && named == 0;
}

/* The number of pixels in a window that do not have a color */
static int
count_other_pixels (const char *name, uint32_t colour)
{
  cairo_surface_t *picture = get_picture (name);
  int x, y, n = 0;

  if (!picture)
    return -1;
  for (y = 0; y < cairo_image_surface_get_height (picture); y++)
    for (x = 0; x < cairo_image_surface_get_width (picture); x++)
      n += pixel (picture, x, y) != colour;
  cairo_surface_destroy (picture);
  return n;
}

static int
is_size (const char *name, int width, int height)
{
  cairo_surface_t *picture = get_picture (name);
  const int good = picture && cairo_image_surface_get_width (picture) == width
    && cairo_image_surface_get_height (picture) == height;

  cairo_surface_destroy (picture);
  return good;
}

/* Waits for the end of a program, and then has what it has written in said */
static int
ends_well (pid_t process, const char *output)
{
  const int status = wait_for (process);

  free (said);
  said = slurp (output);
  return status == 0;
}

/*************************************************************
 *
 *  The checks
 *
 *************************************************************/

/* The names, the sizes, what PGQINF says, and which windows are left */
static void
check_types (void)
{
  CHECK (DRAWS ("/GWM", "query=TYPE", "query=FILE", "query=DEVICE", "query=DEV/TYPE",
                "query=CURSOR", "query=HARDCOPY", "query=STATE", "size", "page", "close",
                "query=WRITE ERROR"));
  CHECK (says ("opened [1]\nTYPE [GWM]\nFILE [xwindows]\nDEVICE [xwindows]\n"
               "DEV/TYPE [xwindows/GWM]\nCURSOR [YES]\nHARDCOPY [NO]\nSTATE [OPEN]\n"
               "size [780 512]\nWRITE ERROR []\n"));
  CHECK (windows_are ("xwindows\n"));
  CHECK (is_size ("xwindows", 780, 512));

  CHECK (DRAWS ("mine/gwm", "query=DEV/TYPE", "size", "page", "finish"));
  CHECK (says ("DEV/TYPE [mine/GWM]\nsize [780 512]\n"));
  CHECK (DRAWS ("/XSERVE", "query=TYPE", "query=FILE", "query=DEV/TYPE", "query=CURSOR",
                "query=HARDCOPY", "size", "page", "finish"));
  CHECK (says ("TYPE [XSERVE]\nFILE [ ]\nDEV/TYPE [/XSERVE]\nCURSOR [YES]\nHARDCOPY [NO]\n"
               "size [867 669]\n"));
  CHECK (DRAWS ("\"other one\"/xs", "query=FILE", "query=DEV/TYPE", "size", "finish"));
  CHECK (says ("FILE [other one]\nDEV/TYPE [other one/XSERVE]\nsize [867 669]\n"));
  CHECK (windows_are ("mine\nother one\nxserve\nxwindows\n"));
  CHECK (is_size ("xserve", 867, 669));

  /* a device that is never drawn on, and one that a program does not close */
  CHECK (DRAWS ("unused/GWM", "finish"));
  CHECK (DRAWS ("left/GWM", "page", "pixels", "lines=0+3", "exit"));
  CHECK (windows_are ("left\nmine\nother one\nunused\nxserve\nxwindows\n"));
  CHECK (count_other_pixels ("unused", 0) == 0);
  CHECK (count_lines ("left") == 3);
  stop_program ();
}

/* Without an X window of Giza's own, /XWINDOW is a window that goes with its device */
static void
check_private (void)
{
#ifdef _GIZA_HAS_XW
  CHECK (_giza_device_kind (GIZA_DEVICE_XW) != NULL);
#else
  static const char *const names[] = { "/XWINDOW", "/xw", "/XWIN", "3/XW", "0@/XWIN" };
  char open[40], output[100];
  int private_ones, named, closed, i;
  pid_t process;

  for (i = 0; i < 5; i++)
    {
      snprintf (open, sizeof (open), "open=%s", names[i]);
      CHECK (RUNS (PGPLOT_PAGES, open, "query=TYPE", "query=CURSOR", "query=HARDCOPY", "size",
                   "finish"));
      CHECK (says ("opened [1]\nTYPE [XWINDOW]\nCURSOR [YES]\nHARDCOPY [NO]\n"
                   "size [867 669]\n"));
    }
  CHECK (says (PROMPT));
  CHECK (has_no_window ());

  {
    const char *const arguments[] = {
      PGPLOT_PAGES, "open=/XWINDOW", "page", "pixels", "lines=0+4", "open=/XW", "ask=0",
      "page", "say=ready", "wait=go", "finish", NULL
    };

    unlink ("go");
    process = start_and_wait (arguments, output, sizeof (output));
    count_windows (&private_ones, &named, &closed);
    CHECK (private_ones == 2 && named == 0);
    let_go ("go");
    CHECK (ends_well (process, output));
    CHECK (count (said, PROMPT) == 1);
    CHECK (has_no_window ());
    unlink ("go");
  }

  /* a display is part of the name, and there is only that of the program. Each can have a window
   * program of its own, so the one that runs is stopped before DISPLAY changes. */
  stop_program ();
  setenv ("DISPLAY", "here:0", 1);
  CHECK (DRAWS ("here:0/XWINDOW", "finish") && says ("opened [1]\n"));
  CHECK (DRAWS ("2@here:0/XWINDOW", "finish") && says ("opened [1]\n"));
  CHECK (DRAWS ("here:0.0/XWINDOW", "finish") && says ("opened [1]\n"));
  CHECK (DRAWS ("here:0.1/XWINDOW", "query=STATE") && says ("opened [-1]"));
  CHECK (DRAWS ("there:0/XWINDOW", "query=STATE"));
  CHECK (says ("opened [-1]") && says ("there:0") && says ("STATE [CLOSED]"));
  stop_program ();
  setenv ("DISPLAY", "here:0.0", 1);
  CHECK (DRAWS ("here:0/XWINDOW", "finish") && says ("opened [1]\n"));
  stop_program ();
  setenv ("DISPLAY", ":91", 1);
#endif
}

/* The same plot in a file and in a window */
static void
compare_plots (const char *what, const char *style)
{
  cairo_surface_t *file, *window;
  int different;

  unlink (PNG_FILE);
  CHECK (RUNS (PGPLOT_PAGES, "open=" PNG_FILE "/PNG", "page", "pixels", what, "finish"));
  CHECK (RUNS (style, "open=/GWM", "page", "pixels", what, "finish", "query=WRITE ERROR"));
  CHECK (count (said, "giza") == 0);
  file = cairo_image_surface_create_from_png (PNG_FILE);
  window = get_picture ("xwindows");
  different = count_different (file, window);
  fprintf (stderr, "%s: %d of %d pixels differ\n", what, different, WIDTH * HEIGHT);
  CHECK (different <= MAX_DIFFERENT * WIDTH * HEIGHT);
  CHECK (count_other_pixels ("xwindows", 0) > 10000);
  cairo_surface_destroy (file);
  cairo_surface_destroy (window);
}

static void
check_plot (void)
{
  setenv ("PGPLOT_PNG_WIDTH", "780", 1);
  setenv ("PGPLOT_PNG_HEIGHT", "512", 1);
  compare_plots ("plot", PGPLOT_PAGES);
  compare_plots ("steps", PGPLOT_PAGES);
  compare_plots ("plot", GIZA_PAGES);
  compare_plots ("long", PGPLOT_PAGES);
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");
  unlink (PNG_FILE);
}

/* A window has PGPLOT's page in both styles, also while a device of the other style is open */
static void
check_styles (void)
{
  char *expected;                     /* what is said of a window */

  CHECK (RUNS (PGPLOT_PAGES, "open=/GWM", "page", "pixels", "rules", "rgb=0", "rgb=1", "finish"));
  expected = strdup (said);
  CHECK (says ("width [3] color [0.25 0.5 0.75]\n"));
  CHECK (says ("color 0 [0 0 0]\ncolor 1 [1 1 1]\n"));
  CHECK (RUNS (GIZA_PAGES, "open=/GWM", "page", "pixels", "rules", "rgb=0", "rgb=1", "finish"));
  CHECK (strcmp (said, expected) == 0);
  if (strcmp (said, expected) != 0)
    fprintf (stderr, "%sis not: %s", said, expected);
  free (expected);

  /* the last line is that of the window again, after a page in Giza's style */
  CHECK (RUNS (GIZA_PAGES, "open=/GWM", "page", "pixels", "say=first", "rules", "open=/NULL",
               "pixels", "say=second", "rules", "select=1", "say=third", "rules", "finish"));
  {
    const char *first = strstr (said, "first\n"), *second = strstr (said, "second\n");
    const char *third = strstr (said, "third\n");

    CHECK (first && second && third && strcmp (first + 6, second + 7) != 0);
    if (third)
      CHECK (strncmp (first + 6, third + 6, strcspn (third + 6, "\n") + 1) == 0);
  }
}

/* What several programs draw one after the other, and what clears a window */
static void
check_append (void)
{
  cairo_surface_t *one, *three;

  CHECK (DRAWS ("one/GWM", "page", "plot", "finish"));
  CHECK (DRAWS ("three/GWM", "page", "pixels", "lines=0+5", "finish"));
  CHECK (DRAWS ("three/GWM", "page", "part=1", "finish"));
  CHECK (DRAWS ("three/GWM/APPEND", "part=2", "finish"));
  CHECK (DRAWS ("three/GWM/APPEND", "page", "part=3", "finish"));
  one = get_picture ("one");
  three = get_picture ("three");
  CHECK (count_different (one, three) == 0);
  cairo_surface_destroy (one);
  cairo_surface_destroy (three);

  CHECK (DRAWS ("three/GWM/APPEND", "erase", "pixels", "lines=0+7", "finish"));
  CHECK (DRAWS ("three/GWM/APPEND", "pixels", "lines=20+3", "finish"));
  CHECK (count_lines ("three") == 10);

  /* it is not the opening that clears the window, but a new page */
  CHECK (DRAWS ("three/GWM", "finish"));
  CHECK (count_lines ("three") == 10);
  CHECK (DRAWS ("three/GWM", "page", "finish"));
  CHECK (count_lines ("three") == 0);

  /* and with /APPEND the second one */
  CHECK (DRAWS ("three/GWM/APPEND", "ask=0", "page", "pixels", "lines=0+3", "page", "pixels",
                "lines=5+2", "finish"));
  CHECK (count_lines ("three") == 2);
}

static int
prompts (void)
{
  return count (said, PROMPT);
}

/* Whether two windows show the same */
static int
are_same (const char *one, const char *other)
{
  cairo_surface_t *first = get_picture (one), *second = get_picture (other);
  const int good = first && second && count_different (first, second) == 0;

  cairo_surface_destroy (first);
  cairo_surface_destroy (second);
  return good;
}

/* Without PGPAGE the first thing that is drawn begins a page, as GRBPIC does it. That is the same as
 * after PGPAGE, but the user is not asked. What draws nothing on the page leaves the window as it is,
 * and with /APPEND nothing clears it. */
static void
check_first_drawing (void)
{
  static const char *const clears[] = {
    "lines=20", "point", "text=x", "above=2", "area", "rectangle", "image=4", "markers=3",
    "erase", "plot"
  };
  static const char *const leaves[] = {
    "size", "rgb=1", "query=CURSOR", "background=100", "color=2", "paper=400x300", "update",
    "outside", "text= ", "above=100"
  };
  size_t i;

  for (i = 0; i < sizeof (clears) / sizeof (clears[0]); i++)
    {
      const char *what = clears[i];

      CHECK (DRAWS ("first/GWM", "page", "pixels", "lines=0+5", "finish"));
      CHECK (DRAWS ("first/GWM", "pixels", what, "finish") && prompts () == 0);
      CHECK (DRAWS ("page/GWM", "page", "pixels", what, "finish"));
      if (!are_same ("first", "page"))
        fprintf (stderr, "%s does not begin a page\n", what);
      CHECK (are_same ("first", "page"));
      CHECK (DRAWS ("first/GWM", "page", "pixels", "lines=0+5", "finish"));
      CHECK (RUNS (GIZA_PAGES, "open=first/XSERVE", "begin", "pixels", what, "end", "finish")
             && prompts () == 0);
      CHECK (are_same ("first", "page"));
    }

  CHECK (DRAWS ("first/GWM", "page", "pixels", "lines=0+5", "finish"));
  for (i = 0; i < sizeof (leaves) / sizeof (leaves[0]); i++)
    {
      CHECK (DRAWS ("first/GWM", "pixels", leaves[i], "finish"));
      if (count_lines ("first") != 5)
        fprintf (stderr, "%s begins a page\n", leaves[i]);
      CHECK (is_size ("first", WIDTH, HEIGHT) && count_lines ("first") == 5);
    }
  CHECK (DRAWS ("first/GWM/APPEND", "pixels", "lines=20", "finish"));
  CHECK (count_lines ("first") == 6);

  /* only the first thing does that, and the next page asks */
  CHECK (DRAWS ("first/GWM", "pixels", "outside", "pixels", "lines=0", "lines=3+2", "finish"));
  CHECK (count_lines ("first") == 3);
  CHECK (DRAWS ("first/GWM", "pixels", "lines=0+4", "page", "page", "finish") && prompts () == 1);
  CHECK (count_lines ("first") == 0);
  CHECK (DRAWS ("first/GWM", "pixels", "lines=0+4", "page", "lines=7", "finish") && prompts () == 0);
  CHECK (count_lines ("first") == 1);

  /* each of two devices has a page of its own, which begins with what is drawn there */
  CHECK (DRAWS ("first/GWM", "page", "pixels", "lines=0+5", "finish"));
  CHECK (DRAWS ("page/GWM", "page", "pixels", "lines=0+5", "finish"));
  CHECK (DRAWS ("first/GWM", "pixels", "open=page/GWM", "pixels", "select=1", "select=2", "lines=7",
                "finish") && prompts () == 0);
  CHECK (count_lines ("first") == 5 && count_lines ("page") == 1);
  CHECK (DRAWS ("first/GWM", "pixels", "open=page/GWM", "pixels", "lines=8", "select=1",
                "lines=0+2", "select=2", "lines=9", "select=1", "lines=5", "finish")
         && prompts () == 0);
  CHECK (count_lines ("first") == 3 && count_lines ("page") == 2);

  /* the page has color 0, also in a new window, and the size that the window has */
  CHECK (DRAWS ("first/GWM", "background=100", "pixels", "color=0", "lines=1", "finish"));
  CHECK (count_other_pixels ("first", 0xff0000) == 0);
  CHECK (DRAWS ("red/GWM", "background=100", "pixels", "color=0", "lines=1", "finish"));
  CHECK (count_other_pixels ("red", 0xff0000) == 0);
  CHECK (SAYS (0, "", "make", "larger", "--size", "900x600"));
  CHECK (DRAWS ("larger/GWM", "size", "pixels", "lines=0+2", "size", "finish"));
  CHECK (DRAWS ("larger/GWM", "pixels", "lines=4", "finish"));
  CHECK (is_size ("larger", 900, 600) && count_lines ("larger") == 1);
  CHECK (DRAWS ("larger/GWM", "paper=400x300", "pixels", "lines=0+3", "finish"));
  CHECK (is_size ("larger", 400, 300) && count_lines ("larger") == 3);

  /* and so it is without the names of PGPLOT */
  CHECK (DRAWS ("first/GWM", "page", "pixels", "lines=0+5", "finish"));
  CHECK (RUNS (GIZA_PAGES, "giza=first/gwm"));
  CHECK (count_lines ("first") == 0 && count_other_pixels ("first", 0) > 100);
  CHECK (DRAWS ("first/GWM", "page", "pixels", "lines=0+5", "finish"));
  CHECK (RUNS (GIZA_PAGES, "giza=first/gwm/append"));
  CHECK (count_lines ("first") == 5);
}

/* A new page in the middle of a program, and when the user is asked for a key */
static void
check_pages (void)
{
  CHECK (DRAWS ("/GWM", "page", "pixels", "lines=0+4", "finish"));
  CHECK (prompts () == 0);
  CHECK (count_lines ("xwindows") == 4);
  CHECK (DRAWS ("/GWM", "page", "pixels", "lines=0+4", "page", "lines=0+3", "finish"));
  CHECK (prompts () == 1);
  CHECK (count_lines ("xwindows") == 3);
  CHECK (DRAWS ("/XSERVE", "pixels", "lines=0+4", "page", "lines=0+3", "page", "page",
                "lines=3+5", "close"));
  CHECK (prompts () == 2);
  CHECK (DRAWS ("/XSERVE", "ask=0", "page", "lines=0+4", "page", "page", "close"));
  CHECK (prompts () == 0);
  CHECK (DRAWS ("/GWM/APPEND", "page", "lines=0", "page", "close"));
  CHECK (prompts () == 1);
}

/* What was drawn is in the window while the program waits, unless it buffers. It does not matter
 * how soon after the last line it was drawn. */
static void
check_waiting (void)
{
  const char *const arguments[] = {
    PGPLOT_PAGES, "open=wait/GWM", "page", "pixels", "lines=0", "lines=1", "say=ready",
    "wait=1", "begin", "lines=2", "lines=3", "say=buffering", "wait=2", "end", "say=ended",
    "wait=3", "begin", "lines=4", "update", "lines=5", "say=updated", "wait=4", "end",
    "erase", "say=erased", "wait=5", "exit", NULL
  };
  static const struct { const char *go, *line; int nlines; } parts[] = {
    { "1", "buffering\n", 2 }, { "2", "ended\n", 4 }, { "3", "updated\n", 5 },
    { "4", "erased\n", 0 }
  };
  const int nparts = sizeof (parts) / sizeof (parts[0]);
  char output[100];
  pid_t process;
  int i;

  for (i = 0; i < nparts; i++)
    unlink (parts[i].go);
  unlink ("5");
  process = start_and_wait (arguments, output, sizeof (output));
  CHECK (count_lines ("wait") == 2);
  for (i = 0; i < nparts; i++)
    {
      let_go (parts[i].go);
      wait_until_said (output, parts[i].line);
      CHECK (count_lines ("wait") == parts[i].nlines);
      unlink (parts[i].go);
    }
  let_go ("5");
  CHECK (wait_for (process) == 0);
  unlink ("5");
}

/* Two windows, and two devices at the same time */
static void
check_two (void)
{
  CHECK (DRAWS ("2/XSERVE", "ask=0", "page", "pixels", "lines=0+2", "finish"));
  CHECK (DRAWS ("/XSERVE", "ask=0", "page", "pixels", "lines=0+3", "finish"));
  CHECK (count_lines ("2") == 2 && count_lines ("xserve") == 3);

  CHECK (DRAWS ("a/GWM", "page", "pixels", "open=b/GWM", "page", "pixels", "lines=0+3",
                "select=1", "lines=0+2", "select=2", "lines=5+4", "close", "select=1",
                "lines=7", "color=0", "lines=0", "finish"));
  CHECK (count_lines ("a") == 2 && count_lines ("b") == 7);

  /* two devices for the same window */
  CHECK (DRAWS ("a/GWM", "page", "pixels", "lines=0+3", "open=a/XSERVE/APPEND", "size",
                "pixels", "lines=3+2", "close", "select=1", "lines=5", "finish"));
  CHECK (says ("size [780 512]\n"));
  CHECK (count_lines ("a") == 6);
  stop_program ();

  /* a blank name stands for another window while the first one is in use, as in PGPLOT */
  CHECK (DRAWS ("/GWM", "open=/GWM", "query=FILE", "open=/GWM", "query=FILE", "open=/XSERVE",
                "query=FILE", "open=/XSERVE", "query=FILE", "query=DEV/TYPE", "select=1",
                "close", "open=/GWM", "query=FILE", "finish"));
  CHECK (says ("FILE [x2windows]\nopened [3]\nFILE [x3windows]\nopened [4]\nFILE [ ]\n"
               "opened [5]\nFILE [2]\nDEV/TYPE [2/XSERVE]\nopened [1]\nFILE [x4windows]\n"));
  CHECK (windows_are ("2\nx2windows\nx3windows\nx4windows\nxserve\nxwindows\n"));
  stop_program ();
}

/* A window that is there keeps its size and colors, until PGPAP and PGPAGE */
static void
check_made (void)
{
  CHECK (SAYS (0, "", "make", "made", "--size", "600x450", "--foreground", "yellow"));
  setenv ("PGPLOT_FOREGROUND", "red", 1);
  setenv ("PGPLOT_BACKGROUND", "blue", 1);
  CHECK (DRAWS ("made/GWM", "size", "rgb=0", "rgb=1", "page", "size", "finish"));
  CHECK (says ("size [600 450]\ncolor 0 [0 0 0]\ncolor 1 [1 1 0]\nsize [600 450]\n"));
  CHECK (is_size ("made", 600, 450));
  CHECK (count_other_pixels ("made", 0) == 0);

  /* and a new one gets those of the environment */
  CHECK (RUNS (GIZA_PAGES, "open=/XSERVE", "rgb=0", "rgb=1", "finish"));
  CHECK (says ("color 0 [0 0 1]\ncolor 1 [1 0 0]\n"));
  CHECK (count_other_pixels ("xserve", 0x0000ff) == 0);
  setenv ("PGPLOT_FOREGROUND", "no such", 1);
  CHECK (DRAWS ("colors/GWM", "rgb=0", "rgb=1", "finish"));
  CHECK (says ("color 0 [0 0 1]\ncolor 1 [1 1 1]\n") && says ("No color has the name \"no such\""));
  unsetenv ("PGPLOT_FOREGROUND");
  unsetenv ("PGPLOT_BACKGROUND");

  /* PGPAP alone does not change what is there */
  CHECK (SAYS (0, "", "destroy", "made"));
  CHECK (SAYS (0, "", "make", "made", "--size", "600x450"));
  CHECK (DRAWS ("made/GWM", "page", "pixels", "lines=0", "finish"));
  CHECK (DRAWS ("made/GWM", "paper=400x300", "size", "finish"));
  CHECK (says ("size [400 300]\n"));
  CHECK (is_size ("made", 600, 450));
  CHECK (count_other_pixels ("made", 0) == 600);
  CHECK (DRAWS ("made/GWM", "paper=400x300", "page", "finish"));
  CHECK (is_size ("made", 400, 300));
  CHECK (count_other_pixels ("made", 0) == 0);
  /* what is drawn after it is on the new page, also without PGPAGE */
  CHECK (DRAWS ("made/GWM", "page", "pixels", "lines=0+4", "paper=780x512", "pixels",
                "lines=0+2", "finish"));
  CHECK (is_size ("made", 780, 512) && count_lines ("made") == 2);
  /* a width of 0 is that of the window */
  CHECK (DRAWS ("made/GWM", "paper=0,0.5", "size", "paper=0,1.0", "size", "finish"));
  CHECK (says ("size [780 390]\nsize [512 512]\n"));
  CHECK (DRAWS ("made/GWM/APPEND", "paper=400x300", "size", "page", "pixels", "lines=2",
                "finish"));
  CHECK (says ("The page keeps its size") && says ("size [780 512]\n"));
  CHECK (count_lines ("made") == 3);
  CHECK (DRAWS ("made/GWM", "paper=20000x100", "size", "page", "pixels", "lines=0", "finish"));
  CHECK (says ("20000 by 100 pixels") && says ("size [780 512]\n"));
  CHECK (count_lines ("made") == 1);
}

/* A new window gets what the user's file has for it, but not the size if the program has one */
static void
check_defaults (void)
{
  write_file (".Xdefaults", "giza*geometry: 600x450\ngiza*background: blue\n"
              "giza*x2windows*foreground: yellow\n");
  CHECK (SAYS (0, "", "stop"));
  CHECK (DRAWS ("/GWM", "size", "rgb=0", "rgb=1", "open=/GWM", "rgb=0", "rgb=1", "sized=third/GWM",
                "size", "rgb=0", "finish"));
  CHECK (says ("size [600 450]\ncolor 0 [0 0 1]\ncolor 1 [1 1 1]\n"
               "opened [2]\ncolor 0 [0 0 1]\ncolor 1 [1 1 0]\n"
               "opened [3]\nsize [400 300]\ncolor 0 [0 0 1]\n"));
  CHECK (is_size ("xwindows", 600, 450) && is_size ("third", 400, 300));
  CHECK (count_other_pixels ("third", 0x0000ff) == 0);
#ifndef _GIZA_HAS_XW
  CHECK (DRAWS ("/XWINDOW", "size", "rgb=0", "finish"));
  CHECK (says ("size [600 450]\ncolor 0 [0 0 1]\n"));
#endif
  write_file (".Xdefaults", "");
  CHECK (SAYS (0, "", "stop"));
}

/* PGPAP on a device that adds to a window: whether the window has the new size */
static int
can_be_resized (const char *open)
{
  const int good = RUNS (PGPLOT_PAGES, open, "paper=400x300", "size", "page", "pixels",
                         "lines=0+2", "finish");
  const int is_resized = count (said, "size [400 300]\n") == 1;

  CHECK (good && count (said, "The page keeps its size") == !is_resized);
  return is_resized;
}

/* With /APPEND a page has a size to keep only if there is a plot on it, as in a file */
static void
check_added_size (void)
{
  CHECK (can_be_resized ("open=fresh/GWM/APPEND"));
  CHECK (is_size ("fresh", 400, 300) && count_lines ("fresh") == 2);
  CHECK (DRAWS ("fresh/GWM", "paper=780x512", "page", "pixels", "lines=0+3", "finish"));
  CHECK (!can_be_resized ("open=fresh/GWM/APPEND"));
  CHECK (is_size ("fresh", 780, 512) && count_lines ("fresh") == 3);

  /* a window without a plot: one that the user has made, or that is cleared or erased, also in
   * another color than its own */
  CHECK (SAYS (0, "", "make", "blank", "--size", "600x450"));
  CHECK (can_be_resized ("open=blank/GWM/APPEND"));
  CHECK (is_size ("blank", 400, 300) && count_lines ("blank") == 2);
  CHECK (DRAWS ("fresh/GWM", "page", "finish"));
  CHECK (can_be_resized ("open=fresh/GWM/APPEND"));
  CHECK (is_size ("fresh", 400, 300) && count_lines ("fresh") == 2);
  CHECK (DRAWS ("fresh/GWM", "background=100", "page", "finish"));
  CHECK (can_be_resized ("open=fresh/GWM/APPEND"));
  CHECK (is_size ("fresh", 400, 300));
  CHECK (DRAWS ("fresh/GWM/APPEND", "erase", "finish"));
  CHECK (can_be_resized ("open=fresh/GWM/APPEND"));
#ifndef _GIZA_HAS_XW
  CHECK (can_be_resized ("open=/XWINDOW/APPEND"));
#endif

  /* what the program itself has drawn there is a plot too, in a window as in a file */
  unlink ("added.pdf");
  CHECK (DRAWS ("added.pdf/PDF/APPEND", "pixels", "lines=0", "paper=400x300", "finish"));
  CHECK (says ("The page keeps its size"));
  CHECK (DRAWS ("added/GWM/APPEND", "pixels", "lines=0", "paper=400x300", "pixels", "lines=1",
                "finish"));
  CHECK (says ("The page keeps its size"));
  CHECK (is_size ("added", 780, 512) && count_lines ("added") == 2);
  unlink ("added.pdf");
}

/* PGPAP ends the page, which has the size that it was drawn with, also while the program
 * buffers. As in pgpap.f the window gets the new size when something is drawn. */
static void
check_new_size (void)
{
  const char *const arguments[] = {
    PGPLOT_PAGES, "open=sizes/GWM", "begin", "paper=400x300", "pixels", "lines=0+2",
    "paper=600x450", "say=ready", "wait=1", "pixels", "lines=0+3", "end", "finish", NULL
  };
  char output[100];
  pid_t process;

  CHECK (DRAWS ("sizes/GWM", "paper=400x300", "pixels", "lines=0+2", "paper=600x450",
                "finish"));
  CHECK (is_size ("sizes", 400, 300) && count_lines ("sizes") == 2);
  CHECK (DRAWS ("sizes/GWM", "paper=400x300", "pixels", "lines=0+2", "paper=600x450", "pixels",
                "lines=0+3", "finish"));
  CHECK (is_size ("sizes", 600, 450) && count_lines ("sizes") == 3);

  unlink ("1");
  process = start_and_wait (arguments, output, sizeof (output));
  CHECK (is_size ("sizes", 400, 300) && count_lines ("sizes") == 2);
  let_go ("1");
  CHECK (ends_well (process, output));
  CHECK (is_size ("sizes", 600, 450) && count_lines ("sizes") == 3);
  unlink ("1");
}

/* What a program is told about a window: the pixels of the screen that its page covers, and the
 * size in inches of a page that would fill it. Both are 0 if it is told nothing. */
#define ASK_SIZES "query=PAGE PIXELS", "query=WINDOW SIZE"
#define SIZES(pixels, inches) "PAGE PIXELS [" pixels "]\nWINDOW SIZE [" inches "]\n"
#define NO_SIZES SIZES ("?", "?")
#define FIRST_SIZES SIZES ("780 512", "9.17647059 6.02352941")

/* The sizes follow the window, and a program can ask for them at any time: with /APPEND or a new
 * page, while it buffers, and before it has drawn. That changes nothing in the window, and what
 * is drawn and not sent yet is not lost. */
static void
check_real_size (void)
{
  const char *const arguments[] = {
    PGPLOT_PAGES, "open=real/GWM/APPEND", "pixels", "begin", "lines=2", ASK_SIZES, "say=ready",
    "wait=1", ASK_SIZES, "say=again", "wait=2", "end", "finish", NULL
  };
  char output[100];
  pid_t process;

  CHECK (DRAWS ("real/GWM", "page", "pixels", "lines=0+2", ASK_SIZES, "finish"));
  CHECK (says (FIRST_SIZES));
  /* no new page begins */
  CHECK (DRAWS ("real/GWM", ASK_SIZES, "finish"));
  CHECK (says (FIRST_SIZES) && count_lines ("real") == 2);

  unlink ("1");
  unlink ("2");
  process = start_and_wait (arguments, output, sizeof (output));
  CHECK (says (FIRST_SIZES) && count_lines ("real") == 2);
  /* a margin on both sides */
  resize ("real", 1560, 900);
  let_go ("1");
  wait_until_said (output, "again\n");
  CHECK (says (SIZES ("1372 900", "18.3529412 10.5882353")));
  resize ("real", 780, 512);
  CHECK (has_size_soon ("real", 780, 512) && count_lines ("real") == 2);
  let_go ("2");
  CHECK (ends_well (process, output));
  CHECK (count (said, "giza") == 0);
  CHECK (count_lines ("real") == 3);
  unlink ("1");
  unlink ("2");

  /* margins above and below, and a window that is smaller than its page */
  resize ("real", 1560, 1200);
  CHECK (DRAWS ("real/GWM/APPEND", ASK_SIZES, "finish"));
  CHECK (says (SIZES ("1560 1024", "18.3529412 14.1176471")));
  resize ("real", 390, 512);
  CHECK (DRAWS ("real/GWM/APPEND", ASK_SIZES, "finish"));
  CHECK (says (SIZES ("390 256", "4.58823529 6.02352941")));

  /* a page that the window does not have yet, but gets with its size when that begins */
  CHECK (DRAWS ("real/GWM", "paper=400x300", ASK_SIZES, "page", ASK_SIZES, "finish"));
  CHECK (says (SIZES ("400 300", "4.58823529 6.02352941")
               SIZES ("400 300", "4.70588235 3.52941176")));

  /* one that the user does not see is still as large */
  CHECK (SAYS (0, "", "make", "icon", "--iconic", "--size", "600x450"));
  CHECK (DRAWS ("icon/GWM", ASK_SIZES, "finish"));
  CHECK (says (SIZES ("600 450", "7.05882353 5.29411765")));
  CHECK (SAYS (0, "", "destroy", "icon"));

#ifndef _GIZA_HAS_XW
  CHECK (DRAWS ("/XWINDOW", ASK_SIZES, "finish"));
  CHECK (says (SIZES ("867 669", "10.2 7.87058824")));
#endif
}

/* PGPAP with the size that would fill a window, and a page that begins then. The window keeps its
 * size, and has no margins. */
static void
check_filled (void)
{
  static const int sizes[][2] = { { 1560, 900 }, { 333, 777 }, { 1701, 1001 }, { 780, 512 } };
  size_t i;

  CHECK (DRAWS ("filled/GWM", "page", "pixels", "lines=0+2", "finish"));
  for (i = 0; i < sizeof (sizes) / sizeof (sizes[0]); i++)
    {
      const int width = sizes[i][0], height = sizes[i][1];
      char expected[100];

      resize ("filled", width, height);
      CHECK (DRAWS ("filled/GWM", "background=100", "fill", "page", "size", ASK_SIZES, "finish"));
      snprintf (expected, sizeof (expected), "size [%d %d]\nPAGE PIXELS [%d %d]\n", width, height,
                width, height);
      CHECK (says (expected));
      CHECK (is_size ("filled", width, height));
      CHECK (count_other_pixels ("filled", 0xff0000) == 0);
      /* the next program finds that page */
      CHECK (DRAWS ("filled/GWM", "page", "pixels", "size", "lines=0+4", "finish"));
      snprintf (expected, sizeof (expected), "size [%d %d]\n", width, height);
      CHECK (says (expected) && is_size ("filled", width, height));
      CHECK (count_lines ("filled") == 4);
    }

  /* A window that takes the whole screen, which is that of the dummy driver, keeps its size with
   * every page. The dummy driver would change it if the page had another one, so that no such page
   * begins here. */
  CHECK (act (event_in ("filled", GIZA_EVENT_FULL_SCREEN)) == 0);
  CHECK (DRAWS ("filled/GWM", "paper=400x300", ASK_SIZES, "finish"));
  CHECK (says (SIZES ("1024 768", "12.0470588 9.03529412")));
  CHECK (DRAWS ("filled/GWM", "background=100", "fill", "page", "size", "finish"));
  CHECK (says ("size [1024 768]\n") && is_size ("filled", 1024, 768));
  CHECK (count_other_pixels ("filled", 0xff0000) == 0);
  /* when it gives the screen back it has the size from before */
  close_window ("filled");
  CHECK (DRAWS ("filled/GWM/APPEND", "size", ASK_SIZES, "finish"));
  CHECK (says ("size [1024 768]\n" SIZES ("683 512", "9.17647059 6.02352941")));
  CHECK (has_size_soon ("filled", 780, 512));
}

/* A window that is not there, or that cannot be asked, has no size. That is no error, but the next
 * thing that is drawn is one if it cannot be. */
static void
check_no_size (void)
{
  static const char *const others[] = {
    "open=/NULL", "open=size.png/PNG", "open=size.pdf/PDF", "open=size.ps/PS", "open=size.svg/SVG"
  };
  const char *const arguments[] = {
    PGPLOT_PAGES, "open=away/GWM/APPEND", "pixels", "say=ready", "wait=1", ASK_SIZES, "fill",
    "query=WRITE ERROR", "say=asked", "wait=2", "lines=2", "finish", NULL
  };
  char output[100];
  pid_t process;
  size_t i;
  int j, private_ones, named, closed;

  CHECK (RUNS (PGPLOT_PAGES, ASK_SIZES));
  CHECK (says (NO_SIZES) && count (said, "giza") == 0);
  for (i = 0; i < sizeof (others) / sizeof (others[0]); i++)
    {
      CHECK (RUNS (PGPLOT_PAGES, others[i], "page", ASK_SIZES, "finish", ASK_SIZES));
      CHECK (says (NO_SIZES NO_SIZES) && count (said, "%giza") == 0);
    }
  unlink ("size.png");
  unlink ("size.pdf");
  unlink ("size.ps");
  unlink ("size.svg");

  /* the user closes it, or it is destroyed, or the window program is killed */
  for (j = 0; j < 3; j++)
    {
      CHECK (DRAWS ("away/GWM", "page", "pixels", "lines=0+2", "finish"));
      unlink ("1");
      unlink ("2");
      process = start_and_wait (arguments, output, sizeof (output));
      if (j == 0)
        close_window ("away");
      else if (j == 1)
        CHECK (SAYS (0, "", "destroy", "away"));
      else
        CHECK (send_signal (last_started (), SIGKILL) && ends_soon (last_started ()));
      let_go ("1");
      wait_until_said (output, "asked\n");
      CHECK (says (NO_SIZES "not filled\nWRITE ERROR []\nasked\n"));
      CHECK (count (said, "giza") == 0);
      if (j == 0)
        {
          /* it stays closed */
          count_windows (&private_ones, &named, &closed);
          CHECK (closed == 1);
        }
      let_go ("2");
      CHECK (ends_well (process, output));
      CHECK (count (said, "%giza") == (j > 0));
      if (j == 0)
        CHECK (count_lines ("away") == 3);
    }
  unlink ("1");
  unlink ("2");
}

/* A program with the locale of its user, which can write numbers with a comma, is told the same
 * sizes and has the same picture */
static void
check_commas (void)
{
  if (!write_commas ())
    {
      fprintf (stderr, "There is no locale with a comma to try\n");
      return;
    }
  setlocale (LC_ALL, "C");
  CHECK (DRAWS ("points/GWM", "page", "plot", ASK_SIZES, "query=SPARE COLORS", "finish"));
  CHECK (says (FIRST_SIZES "SPARE COLORS [272 272 335]\n"));
  CHECK (DRAWS ("commas/GWM", "commas", "page", "plot", ASK_SIZES, "query=SPARE COLORS",
                "finish"));
  CHECK (says ("commas [1 0,5]\n" FIRST_SIZES "SPARE COLORS [272 272 335]\n"));
  CHECK (are_same ("points", "commas"));
}

/* Color 0 is the paper of the next page, and PGERAS gives it to this one */
static void
check_background (void)
{
  CHECK (DRAWS ("paper/GWM", "background=100", "finish"));
  CHECK (count_other_pixels ("paper", 0) == 0);
  CHECK (DRAWS ("paper/GWM", "background=100", "page", "finish"));
  CHECK (count_other_pixels ("paper", 0xff0000) == 0);
  CHECK (DRAWS ("paper/GWM", "page", "pixels", "lines=0+3", "erase", "lines=5", "finish"));
  CHECK (count_lines ("paper") == 1);
  CHECK (DRAWS ("paper/GWM", "page", "pixels", "lines=0+3", "background=100", "erase",
                "finish"));
  CHECK (count_other_pixels ("paper", 0xff0000) == 0);
  CHECK (DRAWS ("paper/GWM", "background=100", "page", "pixels", "color=0", "lines=0+3",
                "finish"));
  CHECK (count_other_pixels ("paper", 0xff0000) == 0);
}

/* A window with many markers, and the memory that it takes */
static void
check_many (void)
{
  const double since = _giza_seconds ();
  double seconds, megabytes;

  CHECK (DRAWS ("many/GWM", "page", "pixels", "markers=" MANY_MARKERS, "finish"));
  seconds = _giza_seconds () - since;
  megabytes = footprint (last_started ());
  fprintf (stderr, MANY_MARKERS " markers: %.2f s, %.0f MB\n", seconds, megabytes);
  CHECK (count (said, "giza") == 0);
  CHECK (count_other_pixels ("many", 0) > 100000);
  /* a compiler that adds checks makes it slower too */
  if (most_megabytes <= MAX_MEGABYTES)
    CHECK (seconds < MANY_SECONDS);
  CHECK (megabytes > 0. && megabytes < most_megabytes);
  stop_program ();
}

/* The number of messages of a type that the owner of a window has written down */
static int
count_messages (const char *output, int type)
{
  char *text = slurp (output), *next = text ? strchr (text, '\n') : NULL, *end;
  int n = 0;

  for (; next; next = end)
    {
      const long value = strtol (next, &end, 10);

      if (end == next)
        break;
      n += value == type;
    }
  free (text);
  return n;
}

/* Starts the program that has a window, and waits until it can be asked for that */
static pid_t
start_owner (char *output, size_t size)
{
  static const char *const arguments[] = { "own", "mine", NULL };
  pid_t process;

  snprintf (output, size, "%s/own", directory);
  unlink (output);
  process = start (self, arguments, output);
  wait_until_said (output, "listening\n");
  return process;
}

/* Each call that draws is a message, and all between PGBBUF and PGEBUF is one */
static void
check_messages (void)
{
  char output[100];
  pid_t process = start_owner (output, sizeof (output));

  CHECK (DRAWS ("mine/GWM", "size", "rgb=1", "page", "pixels", "lines=0+100", "finish"));
  CHECK (says ("size [300 200]\ncolor 1 [1 0 0]\n"));
  CHECK (wait_for (process) == 0);
  CHECK (count_messages (output, GIZA_MESSAGE_STEPS) == 100);
  CHECK (count_messages (output, GIZA_MESSAGE_PAGE) == 1);

  process = start_owner (output, sizeof (output));
  CHECK (DRAWS ("mine/GWM/APPEND", "pixels", "begin", "lines=0+100", "begin", "lines=4", "end",
                "markers=1", "lines=5", "end", "lines=6", "finish"));
  CHECK (wait_for (process) == 0);
  CHECK (count_messages (output, GIZA_MESSAGE_STEPS) == 2);
  CHECK (count_messages (output, GIZA_MESSAGE_PAGE) == 0);
}

/* The window program is killed in the middle of a plot, after which the program goes on */
static void
check_killed (void)
{
  static const char *const rest[][8] = {
    { "lines=2", "update", "lines=3", "update", "finish" },
    { "lines=2", "page", "lines=3", "page", "finish" },
    { "markers=20000", "close" },
    { "close" },
    { "paper=300x200", "lines=1", "finish" },
  };
  const char *arguments[20] = {
    PGPLOT_PAGES, "open=killed/GWM", "ask=0", "page", "pixels", "lines=0", "update",
    "say=ready", "wait=go"
  };
  char output[100];
  size_t i;
  int j;

  for (i = 0; i < sizeof (rest) / sizeof (rest[0]); i++)
    {
      pid_t process;

      for (j = 0; j < 8 && rest[i][j]; j++)
        arguments[9 + j] = rest[i][j];
      arguments[9 + j] = "query=WRITE ERROR";
      arguments[10 + j] = "open=/NULL";
      arguments[11 + j] = "query=WRITE ERROR";
      arguments[12 + j] = "say=end";
      arguments[13 + j] = NULL;
      unlink ("go");
      process = start_and_wait (arguments, output, sizeof (output));
      CHECK (send_signal (last_started (), SIGKILL));
      CHECK (ends_soon (last_started ()));
      let_go ("go");
      CHECK (ends_well (process, output));
      CHECK (says ("\nWRITE ERROR [killed: The window program has stopped]\n"));
      CHECK (says ("\nWRITE ERROR []\nend\n"));
      CHECK (count (said, "%giza") == 1);
    }
  unlink ("go");

  /* the next program has a new window */
  CHECK (DRAWS ("killed/GWM", "page", "pixels", "lines=0", "finish"));
  CHECK (count (said, "giza") == 0);
  CHECK (count_lines ("killed") == 1);

  /* a window that is destroyed is lost too */
  {
    const char *const lost[] = {
      PGPLOT_PAGES, "open=killed/GWM", "page", "pixels", "lines=0", "say=ready", "wait=go",
      "lines=1", "finish", "query=WRITE ERROR", NULL
    };
    pid_t process = start_and_wait (lost, output, sizeof (output));

    CHECK (SAYS (0, "", "destroy", "killed"));
    let_go ("go");
    CHECK (ends_well (process, output));
    CHECK (says ("WRITE ERROR [killed: The window killed was destroyed]\n"));
    unlink ("go");
  }
}

/* A device that cannot be opened gives one message with the reason, and PGOPEN fails */
static void
check_failures (void)
{
  char *program = strdup (getenv ("GIZA_WINDOW_PROGRAM"));

  CHECK (DRAWS ("a\tb/GWM", "query=STATE"));
  CHECK (says ("opened [-1]") && says ("A window cannot have the name") && says ("[CLOSED]"));
  CHECK (count (said, "%giza") == 1);
  stop_program ();
  setenv ("GIZA_WINDOW_PROGRAM", "/no/such/program", 1);
  CHECK (DRAWS ("/GWM", "open=/NULL", "query=TYPE", "query=WRITE ERROR"));
  CHECK (says ("opened [-1]") && says ("/no/such/program") && says ("xwindows")
         && says ("opened [1]\nTYPE [NULL]\nWRITE ERROR []\n"));
  CHECK (count (said, "%giza") == 1);
  setenv ("GIZA_WINDOW_PROGRAM", program, 1);
  free (program);
}

/* Text in a font from a file, which the window program does not know, is in the window. Giza
 * can only have one if cairo is built with FreeType. */
static void
check_font_file (void)
{
  static const char *const files[] = {
    "/System/Library/Fonts/Supplemental/Arial.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf"
  };
  char font[100];
  size_t i = 0;

  while (i < sizeof (files) / sizeof (files[0]) && access (files[i], R_OK) != 0)
    i++;
  if (i == sizeof (files) / sizeof (files[0]))
    {
      fprintf (stderr, "There is no font file to try\n");
      return;
    }
  snprintf (font, sizeof (font), "font=%s", files[i]);
  setenv ("PGPLOT_PNG_WIDTH", "780", 1);
  setenv ("PGPLOT_PNG_HEIGHT", "512", 1);
  CHECK (RUNS (PGPLOT_PAGES, "open=" PNG_FILE "/PNG", "page", "pixels", font,
               "text=Some \\gawords\\u2\\d here", "finish"));
  CHECK (DRAWS ("font/GWM", "page", "pixels", font, "text=Some \\gawords\\u2\\d here", "finish",
                "query=WRITE ERROR"));
  if (count (said, "by name") == 1)
    fprintf (stderr, "This giza cannot have a font from a file\n");
  CHECK (says ("WRITE ERROR []") && count (said, "%giza") == 0);
  CHECK (count_other_pixels ("font", 0) > 2000);
  {
    cairo_surface_t *file = cairo_image_surface_create_from_png (PNG_FILE);
    cairo_surface_t *window = get_picture ("font");
    const int different = count_different (file, window);

    fprintf (stderr, "font from a file: %d of %d pixels differ\n", different, WIDTH * HEIGHT);
    CHECK (different <= MAX_DIFFERENT * WIDTH * HEIGHT);
    cairo_surface_destroy (file);
    cairo_surface_destroy (window);
  }
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");
  unlink (PNG_FILE);
}

/* Something that a window cannot have does not take other things with it */
static void
check_limits (void)
{
  CHECK (DRAWS ("huge/GWM", "page", "pixels", "lines=0+20", "huge", "lines=30+5", "finish",
                "query=WRITE ERROR"));
  CHECK (count_lines ("huge") == 25);
  CHECK (says ("WRITE ERROR [huge: It could take too much to draw this in a window]\n"));
  CHECK (count (said, "%giza") == 1);

  /* and what is outside of it is no error */
  setenv ("PGPLOT_PNG_WIDTH", "780", 1);
  setenv ("PGPLOT_PNG_HEIGHT", "512", 1);
  compare_plots ("far", PGPLOT_PAGES);
  CHECK (says ("WRITE ERROR []"));
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");
  unlink (PNG_FILE);
}

int
main (int argc, char *argv[])
{
  self = realpath (argv[0], NULL);
  if (!self)
    {
      perror (argv[0]);
      return 1;
    }
  start_time = _giza_seconds ();
  if (argc == 3 && strcmp (argv[1], "own") == 0)
    return own (argv[2], GIZA_SCREEN_PROTOCOL);
  if (argc > 1)
    return do_actions (argv + 1, argc - 1);

  set_up ();
  CHECK (chdir (directory) == 0);
  check_types ();
  check_private ();
  check_plot ();
  check_styles ();
  check_append ();
  check_first_drawing ();
  check_pages ();
  check_waiting ();
  check_two ();
  check_made ();
  check_defaults ();
  check_added_size ();
  check_new_size ();
  check_real_size ();
  check_filled ();
  check_no_size ();
  check_commas ();
  check_background ();
  check_many ();
  check_messages ();
  check_killed ();
  check_failures ();
  check_font_file ();
  check_limits ();
  stop_program ();
  clean_up ();
  free (said);
  return failures;
}
