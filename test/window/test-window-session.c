/* giza - a scientific plotting library built on cairo
 *
 * Windows that are used for a long time: what the user cannot see any more is forgotten, the
 * memory is limited, the size changes, and a window that was closed is shown again.
 *
 * The steps of a page are looked at in a sheet of this program, without a window. The other
 * checks start this program again with a list of what to draw in a window.
 */
#define TEST_NAME "test-window-session"
#include "window-programs.h"
#include "every-step.h"
#include "giza-drawing-file-private.h"
#include "giza-window-sheet.h"

#define PDF_FILE "test-window-session.pdf"

/* The pixels in each direction of an image that takes 4 megabytes, and 2 for its color indices */
#define LARGE 1000

/* How many of these are more than 100 megabytes, and the megabytes that they may take */
#define MANY_IMAGES 18
#define FEW_MEGABYTES 20
#define MEGABYTE 1048576

/* How often the size of a window changes, in how many seconds at least, and the seconds without a
 * change after which it is painted again */
#define NRESIZES 20
#define RESIZING_SECONDS 0.5
#define STEADY_SECONDS 0.1

/* Seconds for which the user drags the edge of a window */
#define DRAG_SECONDS 2.

/* A compiler can add checks that take memory of their own */
#if defined(__SANITIZE_ADDRESS__)
#define HAS_CHECKS 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define HAS_CHECKS 1
#endif
#endif
#ifndef HAS_CHECKS
#define HAS_CHECKS 0
#endif

static const double white[3] = { 1., 1., 1. };

/*************************************************************
 *
 *  What is drawn
 *
 *************************************************************/

/* The coordinates of the world are the pixels of the page, with y downwards */
static void
use_pixels (void)
{
  cpgsvp (0.f, 1.f, 0.f, 1.f);
  cpgswin (0.f, WIDTH, HEIGHT, 0.f);
}

static void
fill (int ci, float x1, float y1, float x2, float y2)
{
  use_pixels ();
  cpgsci (ci);
  cpgsfs (1);
  cpgrect (x1, x2, y1, y2);
  cpgsci (1);
}

/* An image from the pixel (x, y) on, with a size in pixels, whose values depend on a number */
static void
draw_image_at (float x, float y, float width, float height, int n, int number)
{
  float *image = malloc ((size_t) n * (size_t) n * sizeof (*image));
  const float tr[6] = {
    x - 0.5f * width / (float) n, width / (float) n, 0.f,
    y - 0.5f * height / (float) n, 0.f, height / (float) n
  };
  int i;

  CHECK (image != NULL);
  if (!image)
    return;
  for (i = 0; i < n * n; i++)
    image[i] = (float) ((i % n) * (number + 1) % 97 + (i / n) % 89);
  use_pixels ();
  cpgimag (image, n, n, 1, n, 1, n, 0.f, 190.f, tr);
  free (image);
}

/* One of the four panels of a page: it is erased, and has an image with axes and labels, whose
 * number differs from plot to plot */
static void
draw_panel (int panel, int number, int n)
{
  const int column = panel % 2, row = panel / 2;
  const float x = 390.f * (float) column, y = 256.f * (float) row;
  char title[20];

  fill (0, x, y, x + 390.f, y + 256.f);
  draw_image_at (x + 70.f, y + 50.f, 280.f, 150.f, n, number);
  snprintf (title, sizeof (title), "Plot number %03d", number);
  cpgsch (0.8f);
  cpgsvp ((x + 70.f) / WIDTH, (x + 350.f) / WIDTH, 1.f - (y + 200.f) / HEIGHT,
          1.f - (y + 50.f) / HEIGHT);
  cpgswin (0.f, 10.f, 0.f, 1.f);
  cpgbox ("BCNST", 0.f, 0, "BCNST", 0.f, 0);
  cpglab ("Position", "Value", title);
  cpgsch (1.f);
}

/* One of many images that are each covered in part by the next one */
static void
draw_large_image (int number)
{
  draw_image_at (20.f + 23.f * (float) number, 15.f + 11.f * (float) number, 300.f, 250.f,
                 LARGE, number);
}

/*************************************************************
 *
 *  Steps without a window
 *
 *************************************************************/

/* The steps of a page as the bytes that a program sends */
typedef struct
{
  unsigned char *bytes;
  size_t length;
} list_t;

static void
begin_list (void)
{
  CHECK (cpgopen (PDF_FILE "/PDF") > 0);
  cpgpap (WIDTH / 1000.f, (float) HEIGHT / WIDTH);
  cpgpage ();
  CHECK (Dev[id].width == WIDTH && Dev[id].height == HEIGHT);
}

