/* giza - a scientific plotting library built on cairo
 *
 * What is filled of a polygon that crosses itself: the points from which a line to the outside
 * crosses the outline an odd number of times, as in grfa.f, psdriv.f and pghtch.f. So the
 * middle of a star that is drawn with five lines is empty. The letters of a font are filled
 * where their outlines go around a point, so that parts which overlap have no gap, and so are
 * the regions of errors where a curve crosses itself. A list of what is drawn says which rule
 * each step has.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-file-private.h"
#include "giza-drawing-private.h"
#include "giza-transforms-private.h"

#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-star-fill.dir"

/* A star around the middle of the page, whose points are 0.9 from it, and that of its inner
 * corners 0.34 */
static void
draw_star (int fill)
{
  float x[5], y[5];
  int i;

  for (i = 0; i < 5; i++)
    {
      const double angle = acos (-1.) * (0.5 + 0.8 * i);

      x[i] = (float) (0.9 * cos (angle));
      y[i] = (float) (0.9 * sin (angle));
    }
  cpgsvp (0., 1., 0., 1.);
  cpgswin (-1., 1., -1., 1.);
  cpgsci (2);
  cpgsfs (fill);
  cpgshs (30., 1., 0.);
  cpgpoly (5, x, y);
}

/* The number of red pixels in a square around (x, y), in the units of the star */
static int
count_red (cairo_surface_t *image, double x, double y)
{
  const int width = cairo_image_surface_get_width (image);
  const int height = cairo_image_surface_get_height (image);
  const int stride = cairo_image_surface_get_stride (image);
  const unsigned char *data = cairo_image_surface_get_data (image);
  int row, column, n = 0;

  for (row = (int) ((0.95 - y) * height / 2.); row < (1.05 - y) * height / 2.; row++)
    for (column = (int) ((0.95 + x) * width / 2.); column < (1.05 + x) * width / 2.; column++)
      {
        const uint32_t pixel = *(const uint32_t *) (data + row * stride + 4 * column);

        n += ((pixel >> 16) & 255) > 20 + ((pixel >> 8) & 255);
      }
  return n;
}

static void
check_image (cairo_surface_t *image, int has_middle)
{
  cairo_surface_flush (image);
  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  CHECK ((count_red (image, 0., 0.) > 10) == has_middle);
  CHECK (count_red (image, 0., 0.5) > 10);
  cairo_surface_destroy (image);
}

/* The same for a page that is drawn from a list */
static void
check_list (const giza_drawing_t *list, int has_middle)
{
  cairo_surface_t *image = cairo_image_surface_create (CAIRO_FORMAT_RGB24, 600, 600);
  cairo_t *context = cairo_create (image);

  cairo_set_source_rgb (context, 1., 1., 1.);
  cairo_paint (context);
  cairo_scale (context, 600. / Dev[id].width, 600. / Dev[id].height);
  _giza_drawing_replay (list, context);
  CHECK (cairo_status (context) == CAIRO_STATUS_SUCCESS);
  cairo_destroy (context);
  check_image (image, has_middle);
}

/* The same for the list of the current page, and for one that is written and read again. An
 * older giza refuses a version that it does not know, and knows only 1. */
static void
check_lists (int has_middle, int version)
{
  giza_saved_page_t page = { 10., 10., Dev[id].drawing };
  const giza_saved_file_t file = { 1, &page };
  giza_saved_file_t read;
  unsigned char *data;
  size_t length;

  check_list (page.drawing, has_middle);
  CHECK (_giza_saved_encode (&file, &data, &length) == 0);
  /* it follows a signature of 8 bytes */
  CHECK (_giza_get_32 (data + 8) == (uint32_t) version);
  CHECK (_giza_saved_decode (data, length, &read) == 0);
  CHECK (_giza_same_step (&page.drawing->steps[page.drawing->nsteps - 1],
                          &read.pages[0].drawing->steps[read.pages[0].drawing->nsteps - 1]));
  check_list (read.pages[0].drawing, has_middle);
  _giza_saved_free (&read);

  /* version 1 does not have what a list of version 2 is for */
  if (version == 2)
    {
      data[8] = 1;
      CHECK (_giza_saved_decode (data, length, &read) == GIZA_SAVED_DAMAGED);
      _giza_saved_free (&read);
    }
  free (data);
}

static void
check_star (int style, int fill)
{
  giza_step_t *step, other;

  CHECK (cpgopen ("a.png/PNG") > 0);
  draw_star (fill);
  cpgclos ();
  check_image (cairo_image_surface_create_from_png ("a.png"), 0);

  /* PGPLOT's pages have a list of what is drawn */
  if (style == GIZA_PAGE_STYLE_GIZA)
    return;
  CHECK (cpgopen ("b.svg/SVG") > 0);
  draw_star (fill);
  step = &Dev[id].drawing->steps[Dev[id].drawing->nsteps - 1];
  CHECK (step->kind == (fill == 1 ? GIZA_STEP_FILL : GIZA_STEP_LINE));
  CHECK (step->rule == CAIRO_FILL_RULE_EVEN_ODD);
  check_lists (0, 2);

  /* a list of version 1, whose steps have the other rule, is drawn as it was */
  other = *step;
  other.rule = CAIRO_FILL_RULE_WINDING;
  CHECK (!_giza_same_step (step, &other) && !_giza_same_area (step, &other));
  step->rule = CAIRO_FILL_RULE_WINDING;
  check_lists (1, 1);
  cpgclos ();
}

