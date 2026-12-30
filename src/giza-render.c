/* giza - a scientific plotting library built on cairo
 *
 * Copyright (c) 2010      James Wetter and Daniel Price
 * Copyright (c) 2010-2012 Daniel Price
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
 * The Original code is the giza plotting library.
 *
 * Contributor(s):
 *      James Wetter <wetter.j@gmail.com>
 *      Daniel Price <daniel.price@monash.edu> (main contact)
 */

#include "giza-io-private.h"
#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-line-style-private.h"
#include "giza-transforms-private.h"
#include "giza-itf.h"
#include "giza-render-private.h"
#include "giza-colour-private.h"
#include <giza.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/**
 * Restrict drawing to the current world-coordinate window (PGPLOT window
 * clipping). Viewport clipping alone does not crop cairo image paints correctly.
 */
static void
_giza_clip_to_window (void)
{
  int clip;

  giza_get_clipping (&clip);
  if (!clip)
    return;

  _giza_clip_rectangle (Dev[id].Win.xmin, Dev[id].Win.ymin,
                        Dev[id].Win.xmax - Dev[id].Win.xmin,
                        Dev[id].Win.ymax - Dev[id].Win.ymin);
}

/* Memory for the color index of each pixel of an image. It is NULL if the current
 * device does not keep them. */
static uint16_t *
_giza_new_indices (int width, int height)
{
  return Dev[id].drawing
    ? malloc ((size_t) width * (size_t) height * sizeof (uint16_t)) : NULL;
}

/* Whether PGIMAG and PGGRAY draw elements up to (i2,j2), counted from 1, of an array. On
 * PGPLOT's pages they refuse a range that goes beyond it, with a warning. */
int
_giza_is_in_array (int sizex, int sizey, int i2, int j2)
{
  if (!_giza_check_device_ready ("giza_render"))
    return 0;
  if (Dev[id].page.units_per_inch <= 0. || (i2 <= sizex && j2 <= sizey))
    return 1;

  _giza_warning ("giza_render", "Index range outside array bounds, skipping render.");
  return 0;
}

/* Whether there are colour indices for images, with a warning if not, as in PGIMAG */
static int
_giza_has_image_colours (const char *source)
{
  int cimin, cimax;

  giza_get_colour_index_range (&cimin, &cimax);
  if (cimin > cimax)
    _giza_warning (source, "not enough colours available, skipping render.");
  return cimin <= cimax;
}

/* Makes the colour indices of the range for images a linear ramp from the colour 1 at the
 * lowest to the colour 0 at the highest, as in grgray.f. The range can have these two in
 * it. If it is a single index, that gets the colour 1. */
static void
_giza_set_pggray_ramp (void)
{
  double r0, g0, b0, r1, g1, b1, a0, a1;
  int cimin, cimax, i;

  giza_get_colour_index_range (&cimin, &cimax);
  giza_get_colour_representation (0, &r0, &g0, &b0);
  giza_get_colour_representation (1, &r1, &g1, &b1);
  for (i = cimin; i <= cimax; i++)
    {
      a0 = cimax > cimin ? (double) (i - cimin) / (double) (cimax - cimin) : 0.;
      a1 = 1. - a0;
      giza_set_colour_representation (i, a0 * r0 + a1 * r1, a0 * g0 + a1 * g1,
                                      a0 * b0 + a1 * b1);
    }
}