static list_t
end_list (void)
{
  list_t list = { NULL, 0 };
  giza_saved_page_t page;
  const giza_saved_file_t file = { 1, &page };

  page.width = Dev[id].page.width;
  page.height = Dev[id].page.height;
  page.drawing = Dev[id].drawing;
  CHECK (_giza_saved_encode (&file, &list.bytes, &list.length) == 0);
  cpgclos ();
  return list;
}

static list_t
panel_list (int panel, int number)
{
  begin_list ();
  draw_panel (panel, number, 40);
  return end_list ();
}

/* The steps again, for those who own them, without holes */
static giza_drawing_t *
steps_of (const list_t *list)
{
  giza_saved_file_t file;
  giza_drawing_t *steps;

  CHECK (_giza_saved_decode (list->bytes, list->length, &file) == 0);
  steps = file.pages[0].drawing;
  steps->holes = 0;
  file.pages[0].drawing = NULL;
  _giza_saved_free (&file);
  return steps;
}

static giza_sheet_t *
new_sheet (void)
{
  giza_sheet_t *sheet = _giza_sheet_create (WIDTH, HEIGHT, 1000., white);

  if (!sheet)
    {
      fprintf (stderr, "There is not enough memory for a sheet\n");
      exit (1);
    }
  return sheet;
}

static void
add (giza_sheet_t *sheet, const list_t *list)
{
  CHECK (_giza_sheet_add (sheet, steps_of (list)) == 0);
}

static int
count_steps (const giza_sheet_t *sheet)
{
  return _giza_drawing_length (_giza_sheet_drawing (sheet));
}

static size_t
count_bytes (const giza_sheet_t *sheet)
{
  return _giza_drawing_bytes (_giza_sheet_drawing (sheet));
}

/* Whether two sheets have the same picture, as it is and after all steps were painted again at
 * two sizes, of which the last is that from before */
static int
look_the_same (giza_sheet_t *a, giza_sheet_t *b)
{
  const int width = cairo_image_surface_get_width (_giza_sheet_picture (a));
  const int height = cairo_image_surface_get_height (_giza_sheet_picture (a));
  int same = count_different (_giza_sheet_picture (a), _giza_sheet_picture (b));

  CHECK (_giza_sheet_resize (a, 2 * width, 2 * height) == 0);
  CHECK (_giza_sheet_resize (b, 2 * width, 2 * height) == 0);
  CHECK (_giza_sheet_resize (a, width, height) == 0);
  CHECK (_giza_sheet_resize (b, width, height) == 0);
  same += count_different (_giza_sheet_picture (a), _giza_sheet_picture (b));
  if (same != 0)
    fprintf (stderr, "%d pixels are different\n", same);
  return same == 0;
}

/* A plot that is drawn again and again in one of four panels */
static void
check_long_session (void)
{
  const list_t others[3] = { panel_list (1, 1), panel_list (2, 2), panel_list (3, 3) };
  const list_t plots[2] = { panel_list (0, 4), panel_list (0, 5) };
  giza_sheet_t *sheet = new_sheet (), *untidy = new_sheet (), *seen = new_sheet ();
  size_t bytes = 0;
  int nsteps = 0, most = 0, i;

  for (i = 0; i < 3; i++)
    {
      add (sheet, &others[i]);
      add (untidy, &others[i]);
      add (seen, &others[i]);
    }
  add (seen, &plots[1]);

  /* a program that ends after each plot */
  for (i = 0; i < 200; i++)
    {
      add (sheet, &plots[i % 2]);
      _giza_sheet_tidy (sheet);
      if (i == 2)
        {
          nsteps = count_steps (sheet);
          bytes = count_bytes (sheet);
        }
      if (i > 2 && (count_steps (sheet) > nsteps || count_bytes (sheet) > bytes))
        break;
    }
  if (i < 200)
    fprintf (stderr, "plot %d: %d steps with %zu bytes, and %d with %zu before\n", i,
             count_steps (sheet), count_bytes (sheet), nsteps, bytes);
  CHECK (i == 200);
  CHECK (bytes > 4 * 4 * 40 * 40 && nsteps == count_steps (seen));
  CHECK (look_the_same (sheet, seen));

  /* one that goes on */
  for (i = 0; i < 200; i++)
    {
      add (untidy, &plots[i % 2]);
      most = MAX (most, count_steps (untidy));
    }
  if (most > 3 * nsteps + 100)
    fprintf (stderr, "%d steps, and %d of them can be seen\n", most, nsteps);
  CHECK (most <= 3 * nsteps + 100);
  CHECK (look_the_same (untidy, seen));

  _giza_sheet_destroy (sheet);
  _giza_sheet_destroy (untidy);
  _giza_sheet_destroy (seen);
  for (i = 0; i < 3; i++)
    free (others[i].bytes);
  for (i = 0; i < 2; i++)
    free (plots[i].bytes);
}

