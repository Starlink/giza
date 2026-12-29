/* giza - a scientific plotting library built on cairo
 *
 * The spare color indices, which are above those of images: PGQINF says which of them have
 * not been set, and lines, pixels and the list in a file have their colors.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-drivers-private.h"

#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-spare-colours.dir"

#define FIRST (GIZA_COLOUR_INDEX_MAX + 1)
#define LAST GIZA_COLOUR_INDEX_LAST
#define NSPARE (LAST - FIRST + 1)

/* The size of the array for images, each way */
#define NPIXELS 32

/* The parts of the color #ffbb12, for which 187 / 255 and 18 / 255 have no exact number */
#define RED (255.f / 255.f)
#define GREEN (187.f / 255.f)
#define BLUE (18.f / 255.f)

/*************************************************************
 *
 *  Which are set
 *
 *************************************************************/

/* Whether the answer for the current device is some text, whatever the case of the question */
static int
is_spare (const char *expected)
{
  static const char *const items[] = { "SPARE COLORS", "spare colors", "Spare Colors" };
  int i, same = 1;

  for (i = 0; i < 3; i++)
    {
      char value[64] = "not changed";
      int length = sizeof (value);

      cpgqinf (items[i], value, &length);
      if (strcmp (value, expected) != 0 || length != (int) strlen (expected))
        {
          fprintf (stderr, "%s: \"%s\", not \"%s\"\n", items[i], value, expected);
          same = 0;
        }
    }
  return same;
}

static int
has_color (int ci, double red, double green, double blue)
{
  float r = -1.f, g = -1.f, b = -1.f;

  cpgqcr (ci, &r, &g, &b);
  if (fabs (r - red) < 1.e-6 && fabs (g - green) < 1.e-6 && fabs (b - blue) < 1.e-6)
    return 1;
  fprintf (stderr, "color %d is %g %g %g, not %g %g %g\n", ci, r, g, b, red, green, blue);
  return 0;
}

static void
check_numbers (void)
{
  char value[12];
  int length = sizeof (value), low = -1, high = -1, first, second, ci;
  char *messages;

  CHECK (GIZA_COLOUR_INDEX_MAX == 271 && LAST == 335);

  /* there are none without a device */
  CHECK (is_spare (""));

  first = cpgopen ("/NULL");
  CHECK (is_spare ("272 272 335"));

  /* those that are not set have the color of index 1 */
  CHECK (has_color (FIRST, 1., 1., 1.) && has_color (LAST, 1., 1., 1.));

  cpgscr (272, RED, GREEN, BLUE);
  CHECK (is_spare ("272 273 335"));
  CHECK (has_color (272, RED, GREEN, BLUE));

  /* neither the other colors nor the same one again make a difference */
  cpgscr (272, 0.f, 0.f, 0.f);
  cpgscr (16, 0.5f, 0.5f, 0.5f);
  cpgscr (271, 0.5f, 0.5f, 0.5f);
  CHECK (is_spare ("272 273 335"));

  /* the next is the first that is not set */
  cpgscr (274, 0.2f, 0.4f, 0.6f);
  CHECK (is_spare ("272 273 335"));
  cpgshls (273, 0.f, 0.5f, 1.f);
  CHECK (is_spare ("272 275 335"));

  /* there is only as much as there is room for */
  cpgqinf ("SPARE COLORS", value, &length);
  CHECK (strcmp (value, "272 275 335") == 0 && length == 11);
  length = 5;
  cpgqinf ("SPARE COLORS", value, &length);
  CHECK (strcmp (value, "272 ") == 0);

  /* each device has its own */
  second = cpgopen ("/NULL");
  CHECK (is_spare ("272 272 335"));
  CHECK (has_color (272, 1., 1., 1.));
  cpgscr (272, 0.1f, 0.2f, 0.3f);
  CHECK (is_spare ("272 273 335"));
  cpgslct (first);
  CHECK (is_spare ("272 275 335"));
  CHECK (has_color (272, 0., 0., 0.));
  cpgslct (second);
  CHECK (has_color (272, 0.1, 0.2, 0.3));

  /* all of them */
  for (ci = FIRST; ci <= LAST; ci++)
    cpgscr (ci, (float) (ci - FIRST) / NSPARE, 0.5f, 0.f);
  CHECK (is_spare ("272 336 335"));
  for (ci = FIRST; ci <= LAST; ci++)
    CHECK (has_color (ci, (double) (ci - FIRST) / NSPARE, 0.5, 0.));
  cpgclos ();

  /* a device starts without any, whatever the one before it had */
  CHECK (cpgopen ("/NULL") > 0);
  CHECK (is_spare ("272 272 335"));
  CHECK (has_color (300, 1., 1., 1.));

  /* the limits: PGQCOL and PGSCIR are for those of images */
  cpgqcol (&low, &high);
  CHECK (low == 0 && high == 271);
  cpgscir (16, 335);
  cpgqcir (&low, &high);
  CHECK (low == 16 && high == 271);
  cpgsci (LAST);
  cpgqci (&ci);
  CHECK (ci == LAST);
  catch_messages ();
  cpgsci (LAST + 1);
  cpgscr (LAST + 1, 0.f, 0.f, 0.f);
  messages = caught_messages ();
  CHECK (count (messages, "Invalid colour index") == 2);
  free (messages);
  cpgqci (&ci);
  CHECK (ci == LAST);
  CHECK (is_spare ("272 272 335"));
  cpgclos ();
  cpgslct (first);
  cpgclos ();
}

