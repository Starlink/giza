/* giza - a scientific plotting library built on cairo
 *
 * A page with steps of every kind, which more than one test draws. The device is open, and has
 * a window from 0 to 1.
 */
#ifndef GIZA_TEST_EVERY_STEP_H
#define GIZA_TEST_EVERY_STEP_H

#include "check.h"
#include <cpgplot.h>
#include <giza.h>

/* The images: one with every color index, and one with a few */
#define WIDTH_OF_ALL 17
#define HEIGHT_OF_ALL 16
#define NPIXELS 3

/* Text that looks like what the list is found by */
#define MARKS "</svg> endobj startxref 9 %%EOF xref trailer </metadata> <giza:drawing>"

static void
draw_line (float x1, float y1, float x2, float y2)
{
  const float x[2] = { x1, x2 }, y[2] = { y1, y2 };

  cpgline (2, x, y);
}

/* An image of a few pixels, which have an alpha of their own if there is any */
static void
draw_small_image (int has_alpha)
{
  double data[NPIXELS * NPIXELS], alpha[NPIXELS * NPIXELS];
  const double affine[6] = { 0.3 / NPIXELS, 0., 0., 0.3 / NPIXELS, 0.6, 0.1 };
  int i;

  for (i = 0; i < NPIXELS * NPIXELS; i++)
    {
      data[i] = i;
      alpha[i] = i / (NPIXELS * NPIXELS - 1.);
    }
  if (has_alpha)
    giza_render_alpha (NPIXELS, NPIXELS, data, alpha, 0, NPIXELS - 1, 0, NPIXELS - 1, 0., 8.,
                       GIZA_EXTEND_NONE, GIZA_FILTER_NEAREST, affine);
  else
    giza_render (NPIXELS, NPIXELS, data, 0, NPIXELS - 1, 0, NPIXELS - 1, 0., 8.,
                 GIZA_EXTEND_NONE, GIZA_FILTER_NEAREST, affine);
}

/* An image with each color index */
static void
draw_all_colours (void)
{
  int indices[WIDTH_OF_ALL * HEIGHT_OF_ALL], i;

  CHECK (WIDTH_OF_ALL * HEIGHT_OF_ALL == GIZA_COLOUR_INDEX_MAX + 1);
  for (i = 0; i < WIDTH_OF_ALL * HEIGHT_OF_ALL; i++)
    indices[i] = i;
  cpgpixl (indices, WIDTH_OF_ALL, HEIGHT_OF_ALL, 1, WIDTH_OF_ALL, 1, HEIGHT_OF_ALL,
           0.05f, 0.35f, 0.55f, 0.85f);
}

/* Steps of every kind */
static void
draw_page (void)
{
  const float x[4] = { 0.1f, 0.5f, 0.4f, 0.15f }, y[4] = { 0.1f, 0.15f, 0.5f, 0.45f };
  int i;

  cpgeras ();
  cpgscr (16, 0.8f, 0.9f, 1.f);
  cpgsci (16);
  cpgrect (0.f, 1.f, 0.f, 1.f);
  cpgsci (1);
  cpgbox ("BCNST", 0.f, 0, "BCNST", 0.f, 0);
  cpglab ("Wavelength (\\A)", "Fl\xc3\xbcssigkeit \xce\xb1\xce\xb2\xce\xb3", MARKS);
  draw_all_colours ();
  draw_small_image (0);
  draw_small_image (1);
  cpgsci (2);
  cpgsfs (3);
  cpgpoly (4, x, y);
  cpgsfs (4);
  cpgsci (3);
  cpgcirc (0.7f, 0.7f, 0.1f);
  cpgsfs (1);
  cpgcirc (0.75f, 0.75f, 0.1f);
  cpgsls (4);
  cpgslw (7);
  draw_line (0.f, 0.f, 1.f, 1.f);
  cpgsls (2);
  draw_line (1.f, 0.f, 0.f, 1.f);
  cpgsls (1);
  cpgslw (1);
  cpgsci (5);
  for (i = 0; i < 20; i++)
    cpgpt1 (0.05f * (float) i, 0.9f, 4 + i / 10);
  cpgsch (1.7f);
  cpgptxt (0.5f, 0.3f, 30.f, 0.5f, "x\\u2\\d + \\frtext\\fn \xe2\x89\xa4 \xf0\x9d\x9c\x8b");
}

#endif