/* What is under something, which is at least 5 units wide if it is a line */
static void line_inside (void) { draw_line (150.f, 150.f, 250.f, 150.f); }
static void line_at_side (void) { draw_line (150.f, 200.f, 250.f, 200.f); }
static void line_near_side (void) { draw_line (150.f, 197.f, 250.f, 197.f); }
static void line_off_side (void) { draw_line (150.f, 196.f, 250.f, 196.f); }
static void line_out (void) { draw_line (150.f, 150.f, 350.f, 170.f); }
static void text_inside (void) { cpgtext (130.f, 150.f, "Text"); }
static void text_out (void) { cpgtext (270.f, 150.f, "Text with more"); }
static void same_area (void) { fill (4, 100.f, 100.f, 300.f, 200.f); }
static void larger_area (void) { fill (4, 100.f, 100.f, 301.f, 200.f); }
static void disc_inside (void) { cpgcirc (200.f, 150.f, 30.f); }
static void disc_out (void) { cpgcirc (200.f, 150.f, 51.f); }
static void image_inside (void) { draw_image_at (100.f, 100.f, 200.f, 100.f, 10, 1); }
static void image_out (void) { draw_image_at (99.f, 100.f, 200.f, 100.f, 10, 1); }

/* A line that leaves the page, but whose clip is under the same area */
static void
clipped_line (void)
{
  cpgsvp (110.f / WIDTH, 290.f / WIDTH, 1.f - 190.f / HEIGHT, 1.f - 110.f / HEIGHT);
  cpgswin (0.f, 1.f, 0.f, 1.f);
  draw_line (-5.f, -5.f, 5.f, 5.f);
  use_pixels ();
}

/* What it is under */
static void area (void) { fill (2, 100.f, 100.f, 300.f, 200.f); }
static void image (void) { draw_image_at (100.f, 100.f, 200.f, 100.f, 10, 2); }
static void disc (void) { cpgcirc (200.f, 150.f, 110.f); }

static void
transparent_area (void)
{
  giza_set_colour_representation_alpha (17, 1., 0., 0., 0.99);
  fill (17, 100.f, 100.f, 300.f, 200.f);
}

static void
open_area (void)
{
  cpgsfs (2);
  cpgrect (100.f, 300.f, 100.f, 200.f);
  cpgsfs (3);
  cpgrect (100.f, 300.f, 100.f, 200.f);
  cpgsfs (1);
}

static void
turned_area (void)
{
  const float x[4] = { 100.f, 300.f, 301.f, 101.f }, y[4] = { 101.f, 100.f, 200.f, 201.f };

  cpgpoly (4, x, y);
}

static void
transparent_image (void)
{
  double data[4] = { 1., 2., 3., 4. }, alpha[4] = { 1., 1., 0.5, 1. };
  const double affine[6] = { 100., 0., 0., 50., 100., 100. };

  giza_render_alpha (2, 2, data, alpha, 0, 1, 0, 1, 0., 8., GIZA_EXTEND_NONE,
                     GIZA_FILTER_NEAREST, affine);
}

/* Its pixels at the sides are blended with what is under them */
static void
smooth_image (void)
{
  double data[4] = { 1., 2., 3., 4. };
  const double affine[6] = { 100., 0., 0., 50., 100., 100. };

  giza_render (2, 2, data, 0, 1, 0, 1, 0., 8., GIZA_EXTEND_NONE, GIZA_FILTER_BILINEAR, affine);
}