/**
 * Drawing: giza_render
 *
 * Synopsis: Renders data to the device. If the ranges go beyond the data, what there is of
 *           them is drawn.
 *
 * Input:
 *  -sizex         :- The dimensions of data in the x-direction
 *  -sizey         :- The dimensions of data in the y-direction
 *  -data          :- The data to be rendered
 *  -i1            :- The inclusive range of data to render in the x dimension.
 *  -i2            :- The inclusive range of data to render in the x dimension.
 *  -j1            :- The inclusive range of data to render in the y direction
 *  -j2            :- The inclusive range of data to render in the y direction
 *  -valMin        :- The value in data that gets assign the colour corresponding to zero
 *                    on the colour ramp (The ramp is set by giza_set_colour_table)
 *  -valMax        :- The value in data that gets assigned the colour corresponding to one
 *                    on the colour ramp. Nothing is drawn if it is equal to valMin.
 *                    Only with PGPLOT's page it can be less than valMin, which reverses
 *                    the image; otherwise the lesser of the two gets the colour of zero.
 *  -extend        :- Option for how to deal with image at edges
 *  -filter        :- Option for how to interpolate between pixels (since v1.5)
 *  -affine        :- The affine transformation matrix that will be applied to the data.
 *
 * Allowed extend settings:
 *  -0 or GIZA_EXTEND_NONE    :- no padding
 *  -1 or GIZA_EXTEND_REPEAT  :- periodic tiling
 *  -2 or GIZA_EXTEND_REFLECT :- reflective boundary
 *  -3 or GIZA_EXTEND_PAD     :- pad by extending last few pixels
 *
 * Allowed filter settings (from cairo_filter_t):
 *  -0 or GIZA_FILTER_DEFAULT  :- default, usually bilinear interpolation
 *  -1 or GIZA_FILTER_FAST     :- a high performance filter with quality similar to GIZA_FILTER_NEAREST
 *  -2 or GIZA_FILTER_GOOD     :- a reasonable-performance filter, with quality similar to GIZA_FILTER_BILINEAR
 *  -3 or GIZA_FILTER_BEST     :- highest quality available, performance may not be suited for interactive use
 *  -4 or GIZA_FILTER_NEAREST  :- Nearest-neighbour filtering
 *  -5 or GIZA_FILTER_BILINEAR :- Linear interpolation in two dimensions
 *
 * See Also: giza_set_colour_table
 */
void
giza_render (int sizex, int sizey, const double* data, int i1, int i2,
             int j1, int j2, double valMin, double valMax, int extend, int filter, const double *affine)
{
   _giza_render (sizex, sizey, data,i1,i2,j1,j2,valMin,valMax,affine,0,0,extend,filter,data);
}

/**
 * Drawing: giza_render_transparent
 *
 * Synopsis: Same as giza_render, but what gets the colour of zero on the colour ramp is
 *           transparent. This is the data at valMin and below it. If valMin is more than
 *           valMax, it is the data at valMin and above it with PGPLOT's page, and
 *           otherwise the data at valMax and below it.
 *
 */
void
giza_render_transparent (int sizex, int sizey, const double* data, int i1, int i2,
           int j1, int j2, double valMin, double valMax, int extend, int filter, const double *affine)
{
   _giza_render (sizex, sizey, data,i1,i2,j1,j2,valMin,valMax,affine,1,0,extend,filter,data);
}

/**
 * Drawing: giza_render_alpha
 *
 * Synopsis: Same as giza_render, but uses additional array specifying transparency of each pixel
 *
 */
void
giza_render_alpha (int sizex, int sizey, const double* data, const double* alpha, int i1, int i2,
                   int j1, int j2, double valMin, double valMax, int extend, int filter, const double *affine)
{
   _giza_render (sizex, sizey, data,i1,i2,j1,j2,valMin,valMax,affine,2,0,extend,filter,alpha);
}

/**
 *  _giza_render is the internal routine with the most general (and changeable) interface
 *  to which giza_render, giza_render_transparent, etc. are the static API interfaces
 *
 *  If is_gray is not 0, the image is drawn as PGGRAY does with PGPLOT's page, with the
 *  foreground level as valMin and the background level as valMax
 */
void
_giza_render (int sizex, int sizey, const double* data, int i1, int i2,
                   int j1, int j2, double valMin, double valMax, const double *affine,
              int transparent, int is_gray, int extend, int filter, const double* datalpha)
{
  if (!_giza_check_device_ready ("giza_render"))
    return;

  if (sizex < 1 || sizey < 1)
    {
      _giza_warning ("giza_render", "Invalid array size, skipping render.");
      return;
    }
  if (i1 < 0 || i2 < i1 || j1 < 0 || j2 < j1)
    {
      _giza_warning ("giza_render", "Invalid index range, skipping render.");
      return;
    }
  /* as in PGIMAG and PGGRAY, since no value has a place on the colour ramp */
  if (valMin == valMax)
    {
      _giza_warning ("giza_render",
                  "foreground level = background level, skipping render.");
      return;
    }
  if (!_giza_has_image_colours ("giza_render"))
    return;
  /* Clamp indices to array bounds to avoid OOB reads */
  if (i2 >= sizex) i2 = sizex - 1;
  if (j2 >= sizey) j2 = sizey - 1;
  if (i1 >= sizex || j1 >= sizey)
    {
      _giza_warning ("giza_render", "Index range outside array bounds, skipping render.");
      return;
    }

  unsigned char *pixdata;
  uint16_t *indices;
  cairo_format_t format = CAIRO_FORMAT_ARGB32;
  cairo_surface_t *pixmap;
  cairo_matrix_t mat;
  int stride, pixnum, width = i2 - i1 + 1, height = j2 - j1 + 1;
  int cimin, cimax;

  cairo_extend_t cairoextendtype;
  _giza_get_extend(extend,&cairoextendtype);

  cairo_filter_t cairofiltertype;
  _giza_get_filter(filter,&cairofiltertype);

  /* apply the transformation */
  int oldCi;
  giza_get_colour_index (&oldCi);
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);

  giza_box_t clip;
  _giza_save_context (&clip);
  _giza_clip_to_window ();

  cairo_matrix_init (&mat, affine[0], affine[1], affine[2], affine[3],
                   affine[4], affine[5]);
  cairo_transform (Dev[id].context, &mat);

  /* allocate data for the pixmap */
