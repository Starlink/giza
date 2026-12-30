/* giza - a scientific plotting library built on cairo
 *
 * Test that PGPAGE goes on in the next panel. PGPLOT draws there at once with the viewport and
 * the window that are set (pgpage.f and pgvw.f), so that a program can set them once for all
 * panels. PGQVP and PGQWIN then return what they did before.
 *
 * A page with panels has to look like one without them, on which each viewport is set to its
 * place in the panel.
 */

#include "giza-private.h"
#include "giza-drawing-private.h"
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>
#include "check.h"

#define DIR_NAME "test-page-panel.dir"

/* The size of the pictures that are compared */
#define WIDTH 600
#define HEIGHT 600

typedef struct
{
  float x1, x2, y1, y2;
} limits_t;

/* What a program calls once, before the first PGPAGE */
typedef struct
{
  const char *name;
  void (*set) (void);
} settings_t;

/* The panels as in PGSUBP, the one that PGPANL selects before the first PGPAGE, or 0, and
 * whether PGPAP is called first. Without that the first PGPAGE does not start a new page. */
typedef struct
{
  int nx, ny;
  int ix, iy;
  int is_sized;
} panels_t;

static char what[200];        /* is checked now */

static void
set_viewport (void)
{
  cpgsvp (0.2f, 0.9f, 0.1f, 0.7f);
  cpgswin (0.f, 10.f, 0.f, 8.f);
}

static void
set_inches (void)
{
  cpgvsiz (0.3f, 1.1f, 0.2f, 0.7f);
  cpgswin (0.f, 10.f, 0.f, 8.f);
}

static void
set_standard (void)
{
  cpgvstd ();
  cpgswin (0.f, 10.f, 0.f, 8.f);
}

static void
set_adjusted (void)
{
  cpgsvp (0.1f, 0.8f, 0.2f, 0.9f);
  cpgwnad (0.f, 10.f, 0.f, 8.f);
}

static void
set_reversed (void)
{
  cpgsvp (0.2f, 0.9f, 0.1f, 0.7f);
  cpgswin (10.f, 0.f, 8.f, 0.f);
}

/* In Giza there is no clipping from PGSCLP (0) to PGSCLP (1), so that the line that leaves the
 * viewport goes on over the other panels. PGPLOT clips that line: with each change of the page, the
 * panel, the viewport or the window, pgvw.f sets the area to clip to whatever PGSCLP was given, and
 * only the next PGBOX, PGAXIS or PGSCLP (0) removes it, or PGUNSA after a PGSAVE without clipping,
 * and with that PGGRAY. */
static void
set_without_clipping (void)
{
  cpgsclp (0);
  set_viewport ();
}

/* A line that leaves the viewport at both ends, a frame, and a line that stays in it. Each panel has
 * another color. The first line is drawn before PGBOX, as that sets the clipping again. */
static void
draw (int number)
{
  const float x1[2] = { -3.f, 14.f }, y1[2] = { 1.f, 11.f };
  const float x2[3] = { 1.f, 9.f, 6.f }, y2[3] = { 7.f, 5.f, 1.f };

  cpgsci (number % 6 + 2);
  cpgline (2, x1, y1);
  cpgbox ("BC", 0.f, 0, "BC", 0.f, 0);
  cpgline (3, x2, y2);
}

/* The width and height of the page in inches. This is 564 or 510 pixels, 432 points or 5994
 * thousandths of an inch, so that each panel is a whole number of units wide and high. */
#define PAGE_SIZE 5.9943

/* Opens a device with a page of that size */
static void
open_page (const char *device, const panels_t *panels)
{
  if (panels->is_sized)
    {
      CHECK (cpgopen (device) > 0);
      cpgpap ((float) PAGE_SIZE, 1.f);
    }
  else
    CHECK (giza_open_device_size (device, "test", PAGE_SIZE, PAGE_SIZE, GIZA_UNITS_INCHES) > 0);
  cpgask (0);
  CHECK (Dev[id].width % abs (panels->nx) == 0);
  CHECK (Dev[id].height % panels->ny == 0);
}