/* Only what is all under one later step is removed, and that does not change the picture */
static void
check_covered (void)
{
  static const struct { void (*first) (void), (*then) (void); int is_covered; } cases[] = {
    { line_inside, area, 1 }, { line_at_side, area, 0 }, { line_near_side, area, 0 },
    { line_off_side, area, 1 }, { line_out, area, 0 }, { clipped_line, area, 1 },
    { text_inside, area, 1 }, { text_out, area, 0 }, { same_area, area, 1 },
    { larger_area, area, 0 }, { disc_inside, area, 1 }, { disc_out, area, 0 },
    { image_inside, area, 1 }, { image_out, area, 0 },
    { line_inside, image, 1 }, { same_area, image, 1 }, { image_inside, image, 1 },
    { larger_area, image, 0 }, { line_at_side, image, 0 },
    { line_inside, disc, 0 }, { line_inside, transparent_area, 0 },
    { line_inside, open_area, 0 }, { line_inside, turned_area, 0 },
    { line_inside, transparent_image, 0 }, { line_inside, smooth_image, 0 },
    { area, line_inside, 0 }, { image, line_inside, 0 }
  };
  size_t i;

  for (i = 0; i < sizeof (cases) / sizeof (cases[0]); i++)
    {
      giza_sheet_t *sheets[2] = { new_sheet (), new_sheet () };
      giza_drawing_t *steps;
      list_t list;
      int nbefore, nremoved;

      begin_list ();
      use_pixels ();
      cpgslw (1);
      cpgsch (2.f);
      cases[i].first ();
      cpgsch (1.f);
      use_pixels ();
      cpgsci (3);
      cases[i].then ();
      list = end_list ();
      add (sheets[0], &list);

      steps = steps_of (&list);
      steps->holes = 1;
      CHECK (_giza_drawing_forget_covered (steps) == 0);
      steps->holes = 0;
      nbefore = _giza_drawing_length (steps);
      nremoved = _giza_drawing_forget_covered (steps);
      if ((nremoved > 0) != cases[i].is_covered)
        fprintf (stderr, "case %d: %d steps are removed\n", (int) i, nremoved);
      CHECK ((nremoved > 0) == cases[i].is_covered);
      CHECK (_giza_drawing_length (steps) == nbefore - nremoved);
      CHECK (_giza_drawing_forget_covered (steps) == 0);
      CHECK (_giza_sheet_add (sheets[1], steps) == 0);
      CHECK (look_the_same (sheets[0], sheets[1]));

      _giza_sheet_destroy (sheets[0]);
      _giza_sheet_destroy (sheets[1]);
      free (list.bytes);
    }
}

static void red_line (void) { cpgsci (2); line_inside (); }
static void green_line (void) { cpgsci (3); line_inside (); }

/* The steps of two functions */
static giza_drawing_t *
two_steps (void (*first) (void), void (*second) (void))
{
  giza_drawing_t *steps;
  list_t list;

  begin_list ();
  first ();
  second ();
  list = end_list ();
  steps = steps_of (&list);
  CHECK (steps->nsteps == 2);
  free (list.bytes);
  return steps;
}

/* Two steps that have a pen or an image together take less than two that have one each */
static void
check_shares (void)
{
  giza_drawing_t *shared = two_steps (red_line, red_line);
  giza_drawing_t *own = two_steps (red_line, green_line);
  giza_step_image_t *pixels;
  size_t bytes;

  CHECK (shared->steps[0].pen == shared->steps[1].pen);
  CHECK (own->steps[0].pen != own->steps[1].pen);
  CHECK (_giza_drawing_bytes (own) == _giza_drawing_bytes (shared) + sizeof (giza_step_pen_t));
  _giza_drawing_destroy (shared);
  _giza_drawing_destroy (own);

  own = two_steps (image, image);
  bytes = _giza_drawing_bytes (own);
  pixels = own->steps[0].image;
  CHECK (own->steps[1].image != pixels);
  _giza_release_image (own->steps[1].image);
  own->steps[1].image = pixels;
  pixels->references++;
  CHECK (_giza_drawing_bytes (own)
         == bytes - sizeof (*pixels) - 10 * 10 * sizeof (uint32_t)
         - (pixels->indices ? 10 * 10 * sizeof (*pixels->indices) : 0));
  _giza_drawing_destroy (own);
}

/* What is removed does not count, but the array that the steps are in does */
static void
check_bytes (void)
{
  list_t list;
  giza_drawing_t *steps;
  size_t bytes;

  begin_list ();
  image ();
  image ();
  line_inside ();
  text_inside ();
  list = end_list ();
  steps = steps_of (&list);
  bytes = _giza_drawing_bytes (steps);
  CHECK (bytes > 2 * 400 + (size_t) steps->nsteps * sizeof (*steps->steps));
  CHECK (bytes < 10000);
  while (steps->nsteps > 0)
    {
      size_t less;

      _giza_clear_step (&steps->steps[--steps->nsteps]);
      less = _giza_drawing_bytes (steps);
      CHECK (less < bytes);
      bytes = less;
    }
  CHECK (bytes == (size_t) steps->size * sizeof (*steps->steps));
  _giza_drawing_destroy (steps);
  free (list.bytes);
}