#if CAIRO_VERSION >= CAIRO_VERSION_ENCODE(1, 6, 0)
  stride = cairo_format_stride_for_width (format, width);
#else
  stride = 4*width;
#endif
  pixdata = malloc ((size_t) stride * (size_t) height);
  if (!pixdata)
    {
      _giza_warning ("giza_render", "Allocation failed, skipping render.");
      _giza_restore_context (&clip);
      _giza_set_trans (oldTrans);
      giza_set_colour_index (oldCi);
      return;
    }

  if (is_gray)
    _giza_set_pggray_ramp ();

  /* colour each pixel in the pixmap */
  int i, j;
  giza_itf_idx_type itf_idx = _giza_get_itf_idx ();

  giza_get_colour_index_range(&cimin, &cimax);
  pixnum = 0;
  indices = _giza_new_indices (width, height);
  /* transparent if-statement is outside loop as optimisation */
  if (transparent==2) {
    if (!datalpha)
      {
        /* Fallback to opaque if alpha array not provided */
        transparent = 0;
      }
  }
  if (transparent==2) {
    /* render each pixel, using transparent routine */
    for (j = j1; j <= j2; j++)
      {
        for (i = i1; i <= i2; i++)
         {
           _giza_colour_pixel_index_alpha (pixdata, indices, pixnum, itf_idx(data[j*sizex + i], valMin, valMax, cimin, cimax), datalpha[j*sizex + i]);
           pixnum = pixnum + 1;
         }
      }
  } else if (transparent==1) {
    /* render each pixel, using transparent routine */
    int idx;
    for (j = j1; j <= j2; j++)
      {
        for (i = i1; i <= i2; i++)
         {
      idx = itf_idx(data[j*sizex + i], valMin, valMax, cimin, cimax);
           _giza_colour_pixel_index_alpha (pixdata, indices, pixnum, idx, idx==cimin ? 0. : 1.);
           pixnum = pixnum + 1;
         }
      }
  } else {
    /* render each pixel, usual routine */
    for (j = j1; j <= j2; j++)
      {
        for (i = i1; i <= i2; i++)
         {
           _giza_colour_pixel_index_alpha (pixdata, indices, pixnum, itf_idx(data[j*sizex + i], valMin, valMax, cimin,cimax), 1.);
           pixnum = pixnum + 1;
         }
      }
  }

  /* create the cairo surface from the pixmap */
  pixmap = cairo_image_surface_create_for_data (pixdata, format,
                                          width, height, stride);

  /* paint the pixmap to the primary surface */
  _giza_ink_image (pixmap, indices, cairoextendtype, cairofiltertype, transparent);

  /* clean up and restore settings */
  _giza_restore_context (&clip);
  _giza_set_trans (oldTrans);
  giza_set_colour_index (oldCi);
  cairo_surface_destroy (pixmap);
  free (pixdata);

  giza_flush_device ();
}

/**
 * Drawing: giza_render_float
 *
 * Synopsis: Same functionality as giza_render but takes floats.
 *
 * See Also: giza_render
 */
void
giza_render_float (int sizex, int sizey, const float* data, int i1,
                int i2, int j1, int j2, float valMin, float valMax,
                int extend, int filter, const float *affine)
{
  _giza_render_float (sizex,sizey,data,i1,i2,j1,j2,valMin,valMax,affine,0,0,extend,filter,data);
}