/* What is on the current page, on a clear picture. The caller frees it. */
static cairo_surface_t *
make_picture (void)
{
  cairo_surface_t *picture = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, WIDTH, HEIGHT);
  cairo_t *context = cairo_create (picture);

  cairo_scale (context, (double) WIDTH / Dev[id].width, (double) HEIGHT / Dev[id].height);
  if (Dev[id].drawing)
    _giza_drawing_replay (Dev[id].drawing, context);
  else
    {
      cairo_set_source_surface (context, Dev[id].surface, 0., 0.);
      cairo_pattern_set_filter (cairo_get_source (context), CAIRO_FILTER_NEAREST);
      cairo_paint (context);
    }
  CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
  cairo_destroy (context);
  cairo_surface_flush (picture);
  return picture;
}

/* The number of pixels of two pictures that are not the same. The places are calculated in
 * different ways, so that smooth edges can differ a little. */
static int
count_different (cairo_surface_t *one, cairo_surface_t *other)
{
  const unsigned char *a = cairo_image_surface_get_data (one);
  const unsigned char *b = cairo_image_surface_get_data (other);
  const int size = HEIGHT * cairo_image_surface_get_stride (one);
  int i, n = 0;

  for (i = 0; i < size; i += 4)
    if (abs (a[i] - b[i]) > 40 || abs (a[i + 1] - b[i + 1]) > 40
        || abs (a[i + 2] - b[i + 2]) > 40 || abs (a[i + 3] - b[i + 3]) > 40)
      n++;
  return n;
}

/* Goes to the panel after one, as pgpage.f does. Returns 1 if that is on a new page. */
static int
go_on (const panels_t *panels, int *ix, int *iy)
{
  const int nx = abs (panels->nx);

  if (panels->nx > 0)
    {
      if (++*ix <= nx)
        return 0;
      *ix = 1;
      if (++*iy <= panels->ny)
        return 0;
    }
  else
    {
      if (++*iy <= panels->ny)
        return 0;
      *iy = 1;
      if (++*ix <= nx)
        return 0;
    }
  *ix = *iy = 1;
  return 1;
}

/* The page as it should be: without panels, with those from the first to the last one drawn */
static cairo_surface_t *
make_expected (const char *device, const panels_t *panels, const limits_t *viewport,
               const limits_t *window, int first, int last, const int *ix, const int *iy,
               int clipping)
{
  const float nx = (float) abs (panels->nx), ny = (float) panels->ny;
  cairo_surface_t *picture;
  int i;

  open_page (device, panels);
  cpgsclp (clipping);
  cpgpage ();
  for (i = first; i <= last; i++)
    {
      const float left = (float) (ix[i] - 1), below = ny - (float) iy[i];

      cpgsvp ((left + viewport->x1) / nx, (left + viewport->x2) / nx,
              (below + viewport->y1) / ny, (below + viewport->y2) / ny);
      cpgswin (window->x1, window->x2, window->y1, window->y2);
      draw (i);
    }
  picture = make_picture ();
  cpgclos ();
  return picture;
}

static int
is_same (const limits_t *a, const limits_t *b)
{
  return fabsf (a->x1 - b->x1) < 1.e-5f && fabsf (a->x2 - b->x2) < 1.e-5f
    && fabsf (a->y1 - b->y1) < 1.e-5f && fabsf (a->y2 - b->y2) < 1.e-5f;
}

static void
get_limits (limits_t *viewport, limits_t *window)
{
  cpgqvp (0, &viewport->x1, &viewport->x2, &viewport->y1, &viewport->y2);
  cpgqwin (&window->x1, &window->x2, &window->y1, &window->y2);
}