/* Whether an array of steps is not much larger than it has to be, and counts */
static int
has_small_array (const giza_sheet_t *sheet)
{
  const giza_drawing_t *drawing = _giza_sheet_drawing (sheet);

  return drawing->size >= drawing->nsteps && drawing->size <= 4 * drawing->nsteps + 100
    && _giza_drawing_bytes (drawing) >= (size_t) drawing->size * sizeof (*drawing->steps);
}

static void erase (void) { cpgeras (); }
static void cover (void) { fill (4, -10.f, -10.f, WIDTH + 10.f, HEIGHT + 10.f); }

/* The memory for many steps is given back when they are gone, however that is */
static void
check_given_back (void)
{
  list_t many, ends[2];
  giza_sheet_t *sheet = new_sheet ();
  int i, j;

  begin_list ();
  for (i = 0; i < 5000; i++)
    {
      cpgsci (2 + i % 2);
      draw_line (0.f, (float) (i % HEIGHT), WIDTH, (float) (i % HEIGHT));
    }
  many = end_list ();
  begin_list ();
  erase ();
  ends[0] = end_list ();
  begin_list ();
  cover ();
  ends[1] = end_list ();

  for (i = 0; i < 4; i++)
    {
      for (j = 0; j < 3; j++)
        add (sheet, &many);
      CHECK (count_steps (sheet) >= 3 * 5000 && has_small_array (sheet));
      if (i < 2)
        add (sheet, &ends[i]);
      if (i == 1)
        _giza_sheet_tidy (sheet);
      if (i == 2)
        {
          /* the least that a limit can be is the memory of two pictures */
          CHECK (_giza_sheet_resize (sheet, 100, 100) == 0);
          _giza_sheet_limit (sheet, 1);
        }
      if (i == 3)
        _giza_sheet_clear (sheet, WIDTH, HEIGHT);
      if (!has_small_array (sheet) || count_steps (sheet) > 5000)
        fprintf (stderr, "case %d: %d steps in an array for %d, which take %zu bytes\n", i,
                 count_steps (sheet), _giza_sheet_drawing (sheet)->size, count_bytes (sheet));
      CHECK (has_small_array (sheet) && count_steps (sheet) <= 5000);
      _giza_sheet_limit (sheet, SIZE_MAX);
    }
  _giza_sheet_destroy (sheet);
  free (many.bytes);
  free (ends[0].bytes);
  free (ends[1].bytes);
}

#define MANY_PLACES 131072
#define PAGES 40

/* A program that draws many steps on one page after the other does not need more memory for each,
 * though the array of the steps grows again on each. The first pages can need more. */
static void
check_many_pages (void)
{
  const double most = 3. * MANY_PLACES * sizeof (giza_step_t) / MEGABYTE;
  giza_drawing_t *drawing = _giza_drawing_create (0);
  giza_step_t step;
  double first = 0., last;
  int i, j, is_good = drawing != NULL;

  memset (&step, 0, sizeof (step));
  for (i = 0; i < PAGES && is_good; i++)
    {
      for (j = 0; j < MANY_PLACES && is_good; j++)
        is_good = _giza_drawing_add (drawing, step);
      /* such a step has nothing that has to be freed */
      drawing->nsteps = 0;
      _giza_drawing_trim (drawing);
      if (i == PAGES / 8)
        first = footprint (getpid ());
    }
  CHECK (is_good);
  last = footprint (getpid ());
  if (last > first + most)
    fprintf (stderr, "%.0f megabytes after some pages, %.0f after many\n", first, last);
  CHECK (last <= first + most || HAS_CHECKS);
  _giza_drawing_destroy (drawing);
}

/* The older steps become an image if they would take too much memory. At the same size the picture
 * is still that of the steps, also if the page does not fill it. */