/**
 * Drawing: giza_render_transparent_float
 *
 * Synopsis: Same functionality as giza_render_transparent but takes floats.
 *
 * See Also: giza_render_transparent
 */
void
giza_render_transparent_float (int sizex, int sizey, const float* data, int i1,
                int i2, int j1, int j2, float valMin, float valMax,
                int extend, int filter, const float *affine)
{
  _giza_render_float (sizex,sizey,data,i1,i2,j1,j2,valMin,valMax,affine,1,0,extend,filter,data);
}

/**
 * Drawing: giza_render_alpha_float
 *
 * Synopsis: Same as giza_render_alpha but takes floats
 *
 * See Also: giza_render_alpha
 */
void
giza_render_alpha_float (int sizex, int sizey, const float* data, const float* alpha, int i1, int i2,
           int j1, int j2, float valMin, float valMax, int extend, int filter, const float *affine)
{
   _giza_render_float (sizex, sizey, data,i1,i2,j1,j2,valMin,valMax,affine,2,0,extend,filter,alpha);
}
/**
 *  _giza_render_float is the internal routine with the most general (and changeable) interface
 *  c.f. _giza_render
 */
void
_giza_render_float (int sizex, int sizey, const float* data, int i1,
                  int i2, int j1, int j2, float valMin, float valMax,
                  const float *affine, int transparent, int is_gray, int extend, int filter,
                  const float* datalpha)
{
  if (!_giza_check_device_ready ("giza_render_float"))
    return;

  if (sizex < 1 || sizey < 1)
    {
      _giza_warning ("giza_render_float",
                  "Invalid array size, skipping render.");
      return;
    }
  if (i1 < 0 || i2 < i1 || j1 < 0 || j2 < j1)
    {
      _giza_warning ("giza_render_float",
                  "Invalid index range, skipping render.");
      return;
    }
  if (valMin == valMax)
    {
      _giza_warning ("giza_render_float",
                  "foreground level = background level, skipping render.");
      return;
    }
  if (!_giza_has_image_colours ("giza_render_float"))
    return;
  /* Clamp indices to array bounds to avoid OOB reads */
  if (i2 >= sizex) i2 = sizex - 1;
  if (j2 >= sizey) j2 = sizey - 1;
  if (i1 >= sizex || j1 >= sizey)
    {
      _giza_warning ("giza_render_float", "Index range outside array bounds, skipping render.");
      return;
    }

  unsigned char *pixdata;
  uint16_t *indices;
  cairo_format_t format = CAIRO_FORMAT_ARGB32;
  cairo_surface_t *pixmap;
  cairo_matrix_t mat;
  int stride, pixnum, width = i2 - i1 + 1, height = j2 - j1 + 1;
  int cimin, cimax;

  cairo_extend_t cairoextendtype;
  _giza_get_extend(extend,&cairoextendtype);

  cairo_filter_t cairofiltertype;
  _giza_get_filter(filter,&cairofiltertype);

  int oldCi;
  giza_get_colour_index (&oldCi);
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);

  giza_box_t clip;
  _giza_save_context (&clip);
  _giza_clip_to_window ();

  cairo_matrix_init (&mat, (double) affine[0], (double) affine[1],
                   (double) affine[2], (double) affine[3],
                   (double) affine[4], (double) affine[5]);
  cairo_transform (Dev[id].context, &mat);

#if CAIRO_VERSION >= CAIRO_VERSION_ENCODE(1, 6, 0)
  stride = cairo_format_stride_for_width (format, width);
#else
  stride = 4*width;