/* Draws in all the panels of a page and in some of the next one */
static void
check_panels (const char *device, const char *other, const panels_t *panels,
              const settings_t *settings)
{
  enum { MOST = 12 };
  const int n = abs (panels->nx) * panels->ny + 3;
  const int clipping = settings->set != set_without_clipping;
  limits_t viewport, window, viewport_now, window_now;
  cairo_surface_t *pictures[MOST];
  int ix[MOST], iy[MOST], first[MOST];
  int x = abs (panels->nx), y = panels->ny, i;

  CHECK (n <= MOST);
  open_page (device, panels);
  cpgsubp (panels->nx, panels->ny);
  if (panels->ix > 0)
    {
      x = panels->ix;
      y = panels->iy;
      cpgpanl (x, y);
    }
  settings->set ();
  get_limits (&viewport, &window);

  for (i = 0; i < n; i++)
    {
      const int is_new = go_on (panels, &x, &y);

      ix[i] = x;
      iy[i] = y;
      first[i] = is_new || i == 0 ? i : first[i - 1];
      cpgpage ();
      get_limits (&viewport_now, &window_now);
      CHECK (is_same (&viewport_now, &viewport));
      CHECK (is_same (&window_now, &window));
      draw (i);
      pictures[i] = make_picture ();
    }
  cpgclos ();

  for (i = 0; i < n; i++)
    {
      cairo_surface_t *expected = make_expected (other, panels, &viewport, &window, first[i], i,
                                                 ix, iy, clipping);
      const int different = count_different (pictures[i], expected);

      if (different > 0)
        {
          fprintf (stderr, "%s, %d by %d panels from %d, %d, PGPAP %d, %s, PGPAGE %d: "
                   "%d pixels are not as in panel %d, %d\n", what, panels->nx, panels->ny,
                   panels->ix, panels->iy, panels->is_sized, settings->name, i + 1, different, ix[i], iy[i]);
          failures++;
        }
      cairo_surface_destroy (expected);
      cairo_surface_destroy (pictures[i]);
    }
}

/* PGPAGE goes through all the panels also if nothing is drawn in them */
static void
check_empty (const char *device, const char *other, int is_sized)
{
  const panels_t panels = { 2, 1, 0, 0, is_sized };
  const int ix[1] = { 1 }, iy[1] = { 1 };
  limits_t viewport, window;
  cairo_surface_t *picture, *expected;
  int i;

  open_page (device, &panels);
  cpgsubp (2, 1);
  set_viewport ();
  get_limits (&viewport, &window);
  for (i = 0; i < 3; i++)
    cpgpage ();
  draw (0);
  picture = make_picture ();
  cpgclos ();
  expected = make_expected (other, &panels, &viewport, &window, 0, 0, ix, iy, 1);
  if (count_different (picture, expected) > 0)
    {
      fprintf (stderr, "%s, PGPAP %d: the third PGPAGE does not return to the first panel\n",
               what, is_sized);
      failures++;
    }
  cairo_surface_destroy (picture);
  cairo_surface_destroy (expected);
}

/* giza_change_page does the same */
static void
check_own_interface (const char *device, const char *other)
{
  const panels_t panels = { 2, 2, 0, 0, 0 };
  const int ix[4] = { 1, 2, 1, 2 }, iy[4] = { 1, 1, 2, 2 };
  limits_t viewport, window;
  cairo_surface_t *picture, *expected;
  int i;

  open_page (device, &panels);
  giza_subpanel (2, 2);
  giza_set_viewport (0.2, 0.9, 0.1, 0.7);
  giza_set_window (0., 10., 0., 8.);
  get_limits (&viewport, &window);
  for (i = 0; i < 4; i++)
    {
      giza_change_page ();
      draw (i);
    }
  picture = make_picture ();
  giza_close_device ();
  expected = make_expected (other, &panels, &viewport, &window, 0, 3, ix, iy, 1);
  if (count_different (picture, expected) > 0)
    {
      fprintf (stderr, "%s: giza_change_page does not go on in the next panel\n", what);
      failures++;
    }
  cairo_surface_destroy (picture);
  cairo_surface_destroy (expected);
}

/* A Cairo device has no context between two drawings. giza_change_page has nothing to say then, and
 * the next drawing is in the panel that it has gone to. */