static void
check_limit (void)
{
  static const int sizes[2][2] = { { WIDTH, HEIGHT }, { 1000, 401 } };
  giza_sheet_t *sheets[2] = { new_sheet (), new_sheet () };
  giza_sheet_t *all[2] = { new_sheet (), new_sheet () };
  size_t most = 0;
  int i, j;

  for (j = 0; j < 2; j++)
    {
      CHECK (_giza_sheet_resize (sheets[j], sizes[j][0], sizes[j][1]) == 0);
      CHECK (_giza_sheet_resize (all[j], sizes[j][0], sizes[j][1]) == 0);
      _giza_sheet_limit (sheets[j], FEW_MEGABYTES * (size_t) MEGABYTE);
    }
  for (i = 0; i < MANY_IMAGES; i++)
    {
      list_t list;

      begin_list ();
      draw_large_image (i);
      cpgsch (2.f);
      cpgtext (100.f + 20.f * (float) i, 400.f + 3.f * (float) i, "Text");
      cpgsch (1.f);
      list = end_list ();
      for (j = 0; j < 2; j++)
        {
          add (sheets[j], &list);
          most = MAX (most, count_bytes (sheets[j]));
          add (all[j], &list);
        }
      free (list.bytes);
    }
  if (most > FEW_MEGABYTES * (size_t) MEGABYTE)
    fprintf (stderr, "the steps took %zu bytes\n", most);
  CHECK (most > MEGABYTE && most <= FEW_MEGABYTES * (size_t) MEGABYTE);
  for (j = 0; j < 2; j++)
    {
      CHECK (count_bytes (all[j]) > 100 * (size_t) MEGABYTE);
      CHECK (look_the_same (sheets[j], all[j]));
      CHECK (_giza_sheet_has_plot (sheets[j]));
      _giza_sheet_destroy (sheets[j]);
      _giza_sheet_destroy (all[j]);
    }
}

/* With less than the memory of a picture there is still one, to which steps can be added */
static void
check_tiny_limit (void)
{
  giza_sheet_t *sheet = new_sheet (), *all = new_sheet ();
  int i;

  _giza_sheet_limit (sheet, 1);
  for (i = 0; i < 8; i++)
    {
      list_t list = panel_list (i % 4, i);

      add (sheet, &list);
      add (all, &list);
      free (list.bytes);
    }
  begin_list ();
  draw_large_image (1);
  {
    list_t list = end_list ();

    add (sheet, &list);
    add (all, &list);
    free (list.bytes);
  }
  CHECK (count_bytes (sheet) <= 2 * 4 * WIDTH * HEIGHT);
  CHECK (look_the_same (sheet, all));

  /* the image of the page is a step, which takes more memory than two pictures of a pixel */
  CHECK (_giza_sheet_resize (sheet, 1, 1) == 0);
  _giza_sheet_limit (sheet, 1);
  CHECK (_giza_drawing_length (_giza_sheet_drawing (sheet)) == 1);
  _giza_sheet_destroy (sheet);
  _giza_sheet_destroy (all);
}

/*************************************************************
 *
 *  Programs that draw in a window
 *
 *************************************************************/

/* Does what the arguments say: a name, and = and a value */
static int
be_program (char **arguments, int n)
{
  int i, j;

  for (i = 0; i < n; i++)
    {
      const char *argument = arguments[i];
      const char *value = strchr (argument, '=') ? strchr (argument, '=') + 1 : "";

      if (strncmp (argument, "open=", 5) == 0)
        {
          if (cpgopen (value) <= 0)
            return 1;
        }
      else if (strcmp (argument, "page") == 0)
        cpgpage ();
      else if (strncmp (argument, "line=", 5) == 0)
        {
          const float y = (float) (FIRST_ROW + ROWS_PER_LINE * atoi (value)) + 0.5f;

          use_pixels ();
          draw_line (0.f, y, WIDTH, y);
        }
      else if (strncmp (argument, "images=", 7) == 0)
        for (j = 0; j < atoi (value); j++)
          draw_large_image (j);
      else if (strncmp (argument, "panels=", 7) == 0)
        for (j = 0; j < atoi (value); j++)
          {
            draw_panel (0, j, LARGE);
            /* another program, as far as the window knows */
            if (j % 2 == 0)
              {
                cpgclos ();
                if (cpgopen ("panels/GWM/APPEND") <= 0)
                  return 1;
              }
          }
      else if (strcmp (argument, "ask") == 0)
        {
          float x = 100.f, y = 100.f;
          char key;

          cpgcurs (&x, &y, &key);
        }
      else if (strcmp (argument, "size") == 0)
        {
          char size[80];
          int length = sizeof (size);

          cpgqinf ("PAGE PIXELS", size, &length);
          printf ("size [%s]\n", size);
        }
      else if (strcmp (argument, "plot") == 0)
        {
          draw_image_at (100.f, 100.f, 50.f, 50.f, 50, 1);
          cpgsch (2.f);
          cpgtext (300.f, 200.f, "Text & more");
          draw_line (300.f, 300.f, 500.f, 317.f);
        }
      else
        return 2;
    }
  cpgend ();
  return failures;
}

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
    fprintf (stderr, "status %d of a program that says: %.1000s\n", status, said ? said : "");
  return status == 0;
}