#endif
  pixdata = malloc (stride * height);
  if (!pixdata)
    {
      _giza_warning ("giza_render_float", "Allocation failed, skipping render.");
      _giza_restore_context (&clip);
      _giza_set_trans (oldTrans);
      giza_set_colour_index (oldCi);
      return;
    }

  if (is_gray)
    _giza_set_pggray_ramp ();

  int i, j;
  giza_itf_idx_type_f itf_idx = _giza_get_itf_idx_f ();

  giza_get_colour_index_range(&cimin, &cimax);
  pixnum = 0;
  indices = _giza_new_indices (width, height);
  /* transparent if-statement is outside loop as optimisation */
  if (transparent==2) {
    if (!datalpha)
      {
        transparent = 0;
      }
  }
  if (transparent==2) {
    /* render each pixel, using transparent routine */
    for (j = j1; j <= j2; j++)
      {
        for (i = i1; i <= i2; i++)
         {
           _giza_colour_pixel_index_alpha (pixdata, indices, pixnum, itf_idx(data[j*sizex + i], valMin, valMax, cimin, cimax), datalpha[j*sizex + i]);
           pixnum = pixnum + 1;
         }
      }
  } else if (transparent==1) {
    /* render each pixel, using transparent routine */
      int idx;
    for (j = j1; j <= j2; j++)
      {
        for (i = i1; i <= i2; i++)
         {
              idx = itf_idx(data[j*sizex + i], valMin, valMax, cimin, cimax);
              _giza_colour_pixel_index_alpha (pixdata, indices, pixnum, idx, idx==cimin ? 0. : 1.);
              pixnum = pixnum + 1;
         }
      }
  } else {
    /* render each pixel, usual routine */
    for (j = j1; j <= j2; j++)
      {
        for (i = i1; i <= i2; i++)
         {
              _giza_colour_pixel_index_alpha (pixdata, indices, pixnum, itf_idx(data[j*sizex + i], valMin, valMax, cimin, cimax), 1);
              pixnum = pixnum + 1;
         }
      }
  }

  pixmap = cairo_image_surface_create_for_data (pixdata, format,
                                          width, height, stride);

  _giza_ink_image (pixmap, indices, cairoextendtype, cairofiltertype, transparent);

  _giza_restore_context (&clip);
  _giza_set_trans (oldTrans);
  giza_set_colour_index (oldCi);
  cairo_surface_destroy (pixmap);
  free (pixdata);
  giza_flush_device ();
}

/**
 * Drawing: giza_render_gray
 *
 * Synopsis: Same functionality as giza_render but renders in grayscale
 *
 * See Also: giza_render
 */
void
giza_render_gray (int sizex, int sizey, const double* data, int i1,
                int i2, int j1, int j2, double valMin, double valMax,
                int extend, int filter, const double *affine)
{
  giza_save_colour_table();
  giza_set_colour_table_gray ();
  giza_render (sizex, sizey, data, i1, i2, j1, j2, valMin, valMax, extend, filter, affine);
  giza_restore_colour_table();
}

/**
 * Drawing: giza_render_gray_float
 *
 * Synopsis: Same functionality as giza_render_gray but renders in grayscale
 *
 * See Also: giza_render_gray, giza_render
 */
void
giza_render_gray_float (int sizex, int sizey, const float* data, int i1,
                int i2, int j1, int j2, float valMin, float valMax,
                int extend, int filter, const float *affine)
{
  giza_save_colour_table();
  giza_set_colour_table_gray();
  giza_render_float (sizex, sizey, data, i1, i2, j1, j2, valMin, valMax, extend, filter, affine);
  giza_restore_colour_table();
}

/**
 * Drawing: giza_render_gray_shade
 *
 * Synopsis: Greyscale image with explicit foreground and background data levels.
 *           BG maps to the dark end of the ramp, FG to the light end.
 *           When FG < BG the grey ramp is reversed automatically.
 *
 *           With PGPLOT's page this is PGGRAY: FG gets the colour of index 1 and BG
 *           that of index 0, and the indices that giza_set_colour_index_range has set
 *           become a ramp between the two.
 *
 * See Also: giza_render_gray, giza_render_gray_shade_float
 */
void
giza_render_gray_shade (int sizex, int sizey, const double* data, int i1,
                int i2, int j1, int j2, double fg, double bg,
                int extend, int filter, const double *affine)
{
  if (Dev[id].page.units_per_inch > 0.)
    {
      _giza_render (sizex, sizey, data, i1, i2, j1, j2, fg, bg, affine, 0, 1, extend, filter, data);
      /* PGGRAY keeps the settings and restores them, among them the line style */
      if (fg != bg)
        _giza_restart_dashes ();
      return;
    }

  giza_save_colour_table();
  if (fg >= bg)
    {
      giza_set_colour_table_gray ();
      giza_render (sizex, sizey, data, i1, i2, j1, j2, bg, fg, extend, filter, affine);
    }
  else
    {
      /* fg < bg requests a negative image (PGGRAY interpolates the shade
       * from bg to fg, so swapped levels invert). The value normalisation
       * in giza-itf.c is symmetric under min/max exchange, so the
       * inversion cannot come from swapping valMin/valMax - use a
       * white->black ramp with the levels in ascending order instead */
      double cp[2], ramp[2];
      cp[0] = 0.; ramp[0] = 1.;
      cp[1] = 1.; ramp[1] = 0.;
      giza_set_colour_table (cp, ramp, ramp, ramp, 2, 1., 0.5);
      giza_render (sizex, sizey, data, i1, i2, j1, j2, fg, bg, extend, filter, affine);
    }
  giza_restore_colour_table();
}