/*************************************************************
 *
 *  What is drawn
 *
 *************************************************************/

/* A line in index 300 has its color in a file */
static void
check_line (const char *device, const char *file, const char *one, const char *other)
{
  char *text;

  CHECK (cpgopen (device) > 0);
  cpgswin (0.f, 1.f, 0.f, 1.f);
  cpgscr (300, 0.25f, 0.5f, 0.75f);
  cpgsci (300);
  cpgslw (20);
  cpgmove (0.1f, 0.5f);
  cpgdraw (0.9f, 0.5f);
  cpgclos ();

  text = slurp (file);
  if (count (text, one) + count (text, other) != 1)
    {
      fprintf (stderr, "%s: not \"%s\" or \"%s\"\n", device, one, other);
      failures++;
    }
  free (text);
}

static uint32_t
get_pixel (cairo_surface_t *image, int x, int y)
{
  const unsigned char *data = cairo_image_surface_get_data (image);
  uint32_t pixel = 0;

  if (data)
    memcpy (&pixel, data + y * cairo_image_surface_get_stride (image) + 4 * x, 4);
  return pixel & 0xffffff;
}

/* The number of pixels of a color in a PNG file */
static int
count_pixels (const char *file, uint32_t colour)
{
  cairo_surface_t *image = cairo_image_surface_create_from_png (file);
  int x, y, n = 0;

  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  for (y = 0; y < cairo_image_surface_get_height (image); y++)
    for (x = 0; x < cairo_image_surface_get_width (image); x++)
      n += get_pixel (image, x, y) == colour;
  cairo_surface_destroy (image);
  return n;
}

static void
open_png (const char *device)
{
  CHECK (cpgopen (device) > 0);
  cpgsvp (0.1f, 0.9f, 0.1f, 0.9f);
  cpgswin (0.5f, NPIXELS + 0.5f, 0.5f, NPIXELS + 0.5f);
}

/* Lines and pixels in a PNG file have exactly the color that was set */
static void
check_png (void)
{
  int numbers[NPIXELS * NPIXELS], i;
  float x[2] = { 1.f, NPIXELS }, y[2] = { 5.f, 5.f };

  open_png ("line.png/PNG");
  cpgscr (300, RED, GREEN, BLUE);
  cpgsci (300);
  cpgslw (20);
  cpgline (2, x, y);
  cpgclos ();
  CHECK (count_pixels ("line.png", 0xffbb12) > 100);

  open_png ("pixels.png/PNG");
  cpgscr (300, RED, GREEN, BLUE);
  for (i = 0; i < NPIXELS * NPIXELS; i++)
    numbers[i] = 300;
  cpgpixl (numbers, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, 0.5f, NPIXELS + 0.5f, 0.5f,
           NPIXELS + 0.5f);
  cpgclos ();
  CHECK (count_pixels ("pixels.png", 0xffbb12) > 10000);
}

/* Images by value do not have a color above those of PGSCIR */
static void
check_image (void)
{
  const float tr[6] = { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };
  float data[NPIXELS * NPIXELS];
  int i, ci;

  for (i = 0; i < NPIXELS * NPIXELS; i++)
    data[i] = (float) i;

  open_png ("image.png/PNG");
  cpgscir (16, 335);
  for (ci = 16; ci <= GIZA_COLOUR_INDEX_MAX; ci++)
    cpgscr (ci, 0.f, 0.f, 1.f);
  for (ci = FIRST; ci <= LAST; ci++)
    cpgscr (ci, 1.f, 0.f, 0.f);
  cpgimag (data, NPIXELS, NPIXELS, 1, NPIXELS, 1, NPIXELS, 0.f, NPIXELS * NPIXELS, tr);
  cpgclos ();
  CHECK (count_pixels ("image.png", 0x0000ff) > 10000);
  CHECK (count_pixels ("image.png", 0xff0000) == 0);
}

/*************************************************************
 *
 *  The list in a file
 *
 *************************************************************/