#define RUNS(...) runs ((const char *const[]) { __VA_ARGS__, NULL })

/* Whether the megabytes of the window program are between two numbers. Checks of the compiler can
 * keep what is freed. */
static int
takes_between (double least, double most)
{
  const double found = footprint (last_started ());

  if ((found > least && found < most) || HAS_CHECKS)
    return 1;
  fprintf (stderr, "the window program takes %.0f megabytes\n", found);
  return 0;
}

/* The memory of the window program for more than 100 megabytes of images: with a limit it takes
 * less, and shows the same */
static void
check_memory (void)
{
  cairo_surface_t *pictures[3];
  char number[20];
  int i;

  snprintf (number, sizeof (number), "images=%d", MANY_IMAGES);
  for (i = 0; i < 3; i++)
    {
      /* the last one is no number of megabytes */
      const char *const values[3] = { NULL, "20", "-3" };

      if (values[i])
        setenv ("GIZA_WINDOW_MEMORY", values[i], 1);
      CHECK (RUNS ("open=memory/GWM", "page", number));
      CHECK (i == 1 ? takes_between (1., 200.) : takes_between (100., most_megabytes));
      pictures[i] = get_picture ("memory");
      stop_program ();
    }
  unsetenv ("GIZA_WINDOW_MEMORY");
  CHECK (count_different (pictures[0], pictures[1]) == 0);
  CHECK (count_different (pictures[0], pictures[2]) == 0);
  for (i = 0; i < 3; i++)
    if (pictures[i])
      cairo_surface_destroy (pictures[i]);
}

/* Images that are drawn in the same panel, by one program after the other and by one that goes
 * on, do not add up */
static void
check_repeated (void)
{
  CHECK (RUNS ("open=panels/GWM", "page", "panels=40"));
  CHECK (takes_between (1., 120.));
  stop_program ();
}

/* At a new size lines and text are painted again, and an image has the same pixels */
static void
check_new_size (void)
{
  cairo_surface_t *small, *large;
  int x, y, i, is_same = 1, ndetails = 0;

  CHECK (RUNS ("open=size/GWM", "page", "plot"));
  small = get_picture ("size");
  resize ("size", 2 * WIDTH, 2 * HEIGHT);
  CHECK (has_size_soon ("size", 2 * WIDTH, 2 * HEIGHT));
  large = get_picture ("size");
  if (!has_size (small, WIDTH, HEIGHT) || !has_size (large, 2 * WIDTH, 2 * HEIGHT))
    {
      CHECK (0);
      return;
    }
  for (y = 100; y < 150; y++)
    for (x = 100; x < 150; x++)
      for (i = 0; i < 4; i++)
        is_same &= pixel (large, 2 * x + i % 2, 2 * y + i / 2) == pixel (small, x, y);
  CHECK (is_same);
  CHECK (pixel (small, 110, 110) != pixel (small, 111, 110));
  /* what is painted again has parts that are smaller than a pixel was */
  for (y = 150; y < 350; y++)
    for (x = 290; x < 700; x++)
      ndetails += pixel (large, 2 * x, 2 * y) != pixel (large, 2 * x + 1, 2 * y)
        || pixel (large, 2 * x, 2 * y) != pixel (large, 2 * x, 2 * y + 1);
  CHECK (ndetails > 300);
  cairo_surface_destroy (small);
  cairo_surface_destroy (large);
}

/* While the size changes the picture is not painted again each time, but only when a size has been
 * the same for some time. On a busy machine that can also be so between two of these changes. */
static void
check_many_sizes (void)
{
  double last_change = 0.;
  int width = 0, nrepaints = 0, npauses = 0, i;

  CHECK (SAYS (0, "", "make", "often", "--size", "250x200"));
  CHECK (RUNS ("open=often/GWM/APPEND", "line=1"));
  for (i = 0; i < NRESIZES; i++)
    {
      const double time = _giza_seconds ();
      cairo_surface_t *picture;

      resize ("often", 300 + 10 * i, 200);
      npauses += i > 0 && _giza_seconds () >= last_change + STEADY_SECONDS;
      last_change = time;
      picture = get_picture ("often");
      CHECK (picture != NULL);
      if (picture)
        {
          nrepaints += i > 0 && cairo_image_surface_get_width (picture) != width;
          width = cairo_image_surface_get_width (picture);
          cairo_surface_destroy (picture);
        }
      npauses += i == NRESIZES - 1 && _giza_seconds () >= time + STEADY_SECONDS;
      pause_for (RESIZING_SECONDS / NRESIZES);
    }
  if (nrepaints > npauses)
    fprintf (stderr, "painted again %d times, with %d pauses\n", nrepaints, npauses);
  CHECK (nrepaints <= npauses);
  CHECK (has_size_soon ("often", 300 + 10 * (NRESIZES - 1), 200));
}