/**
 * Drawing: giza_render_gray_shade_float
 *
 * Synopsis: Same as giza_render_gray_shade but with float data
 *
 * See Also: giza_render_gray_shade
 */
void
giza_render_gray_shade_float (int sizex, int sizey, const float* data, int i1,
                int i2, int j1, int j2, float fg, float bg,
                int extend, int filter, const float *affine)
{
  if (Dev[id].page.units_per_inch > 0.)
    {
      _giza_render_float (sizex, sizey, data, i1, i2, j1, j2, fg, bg, affine, 0, 1, extend, filter,
                          data);
      /* see giza_render_gray_shade */
      if (fg != bg)
        _giza_restart_dashes ();
      return;
    }

  giza_save_colour_table();
  if (fg >= bg)
    {
      giza_set_colour_table_gray();
      giza_render_float (sizex, sizey, data, i1, i2, j1, j2, bg, fg, extend, filter, affine);
    }
  else
    {
      /* negative image: see giza_render_gray_shade */
      double cp[2], ramp[2];
      cp[0] = 0.; ramp[0] = 1.;
      cp[1] = 1.; ramp[1] = 0.;
      giza_set_colour_table (cp, ramp, ramp, ramp, 2, 1., 0.5);
      giza_render_float (sizex, sizey, data, i1, i2, j1, j2, fg, bg, extend, filter, affine);
    }
  giza_restore_colour_table();
}

/**
 * Makes a given pixel clear if its colour index is the background's and that is
 * clear, and returns whether it did
 */
static int
_giza_clear_pixel (unsigned char *array, int pixNum, int ci)
{
  if (ci != GIZA_BACKGROUND_COLOUR || !_giza_background_is_clear ())
    return 0;

  memset (array + pixNum * 4, 0, 4);
  return 1;
}

/**
 * Sets the rgb for a given pixel, given the colour index
 *
 * Input:
 *  -array  :- the array in which to store the colour.
 *  -indices :- that in which to store the colour index, or NULL
 *  -pixnum :- the pixel to be coloured.
 *  -ci     :- the colour index with which to colour the pixel. If there is no such
 *             index it is coloured with 1.
 */
static void
_giza_colour_pixel_index (unsigned char *array, uint16_t *indices, int pixNum, int ci)
{
  double r, g, b,alpha,half;
  /* as in grpxpx.f */
  if (ci < GIZA_COLOUR_INDEX_MIN || ci > GIZA_COLOUR_INDEX_LAST) ci = 1;
  if (indices) indices[pixNum] = (uint16_t) ci;
  if (_giza_clear_pixel (array, pixNum, ci)) return;
  giza_get_colour_representation_alpha(ci, &r, &g, &b, &alpha);
  /* set the alpha */
  array[pixNum * 4 + 3] = (unsigned char) (alpha * 255.);
  /* set the red, green, and blue. A spare index has exactly the colour that it was set to,
   * like a line, so these are rounded for it. For the others they are cut off, as they are
   * for images by value. */
  half = ci > GIZA_COLOUR_INDEX_MAX ? 0.5 : 0.;
  array[pixNum * 4 + 2] = (unsigned char) (r * 255. + half);
  array[pixNum * 4 + 1] = (unsigned char) (g * 255. + half);
  array[pixNum * 4 + 0] = (unsigned char) (b * 255. + half);
}

/**
 * Sets the rgb for a given pixel, given the colour index, but allow
 * override of alpha
 *
 * Input:
 *  -array  :- the array in which to store the colour.
 *  -indices :- that in which to store the colour index, or NULL
 *  -pixnum :- the pixel to be coloured.
 *  -ci     :- the colour index with which to colour the pixel.
 *  -alpha  :- the alpha to use, override what's in the colour table
 */