/* A color of its own for each spare index */
static float
get_green (int ci)
{
  return (float) (ci - FIRST + 1) / 255.f;
}

/* Lines and pixels in all the spare colors */
static void
draw_all (void)
{
  int numbers[NSPARE], ci;

  cpgsvp (0.f, 1.f, 0.f, 1.f);
  cpgswin (0.f, 1.f, 0.f, 1.f);
  for (ci = FIRST; ci <= LAST; ci++)
    {
      const float y = 0.1f + 0.4f * (float) (ci - FIRST) / NSPARE;

      cpgscr (ci, 1.f, get_green (ci), 0.f);
      cpgsci (ci);
      cpgmove (0.1f, y);
      cpgdraw (0.9f, y);
      numbers[ci - FIRST] = ci;
    }
  cpgpixl (numbers, NSPARE, 1, 1, NSPARE, 1, 1, 0.1f, 0.9f, 0.6f, 0.9f);
}

/* The number of lines and of pixels in the list of a file that have their spare color */
static int
count_colours (int type, const char *file)
{
  giza_saved_file_t saved = { 0, NULL };
  struct stat info;
  char *data = slurp (file);
  int i, x, n = 0;

  CHECK (data && stat (file, &info) == 0
         && _giza_saved_get (type, (unsigned char *) data, (size_t) info.st_size, &saved) == 0);
  free (data);
  for (i = 0; saved.npages == 1 && i < saved.pages[0].drawing->nsteps; i++)
    {
      const giza_step_t *step = &saved.pages[0].drawing->steps[i];
      const giza_step_pen_t *pen = step->pen;

      if (step->kind == GIZA_STEP_LINE && pen->colour_index >= FIRST)
        n += pen->colour_index <= LAST && pen->colour[0] == 1. && pen->colour[2] == 0.
          && fabs (pen->colour[1] - get_green (pen->colour_index)) < 1.e-6;
      else if (step->kind == GIZA_STEP_IMAGE && step->image->indices)
        for (x = 0; x < cairo_image_surface_get_width (step->image->pixels); x++)
          n += step->image->indices[x] == FIRST + x
            && get_pixel (step->image->pixels, x, 0) == 0xff0000u + ((unsigned) x + 1) * 0x100;
    }
  _giza_saved_free (&saved);
  return n;
}

/* The list keeps the number and the color of each spare index, also when a device adds to the
 * file and sets the same indices to other colors */
static void
check_list (int type, const char *file, const char *device)
{
  char name[64];
  int ci;

  snprintf (name, sizeof (name), "%s/%s", file, device);
  CHECK (cpgopen (name) > 0);
  draw_all ();
  cpgclos ();
  CHECK (count_colours (type, file) == 2 * NSPARE);

  snprintf (name, sizeof (name), "%s/%s/APPEND", file, device);
  CHECK (cpgopen (name) > 0);
  CHECK (is_spare ("272 272 335"));
  cpgswin (0.f, 1.f, 0.f, 1.f);
  for (ci = FIRST; ci <= LAST; ci++)
    cpgscr (ci, 0.f, 0.f, 1.f);
  cpgmove (0.f, 0.f);
  cpgdraw (1.f, 1.f);
  cpgclos ();
  CHECK (count_colours (type, file) == 2 * NSPARE);
}

int
main (void)
{
  char directory[4096];

  if (!getcwd (directory, sizeof (directory))
      || (mkdir (DIR_NAME, 0777) != 0 && access (DIR_NAME, W_OK) != 0)
      || chdir (DIR_NAME) != 0)
    return 1;

  giza_set_page_style (GIZA_PAGE_STYLE_GIZA);
  check_numbers ();
  check_line ("line.svg/SVG", "line.svg", "rgb(25%, 50%, 75%)", "rgb(25%,50%,75%)");
  check_line ("line.ps/PS", "line.ps", "0.25 0.5 0.75 r", "0.25 0.5 0.75 setrgbcolor");
  check_png ();
  check_image ();

  giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT);
  check_numbers ();
  check_line ("line.svg/SVG", "line.svg", "rgb(25%, 50%, 75%)", "rgb(25%,50%,75%)");
  check_line ("line.ps/CPS", "line.ps", "0.25 0.5 0.75 r", "0.25 0.5 0.75 setrgbcolor");
  /* this device is gray */
  check_line ("line.ps/PS", "line.ps", "0.4525 g", "0.4525 setgray");
  check_png ();
  check_image ();
  check_list (GIZA_DEVICE_PDF, "list.pdf", "PDF");
  check_list (GIZA_DEVICE_SVG, "list.svg", "SVG");

  CHECK (chdir (directory) == 0);
  return failures;
}