/* While the user drags the edge of a window programs go on to draw, also if another one waits for
 * the cursor there. What would change a window or the keyboard waits until the end of that, and is
 * not lost. */
static void
check_dragged (void)
{
  static const char *const wait_there[] = { "open=dragged/GWM/APPEND", "ask", NULL };
  giza_screen_event_t drag = event_in ("dragged", GIZA_EVENT_DRAG);
  double start_of_drag;
  pid_t waiting;

  CHECK (RUNS ("open=dragged/GWM", "page", "line=1"));
  drag.code = (int) (1000. * DRAG_SECONDS);
  CHECK (act (drag) == 0);
  start_of_drag = _giza_seconds ();
  CHECK (RUNS ("open=dragged/GWM/APPEND", "line=2", "line=4"));
  CHECK (RUNS ("open=dragged/GWM", "page", "line=1", "line=5"));
  CHECK (count_lines ("dragged") == 2);
  CHECK (RUNS ("open=dragged/GWM/APPEND", "size") && says ("size [780 512]\n"));
  CHECK (_giza_seconds () < start_of_drag + 0.5 * DRAG_SECONDS);
  CHECK (SAYS (0, "", "make", "new"));
  CHECK (_giza_seconds () > start_of_drag + 0.9 * DRAG_SECONDS);
  CHECK (RUNS ("open=dragged/GWM/APPEND", "line=3"));
  CHECK (count_lines ("dragged") == 3);

  waiting = start (self, wait_there, NULL);
  CHECK (is_waited_for ("dragged", 1));
  CHECK (act (drag) == 0);
  start_of_drag = _giza_seconds ();
  CHECK (RUNS ("open=dragged/GWM/APPEND", "line=6"));
  CHECK (RUNS ("open=dragged/GWM/APPEND", "line=7"));
  CHECK (count_lines ("dragged") == 5);
  CHECK (_giza_seconds () < start_of_drag + 0.5 * DRAG_SECONDS);
  /* the keyboard is given back when the program that has the cursor ends */
  kill (waiting, SIGTERM);
  wait_for (waiting);
  CHECK (SAYS (0, "dragged", "list"));
  CHECK (_giza_seconds () > start_of_drag + 0.9 * DRAG_SECONDS);
  CHECK (count_waiting ("dragged") == 0);
  CHECK (SAYS (0, "", "destroy", "new"));
  CHECK (SAYS (0, "", "destroy", "dragged"));
}

/* A window that the user has closed is there again with its plots and its size, or empty, or not
 * at all */
static void
check_closed (void)
{
  int private_ones, named, closed;

  CHECK (RUNS ("open=closed/GWM", "page", "line=1"));
  resize ("closed", 2 * WIDTH, 2 * HEIGHT);
  close_window ("closed");
  count_windows (&private_ones, &named, &closed);
  CHECK (closed == 1);
  CHECK (RUNS ("open=closed/GWM/APPEND", "line=5"));
  count_windows (&private_ones, &named, &closed);
  CHECK (closed == 0);
  CHECK (has_size_soon ("closed", 2 * WIDTH, 2 * HEIGHT));
  resize ("closed", WIDTH, HEIGHT);
  CHECK (has_size_soon ("closed", WIDTH, HEIGHT));
  CHECK (count_lines ("closed") == 2);

  close_window ("closed");
  CHECK (RUNS ("open=closed/GWM", "page"));
  CHECK (count_lines ("closed") == 0);
  close_window ("closed");
  CHECK (SAYS (0, "", "destroy", "closed"));
  CHECK (SAYS (1, "There is no window closed", "destroy", "closed"));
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
  if (argc > 1)
    return be_program (argv + 1, argc - 1);

  set_up ();
  giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT);
  check_covered ();
  check_shares ();
  check_bytes ();
  check_given_back ();
  check_many_pages ();
  check_long_session ();
  check_limit ();
  check_tiny_limit ();
  check_memory ();
  check_repeated ();
  check_new_size ();
  check_many_sizes ();
  check_dragged ();
  check_closed ();
  stop_program ();
  clean_up ();
  free (said);
  return failures;
}