static void
_giza_colour_pixel_index_alpha (unsigned char *array, uint16_t *indices, int pixNum, int ci,
                                double alpha)
{
  double r, g, b,dummy;
  if (indices) indices[pixNum] = (uint16_t) ci;
  if (_giza_clear_pixel (array, pixNum, ci)) return;
  giza_get_colour_representation_alpha(ci, &r, &g, &b, &dummy);
  /* set the alpha */
  array[pixNum * 4 + 3] = (unsigned char) (alpha * 255.);
  /* set the red, green, and blue */
  array[pixNum * 4 + 2] = (unsigned char) (r * 255.);
  array[pixNum * 4 + 1] = (unsigned char) (g * 255.);
  array[pixNum * 4 + 0] = (unsigned char) (b * 255.);
}

/**
 * Drawing: giza_draw_pixels
 *
 * Synopsis: Renders an array of pixels according to a colour index defined for each pixel
 *
 * Input:
 *  -sizex         :- The dimensions of data in the x-direction
 *  -sizey         :- The dimensions of data in the y-direction
 *  -idata          :- The data to be rendered (colour index on each pixel)
 *  -i1            :- The inclusive range of data to render in the x dimension.
 *  -i2            :- The inclusive range of data to render in the x dimension.
 *  -j1            :- The inclusive range of data to render in the y direction
 *  -j2            :- The inclusive range of data to render in the y direction
 *  -xmin        :- world coordinate corresponding to left of pixel array
 *  -xmax        :- world coordinate corresponding to right of pixel array
 *  -ymin        :- world coordinate corresponding to bottom of pixel array
 *  -ymax        :- world coordinate corresponding to top of pixel array
 *  -extend      :- Option for how to deal with image at edges (see giza_render)
 *  -filter      :- Option for how to interpolate between pixels (see giza_render, since v1.5)
 *
 * See Also: giza_render, giza_draw_pixels_float
 */
void
giza_draw_pixels (int sizex, int sizey, const int* idata, int i1, int i2,
           int j1, int j2, double xmin, double xmax, double ymin, double ymax, int extend, int filter)
{
  if (!_giza_check_device_ready ("giza_render_pixels"))
    return;

  if (sizex < 1 || sizey < 1)
    {
      _giza_warning ("giza_render_pixels", "Invalid array size, skipping render.");
    }
  if (i1 < 0 || i2 < i1 || j1 < 0 || j2 < j1)
    {
      _giza_warning ("giza_render_pixels", "Invalid index range, skipping render.");
      return;
    }
  /* Clamp indices to array bounds to avoid OOB reads */
  if (i2 >= sizex) i2 = sizex - 1;
  if (j2 >= sizey) j2 = sizey - 1;
  if (i1 >= sizex || j1 >= sizey)
    {
      _giza_warning ("giza_render_pixels", "Index range outside array bounds, skipping render.");
      return;
    }

  unsigned char *pixdata;
  uint16_t *indices;
  cairo_format_t format = CAIRO_FORMAT_ARGB32;
  cairo_surface_t *pixmap;
  cairo_matrix_t mat;
  int stride, pixnum, width = i2 - i1 + 1, height = j2 - j1 + 1;

  cairo_extend_t cairoextendtype;
  _giza_get_extend(extend,&cairoextendtype);

  cairo_filter_t cairofiltertype;
  _giza_get_filter(filter,&cairofiltertype);

  /* apply the transformation */
  int oldCi;
  giza_get_colour_index (&oldCi);
  int oldTrans = _giza_get_trans ();
  _giza_set_trans (GIZA_TRANS_WORLD);

  cairo_save (Dev[id].context);

  double dxpix = (xmax - xmin)/((double) width);
  double dypix = (ymax - ymin)/((double) height);
  cairo_matrix_init (&mat, dxpix, 0.,0., dypix,
                   xmin, ymin);
  cairo_transform (Dev[id].context, &mat);

  /* allocate data for the pixmap */
#if CAIRO_VERSION >= CAIRO_VERSION_ENCODE(1, 6, 0)
  stride = cairo_format_stride_for_width (format, width);
#else
  stride = 4*width;
#endif
  pixdata = malloc (stride * height);
  if (!pixdata)
    {
      _giza_warning ("giza_draw_pixels", "Allocation failed, skipping render.");
      cairo_restore (Dev[id].context);
      return;
    }
  /* colour each pixel in the pixmap */
  int i, j;
  pixnum = 0;
  indices = _giza_new_indices (width, height);
  for (j = j1; j <= j2; j++)
    {
      for (i = i1; i <= i2; i++)
       {
         int ci = idata[j*sizex+i];
         _giza_colour_pixel_index (pixdata, indices, pixnum, ci);
         pixnum = pixnum + 1;
       }
    }

  /* create the cairo surface from the pixmap */
  pixmap = cairo_image_surface_create_for_data (pixdata, format,
                                          width, height, stride);

  /* paint the pixmap to the primary surface */
  _giza_ink_image (pixmap, indices, cairoextendtype, cairofiltertype, 0);

  /* clean up and restore settings */
  cairo_restore (Dev[id].context);
  _giza_set_trans (oldTrans);
  giza_set_colour_index (oldCi);
  cairo_surface_destroy (pixmap);
  free (pixdata);

  giza_flush_device ();
}