/* The shaded region of errors around a curve with a loop, by both functions. The curve comes from
 * the lower left, turns back at the top and goes on to the lower right, so that it crosses its
 * first part from left to right too. What is shaded there twice is around the middle of the page,
 * and the region of the top, which is there once, around (0, 0.5). */
static void
draw_loop (int dir, int is_float)
{
  static const double error = 0.3;
  /* the region is above the curve, below it, or on both sides */
  const double shift = dir == 7 ? -0.5 * error : dir == 8 ? 0.5 * error : 0.;
  const double x[] = { -0.8, 0.6, -0.6, 0.8 };
  const double y[] = { shift - 2. / 3., shift + 0.5, shift + 0.5, shift - 2. / 3. };
  const double errors[] = { error, error, error, error };
  float xs[4], ys[4], errors_s[4];
  int i;

  for (i = 0; i < 4; i++)
    {
      xs[i] = (float) x[i];
      ys[i] = (float) y[i];
      errors_s[i] = (float) errors[i];
    }
  cpgsvp (0., 1., 0., 1.);
  cpgswin (-1., 1., -1., 1.);
  cpgsci (2);
  if (is_float)
    cpgerrb (dir, 4, xs, ys, errors_s, 1.);
  else
    giza_error_bars (dir, 4, x, y, errors, 1.);
}

static void
check_loop (int style, int dir, int is_float)
{
  CHECK (cpgopen ("a.png/PNG") > 0);
  draw_loop (dir, is_float);
  cpgclos ();
  check_image (cairo_image_surface_create_from_png ("a.png"), 1);

  if (style == GIZA_PAGE_STYLE_GIZA)
    return;
  CHECK (cpgopen ("b.svg/SVG") > 0);
  draw_loop (dir, is_float);
  CHECK (Dev[id].drawing->nsteps == 1);
  check_lists (1, 1);
  cpgclos ();
}

/* Each letter of the font is a cross of two bars. Both go around its middle in the same
 * direction. */
static cairo_status_t
draw_cross (cairo_scaled_font_t *font, unsigned long glyph, cairo_t *context,
            cairo_text_extents_t *extents)
{
  (void) font;
  (void) glyph;
  (void) extents;
  cairo_rectangle (context, -0.8, -0.2, 1.6, 0.4);
  cairo_rectangle (context, -0.2, -0.8, 0.4, 1.6);
  cairo_fill (context);
  return CAIRO_STATUS_SUCCESS;
}

/* A letter of a font that was loaded from a file, which the window program gets as a path */
static void
check_letter (void)
{
  cairo_font_face_t *face = cairo_user_font_face_create ();
  giza_font_t font;
  char family[] = "crosses";
  giza_font_t *old_font;
  int nsteps;

  CHECK (cpgopen ("c.svg/SVG") > 0);
  cpgsci (2);
  _giza_set_trans (GIZA_TRANS_IDEN);

  memset (&font, 0, sizeof (font));
  font.family = family;
  font.from_file = 1;
  old_font = Dev[id].Font;
  Dev[id].Font = &font;
  cairo_user_font_face_set_render_glyph_func (face, draw_cross);
  cairo_set_font_face (Dev[id].context, face);
  cairo_set_font_size (Dev[id].context, 0.5 * Dev[id].height);
  cairo_move_to (Dev[id].context, 0.5 * Dev[id].width, 0.5 * Dev[id].height);

  /* only whether there is a window is looked at */
  nsteps = Dev[id].drawing->nsteps;
  Dev[id].screen = (struct giza_screen_device *) &font;
  _giza_ink_text ("a");
  Dev[id].screen = NULL;
  Dev[id].Font = old_font;
  cairo_font_face_destroy (face);

  CHECK (Dev[id].drawing->nsteps == nsteps + 1);
  CHECK (Dev[id].drawing->steps[nsteps].kind == GIZA_STEP_FILL);
  CHECK (Dev[id].drawing->steps[nsteps].rule == CAIRO_FILL_RULE_WINDING);
  /* a list without a polygon is one that an older giza can read */
  check_lists (1, 1);
  cpgclos ();
}

int
main (void)
{
  static const int styles[] = { GIZA_PAGE_STYLE_GIZA, GIZA_PAGE_STYLE_PGPLOT };
  int style, dir;

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  for (style = 0; style < 2; style++)
    {
      CHECK (giza_set_page_style (styles[style]) == 0);
      check_star (styles[style], 1);
      check_star (styles[style], 3);
      for (dir = 7; dir <= 9; dir++)
        {
          check_loop (styles[style], dir, 0);
          check_loop (styles[style], dir, 1);
        }
    }
  check_letter ();
  return failures != 0;
}