static void
check_without_context (void)
{
  cairo_surface_t *surfaces[2];
  cairo_t *contexts[2];
  const unsigned char *pixels;
  char *messages;
  int i, row, column, stride;

  for (i = 0; i < 2; i++)
    {
      surfaces[i] = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, 600, 600);
      contexts[i] = cairo_create (surfaces[i]);
    }

  CHECK (giza_open_device_size_cairo (600., 600., GIZA_UNITS_PIXELS) > 0);
  CHECK (giza_set_cairo_context (contexts[0]) == 0);
  giza_subpanel (2, 2);
  giza_set_viewport (0.2, 0.8, 0.2, 0.8);
  giza_set_window (0., 1., 0., 1.);
  giza_release_cairo_context ();

  catch_messages ();
  for (i = 0; i < 6; i++)
    giza_change_page ();
  messages = caught_messages ();
  if (!messages || messages[0] != '\0')
    {
      fprintf (stderr, "no context: %s", messages ? messages : "no file\n");
      failures++;
    }
  free (messages);

  /* the sixth call has gone to the panel at the top right */
  CHECK (giza_set_cairo_context (contexts[1]) == 0);
  giza_set_fill (GIZA_FILL_SOLID);
  giza_rectangle (0., 1., 0., 1.);
  giza_release_cairo_context ();
  giza_close_device ();

  cairo_surface_flush (surfaces[1]);
  pixels = cairo_image_surface_get_data (surfaces[1]);
  stride = cairo_image_surface_get_stride (surfaces[1]);
  for (row = 0; row < 2; row++)
    for (column = 0; column < 2; column++)
      {
        const unsigned char *panel = pixels + 300 * row * stride + 4 * 300 * column;
        const int is_here = row == 0 && column == 1;

        CHECK ((panel[150 * stride + 4 * 150 + 3] != 0) == is_here);
        CHECK ((panel[70 * stride + 4 * 230 + 3] != 0) == is_here);
        CHECK (panel[50 * stride + 4 * 50 + 3] == 0);
        CHECK (panel[250 * stride + 4 * 250 + 3] == 0);
      }

  for (i = 0; i < 2; i++)
    {
      cairo_destroy (contexts[i]);
      cairo_surface_destroy (surfaces[i]);
    }
}

int
main (void)
{
  static const settings_t settings[] = {
    { "PGSVP", set_viewport }, { "PGVSIZ", set_inches }, { "PGVSTD", set_standard },
    { "PGWNAD", set_adjusted }, { "a reversed window", set_reversed },
    { "PGSCLP (0)", set_without_clipping }
  };
  static const panels_t panels[] = {
    { 3, 2, 0, 0, 0 }, { -3, 2, 0, 0, 1 }, { 2, 1, 0, 0, 1 }, { -1, 3, 0, 0, 0 },
    { 3, 2, 2, 1, 1 }, { -3, 2, 1, 2, 0 }, { 3, 2, 3, 2, 0 }
  };
  static const int styles[2] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };
  static const char *const types[3] = { "PNG", "PDF", "SVG" };
  int i, j, k, l;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return EXIT_FAILURE;
    }

  for (i = 0; i < 2; i++)
    for (j = 0; j < 3; j++)
      {
        char device[40], other[40];

        giza_set_page_style (styles[i]);
        snprintf (device, sizeof (device), "panels/%s", types[j]);
        snprintf (other, sizeof (other), "one/%s", types[j]);
        snprintf (what, sizeof (what), "%s, %s page", types[j], i == 0 ? "Giza's" : "PGPLOT's");
        for (k = 0; k < (int) (sizeof (panels) / sizeof (panels[0])); k++)
          for (l = 0; l < (int) (sizeof (settings) / sizeof (settings[0])); l++)
            check_panels (device, other, &panels[k], &settings[l]);
        check_empty (device, other, 0);
        check_empty (device, other, 1);
        check_own_interface (device, other);
      }

  check_without_context ();

  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