/**
 * Drawing: giza_draw_pixels_float
 *
 * Synopsis: Same as giza_draw_pixels, but takes floats
 *
 * See Also: giza_draw_pixels
 */
void
giza_draw_pixels_float (int sizex, int sizey, const int* idata, int i1, int i2,
           int j1, int j2, float xmin, float xmax, float ymin, float ymax, int extend, int filter)
{
  if (!_giza_check_device_ready ("giza_render_pixels_float"))
    return;

  giza_draw_pixels (sizex, sizey, idata, i1, i2,
           j1, j2, (double) xmin, (double) xmax, (double) ymin, (double) ymax, extend, filter);

}

/**
 * PGPIXL. As in grpixl.f the first element is on the left at the bottom of the image, whatever
 * the order of its corners is and also if an axis is reversed. The ranges count from 1.
 */
void
_giza_draw_pgplot_pixels (const int *ia, int idim, int jdim, int i1, int i2, int j1, int j2,
                          float x1, float x2, float y1, float y2)
{
  int xswap, yswap;

  if (!_giza_check_device_ready ("PGPIXL"))
    return;
  if (i1 < 1 || i2 > idim || i1 > i2 || j1 < 1 || j2 > jdim || j1 > j2)
    {
      _giza_warning ("PGPIXL", "Invalid index range, no image is drawn");
      return;
    }

  xswap = (x1 < x2) != (Dev[id].Win.xmin < Dev[id].Win.xmax);
  yswap = (y1 < y2) != (Dev[id].Win.ymin < Dev[id].Win.ymax);
  giza_draw_pixels_float (idim, jdim, ia, i1 - 1, i2 - 1, j1 - 1, j2 - 1,
                          xswap ? x2 : x1, xswap ? x1 : x2, yswap ? y2 : y1, yswap ? y1 : y2,
                          GIZA_EXTEND_NONE, GIZA_FILTER_NEAREST);
}

/**
 * Internal routine to translate giza's integer value of extend to cairo's cairo_extend_t
 */
void
_giza_get_extend (int extend, cairo_extend_t *cairoextend)
{

  switch (extend)
    {
    case GIZA_EXTEND_PAD:
       *cairoextend = CAIRO_EXTEND_PAD;
       break;
    case GIZA_EXTEND_REFLECT:
       *cairoextend = CAIRO_EXTEND_REFLECT;
       break;
    case GIZA_EXTEND_REPEAT:
       *cairoextend = CAIRO_EXTEND_REPEAT;
       break;
    default:
       *cairoextend = CAIRO_EXTEND_NONE;
       break;
    }
  return;
}

/**
 * Internal routine to translate giza's integer value of filter to cairo's cairo_filter_t
 */
void
_giza_get_filter (int filter, cairo_filter_t *cairofilter)
{

  switch (filter)
    {
    case GIZA_FILTER_FAST:
       *cairofilter = CAIRO_FILTER_FAST;
       break;
    case GIZA_FILTER_GOOD:
       *cairofilter = CAIRO_FILTER_GOOD;
       break;
    case GIZA_FILTER_BEST:
       *cairofilter = CAIRO_FILTER_BEST;
       break;
    case GIZA_FILTER_NEAREST:
       *cairofilter = CAIRO_FILTER_NEAREST;
       break;
    case GIZA_FILTER_BILINEAR:
       *cairofilter = CAIRO_FILTER_BILINEAR;
       break;
    case GIZA_FILTER_GAUSSIAN:
       *cairofilter = CAIRO_FILTER_GAUSSIAN;
       break;
    default:
       *cairofilter = CAIRO_FILTER_BEST;
       break;
    }
  return;
}
