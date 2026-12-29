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

#include "giza-colour-private.h"
#include "giza-private.h"
#include "giza-driver-screen-private.h"
#include "giza-drivers-private.h"
#include "giza-io-private.h"
#include <giza.h>
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The number of characters of a name that PGSCRN compares */
#define PGPLOT_NAME_LENGTH 20

/* The colors that psdriv.f starts with: RINIT, GINIT and BINIT, and for a
 * monochrome device SHADE */
static void
_giza_set_print_palette (void)
{
  static const double colours[16][3] = {
    {1.00, 1.00, 1.00}, {0.00, 0.00, 0.00}, {1.00, 0.00, 0.00}, {0.00, 1.00, 0.00},
    {0.00, 0.00, 1.00}, {0.00, 1.00, 1.00}, {1.00, 0.00, 1.00}, {1.00, 1.00, 0.00},
    {1.00, 0.50, 0.00}, {0.50, 1.00, 0.00}, {0.00, 1.00, 0.50}, {0.00, 0.50, 1.00},
    {0.50, 0.00, 1.00}, {1.00, 0.00, 0.50}, {0.33, 0.33, 0.33}, {0.67, 0.67, 0.67}
  };
  int ci;

  for (ci = 0; ci < 16; ci++)
    {
      if (Dev[id].page.gray && ci >= 2 && ci <= 13)
        giza_set_colour_representation (ci, 0., 0., 0.);
      else
        giza_set_colour_representation (ci, colours[ci][0], colours[ci][1],
                                        colours[ci][2]);
    }
}

/**
 * Settings: giza_set_colour_palette
 *
 * Synopsis: Choose between various preset colour "palettes" for the first 16
 *           colour indices commonly used for point and line drawing.
 *           This is equivalent to using giza_set_colour_representation
 *           for each index in turn.
 *
 * Note:
 *   giza_render is not affected by this setting
 *
 * Input:
 *  -palette  :- choice of colour palette
 *
 * Available palette options:
 *  -0 or GIZA_COLOUR_PALETTE_DEFAULT :- default giza palette
 *  -1 or GIZA_COLOUR_PALETTE_PGPLOT  :- default PGPLOT palette. On a print
 *     device with GIZA_PAGE_STYLE_PGPLOT it is that of PGPLOT's PostScript
 *     driver, in which most colours of /PS and /VPS are black
 *  -2 to 4 :- various experimental line palettes
 *  -5 :- colourblind safe palette from https://jfly.uni-koeln.de/color/
 *  -6 :- optimum palette from http://web.media.mit.edu/~wad/color/palette.html
 *  -7 :- graph-a-licious
 * See Also: giza_set_colour_index, giza_set_colour_table
 *
 */
void
giza_set_colour_palette (int palette)
{
  int nlinecolours;
  /* PGPLOT's page on paper, and not as an image of a screen */
  const int print = Dev[id].page.units_per_inch > 0. && !Dev[id].page.raster;

  char *text = getenv ("GIZA_PALETTE");
  if(text)
    {
      int mypalette;
      if ( sscanf(text, "%i", &mypalette) == 1 )
         {
            palette = mypalette;
         }
    }

  /* set foreground/background colours independently */
  giza_set_colour_representation (0,1.0,1.0,1.0);  /* white */
  giza_set_colour_representation (1,0.0,0.0,0.0);  /* black */

  switch(palette)
  {
    case GIZA_COLOUR_PALETTE_PGPLOT:
       if (print)
         {
           _giza_set_print_palette ();
           nlinecolours = 16;
           break;
         }
    /* Classic PGPLOT: index 0 = background (black), 1 = foreground (white) */
       giza_set_colour_representation (0,0.0,0.0,0.0);
       giza_set_colour_representation (1,1.0,1.0,1.0);
    /* Installs the standard PGPLOT colour table */
       giza_set_colour_representation (2,1.0,0.0,0.0);
       giza_set_colour_representation (3,0.0,1.0,0.0);
       giza_set_colour_representation (4,0.0,0.0,1.0);
       giza_set_colour_representation (5,0.0,1.0,1.0);
       giza_set_colour_representation (6,1.0,0.0,1.0);
       giza_set_colour_representation (7,1.0,1.0,0.0);
       giza_set_colour_representation (8,1.0,0.5,0.0);
       giza_set_colour_representation (9,0.5,1.0,0.0);
       giza_set_colour_representation (10,0.0,1.0,0.5);
       giza_set_colour_representation (11,0.0,0.5,1.0);
       giza_set_colour_representation (12,0.5,0.0,1.0);
       giza_set_colour_representation (13,1.0,0.0,0.5);
       giza_set_colour_representation (14,0.333,0.333,0.333);
       giza_set_colour_representation (15,0.667,0.667,0.667);
       nlinecolours = 16;
       break;
    case 2: /* Terry, with modifications */
       giza_set_colour_representation (2, 1., 0., 0.);   /* red */
       giza_set_colour_representation (3, 0., 0.25, 1.); /* blue */
       giza_set_colour_representation (4, 0.5, 0., 0.5); /* purple */
       giza_set_colour_representation (5, 0.02,0.93,0.93);  /* cyan */
       giza_set_colour_representation (6, 0., 0.5, 0.);  /* green */
       giza_set_colour_representation (7, 0.5625, 0.554688, 0.011719); /* mustard */
       giza_set_colour_representation (8, 0.3,0.2,0.15);  /* brown */
       giza_set_colour_representation (9,1.0,0.5,0.0); /* orange */
       giza_set_colour_representation_rgb (10, 249, 223, 11); /* desert sun */
       nlinecolours = 11;
       break;
    case 3: /* adapted from palettes cheer up emo kid and grandma's pillow on colorlovers.com */
       giza_set_colour_representation_rgb (2, 85, 98, 112); /* mighty slate */
       giza_set_colour_representation_rgb (3, 78, 205, 196); /* pacifica */
       giza_set_colour_representation_rgb (4, 100, 122, 50);  /* dark apple chic */
       giza_set_colour_representation_rgb (5, 255, 107, 107); /* cheery pink */
       giza_set_colour_representation_rgb (6, 196, 77, 88); /* grandma's pillow */
       giza_set_colour_representation_rgb (7, 192, 157, 93); /* regretful */
       giza_set_colour_representation_rgb (8, 239, 169, 133); /* vintage peach */
       giza_set_colour_representation_rgb (9, 221, 133, 239); /* pinkish */
       nlinecolours = 10;
       break;
    case 4: /* adapted from aboriginal and outback from colourlovers.com */
       giza_set_colour_representation_rgb (2, 196, 14, 14); /* vegas */
       giza_set_colour_representation_rgb (3, 32, 133, 133); /* eucalyptus */
       giza_set_colour_representation_rgb (4, 207, 62, 156);  /* parrot */
       giza_set_colour_representation_rgb (5, 247, 74, 0); /* enjoyable orange */
       giza_set_colour_representation_rgb (6, 38, 51, 17); /* cataclysm */
       giza_set_colour_representation_rgb (7, 5, 79, 129); /* wintersky tango */
       giza_set_colour_representation_rgb (8, 249, 223, 11); /* desert sun */
       nlinecolours = 9;
       break;
    case 5: /* Colourblind-safe palette from https://jfly.uni-koeln.de/color/ */
       giza_set_colour_representation (2, 0.9, 0.6, 0.); /* orange */
       giza_set_colour_representation (3, 0.35, 0.7, 0.9); /* sky blue */
       giza_set_colour_representation (4, 0., 0.6, 0.5);  /* bluish green */
       giza_set_colour_representation (5, 0.95, 0.9, 0.25); /* yellow */
       giza_set_colour_representation (6, 0., 0.45, 0.7); /* blue */
       giza_set_colour_representation (7, 0.8, 0.4, 0.); /* vermilion */
       giza_set_colour_representation (8, 0.8, 0.6, 0.7); /* reddish purple */
       nlinecolours = 9;
       break;
    case 6: /* modified version of http://web.media.mit.edu/~wad/color/palette.html */
       giza_set_colour_representation_rgb(2, 193, 15, 15); /* red */
       giza_set_colour_representation_rgb(3, 42, 75, 215); /* blue */
       giza_set_colour_representation_rgb(4, 29, 105, 20); /* green */
       giza_set_colour_representation_rgb(5, 129, 74, 25); /* brown */
       giza_set_colour_representation_rgb(6, 129, 38, 192); /* purple */
       giza_set_colour_representation_rgb(7, 160, 160, 160); /* light grey */
       giza_set_colour_representation_rgb(8, 129, 197, 122); /* light green */
       giza_set_colour_representation_rgb(9, 157, 175, 255); /* light blue */
       giza_set_colour_representation_rgb(10, 41, 208, 208); /* cyan */
       giza_set_colour_representation_rgb(11, 255, 146, 51); /* orange */
       giza_set_colour_representation_rgb(12, 255, 238, 51); /* yellow */
       giza_set_colour_representation_rgb(13, 233, 222, 187); /* tan */
       giza_set_colour_representation_rgb(14, 255, 205, 243); /* pink */
       giza_set_colour_representation_rgb(15, 87, 87, 87); /* Dark grey */
       nlinecolours = 16;
       break;
    case 7: /* graph-a-licious from colourlovers.com */
       giza_set_colour_representation_rgb (2, 209, 4, 21); /* red red */
       giza_set_colour_representation_rgb (3, 113, 49, 159); /* poiple */
       giza_set_colour_representation_rgb (4, 12, 34, 100);  /* ink11 */
       giza_set_colour_representation_rgb (5, 113, 145, 38); /* flower power FGR */
       giza_set_colour_representation_rgb (6, 255, 207, 38); /* flower power yel */
       /* added by DJP */
       giza_set_colour_representation_rgb (7, 255, 146, 51); /* orange */
       giza_set_colour_representation_rgb (8, 139, 94, 45); /* brown */
       nlinecolours = 9;
       break;
    case 8: /* Matlab inspired colours */
       giza_set_colour_representation_rgb( 2,   0,  114, 189);
       giza_set_colour_representation_rgb( 3,  217,  83,  25);
       giza_set_colour_representation_rgb( 4,  237, 177,  32);
       giza_set_colour_representation_rgb( 5,  126,  47, 142);
       giza_set_colour_representation_rgb( 6,  119, 172,  48);
       giza_set_colour_representation_rgb( 7,   77, 190, 238);
       giza_set_colour_representation_rgb( 8,  162,  20,  47);
       giza_set_colour_representation_rgb( 9,   95, 158, 160);
       giza_set_colour_representation_rgb(10,  238, 203, 173);
       giza_set_colour_representation_rgb(11,  190, 179, 239);
       giza_set_colour_representation_rgb(12,   89, 179, 230);
       giza_set_colour_representation_rgb(13,    0, 153, 128);
       giza_set_colour_representation_rgb(14,  204, 102,   0);
       giza_set_colour_representation_rgb(15,  204, 153, 179);
       giza_set_colour_representation_rgb(16,  160, 160, 160);
       nlinecolours = 16;
       break;
    default:
       giza_set_colour_representation (0, 1., 1., 1.);       /* white */
       giza_set_colour_representation (1, 0., 0., 0.);       /* black */
       /* red */
       giza_set_colour_representation (2, .933, 0.173, 0.173);
       /* green */
       giza_set_colour_representation (3, 0.18, 0.545, 0.341);
       /* blue */
       giza_set_colour_representation (4, 0., 0., 1.);
       /* Dark slate gray */
       giza_set_colour_representation (5, 0.192, 0.31, 0.31);
       /* Dark violet */
       giza_set_colour_representation (6, 0.58, 0., 0.827);
       /* cyan */
       giza_set_colour_representation (7, 0.0, 0.825, 0.825);
       /* Indian red */
       /*giza_set_colour_representation (7, 0.804, 0.361, 0.361);  */
       /* Gold */
       /*giza_set_colour_representation (7, 1., 0.843, 0.); */
       giza_set_colour_representation (8, 1., 0.31, 0.);
       /* cadet blue */
       giza_set_colour_representation (9, 0.373, 0.62, 0.627);
       /* peach puff */
       giza_set_colour_representation (10, 0.933, 0.796, 0.678);
       giza_set_colour_representation (11, 0.0, 1.0, 0.5);
       giza_set_colour_representation (12, 0.0, 0.5, 1.0);
       giza_set_colour_representation (13, 0.5, 0.0, 0.0);
       giza_set_colour_representation (14, 1.0, 0.0, 0.5);
       giza_set_colour_representation (15, 0.333, 0.333, 0.333);
       giza_set_colour_representation (16, 0.667, 0.667, 0.667);
       nlinecolours = 16;
       break;
  }
  /*
   * allow the rest of the colour indices to be
   * set by giza_set_colour_table
   * (this range can be changed by
   *  calling giza_set_colour_index_range)
   */
  giza_set_colour_index_range(nlinecolours,GIZA_COLOUR_INDEX_MAX);

}

/* Whether two names are the same in their first length characters, as Fortran
 * compares them: without regard to blanks at the end, and here also to case */
static int
_giza_same_name (const char *a, const char *b, int length)
{
  for (; length > 0 && (*a || *b); length--)
    {
      const int p = *a ? tolower ((unsigned char) *a++) : ' ';
      const int q = *b ? tolower ((unsigned char) *b++) : ' ';

      if (p != q)
        return 0;
    }
  return 1;
}

/* Finds the color of a name in a file whose lines are "R G B name", with
 * components from 0 to 255. Returns whether the name was found. */
static int
_giza_find_colour_in_file (FILE *fp, const char *name, int length, float rgb[3])
{
  char line[256];

  while (fgets (line, sizeof (line), fp))
    {
      int r, g, b;
      char entry[128];

      if (line[0] == '!' || line[0] == '#')
        continue;
      if (sscanf (line, "%d %d %d %127[^\r\n]", &r, &g, &b, entry) == 4
          && _giza_same_name (entry, name, length))
        {
          rgb[0] = r / 255.0f;
          rgb[1] = g / 255.0f;
          rgb[2] = b / 255.0f;
          return 1;
        }
    }
  return 0;
}

/* The length of a text without blanks at its end */
static int
_giza_unpadded_length (const char *text)
{
  int length = (int) strlen (text);

  while (length > 0 && text[length - 1] == ' ')
    length--;
  return length;
}

/* Opens PGPLOT's file of color names, in the first of the places where
 * grgfil.f and pgscrn.f look for it. Returns NULL if there is none. */
static FILE *
_giza_open_pgplot_names (void)
{
  const char *file = _giza_environment ("PGPLOT_RGB");
  const char *directory = _giza_environment ("PGPLOT_DIR");
  const struct { const char *directory, *separator, *file; } places[] = {
    {"", "", file},
    {directory, "", "rgb.txt"},
    {directory, "/", "rgb.txt"},
    {"/usr/local/pgplot", "/", "rgb.txt"},
    {"", "", "rgb.txt"}
  };
  FILE *fp = NULL;
  size_t i;

  for (i = 0; !fp && i < sizeof (places) / sizeof (places[0]); i++)
    {
      char path[1024];
      int length;

      if (!places[i].directory || !places[i].file)
        continue;
      length = snprintf (path, sizeof (path), "%.*s%s%.*s",
                         _giza_unpadded_length (places[i].directory), places[i].directory,
                         places[i].separator,
                         _giza_unpadded_length (places[i].file), places[i].file);
      if (length > 0 && length < (int) sizeof (path))
        fp = fopen (path, "r");
    }
  return fp;
}

/**
 * Finds the color of a name, which is looked for in PGPLOT's own file first if
 * pgplot is set. The last argument, which can be NULL, gets set to whether there
 * is that file.
 *
 * Returns 0, or 1 if the name is not known.
 */
int
_giza_find_colour (const char *name, int pgplot, float rgb[3], int *has_names)
{
  static const struct { const char *name; float r, g, b; } colours[] = {
    {"black",        0.0f, 0.0f, 0.0f},
    {"white",        1.0f, 1.0f, 1.0f},
    {"red",          1.0f, 0.0f, 0.0f},
    {"green",        0.0f, 1.0f, 0.0f},
    {"blue",         0.0f, 0.0f, 1.0f},
    {"cyan",         0.0f, 1.0f, 1.0f},
    {"magenta",      1.0f, 0.0f, 1.0f},
    {"yellow",       1.0f, 1.0f, 0.0f},
    {"orange",       1.0f, 0.65f, 0.0f},
    {"darkgray",     0.33f, 0.33f, 0.33f},
    {"darkgrey",     0.33f, 0.33f, 0.33f},
    {"lightgray",    0.75f, 0.75f, 0.75f},
    {"lightgrey",    0.75f, 0.75f, 0.75f},
    {"gray",         0.5f, 0.5f, 0.5f},
    {"grey",         0.5f, 0.5f, 0.5f},
    {"brown",        0.65f, 0.16f, 0.16f},
    {"pink",         1.0f, 0.75f, 0.80f},
    {"purple",       0.5f, 0.0f, 0.5f},
    {"darkgreen",    0.0f, 0.39f, 0.0f},
    {"skyblue",      0.53f, 0.81f, 0.92f}
  };
  /* where X11 has its file of names */
  static const char *const files[] = {
    "/usr/share/X11/rgb.txt",
    "/opt/X11/share/X11/rgb.txt",
    "/etc/X11/rgb.txt",
    "/usr/lib/X11/rgb.txt"
  };
  FILE *names = pgplot ? _giza_open_pgplot_names () : NULL;
  int found = 0;
  size_t i;

  if (has_names)
    *has_names = names != NULL;
  if (names)
    {
      found = _giza_find_colour_in_file (names, name, PGPLOT_NAME_LENGTH, rgb);
      fclose (names);
    }

  for (i = 0; !found && i < sizeof (colours) / sizeof (colours[0]); i++)
    if (_giza_same_name (colours[i].name, name, INT_MAX))
      {
        rgb[0] = colours[i].r;
        rgb[1] = colours[i].g;
        rgb[2] = colours[i].b;
        found = 1;
      }

  for (i = 0; !found && i < sizeof (files) / sizeof (files[0]); i++)
    {
      FILE *fp = fopen (files[i], "r");

      if (!fp)
        continue;
      found = _giza_find_colour_in_file (fp, name, INT_MAX, rgb);
      fclose (fp);
    }
  return !found;
}

/**
 * Finds the color of a name for the current device. On PGPLOT's pages the name
 * is looked for in PGPLOT's own file first, and one that is not found gives a
 * warning.
 *
 * Returns 0, or 1 if the name is not known.
 */
int
_giza_look_up_colour (const char *name, float rgb[3])
{
  const int pgplot = Dev[id].page.units_per_inch > 0.;
  int has_names;

  if (_giza_find_colour (name, pgplot, rgb, &has_names) == 0)
    return 0;

  if (pgplot)
    {
      _giza_warning ("PGSCRN", "No color has the name \"%.*s\"",
                     _giza_unpadded_length (name), name);
      if (!has_names)
        _giza_warning ("PGSCRN", "The table of names, rgb.txt, was not found: "
                       "PGPLOT_RGB can be set to its path");
    }
  return 1;
}

/**
 * Sets a color to that of a name, for PGSCRN. Returns 0, or 1 if the name is not
 * known, and then the color is unchanged.
 */
int
_giza_set_colour_by_name (int ci, const char *name)
{
  float rgb[3];

  if (_giza_look_up_colour (name, rgb) != 0)
    return 1;
  giza_set_colour_representation_float (ci, rgb[0], rgb[1], rgb[2]);
  return 0;
}

/**
 * Gives the current device the colors 0 and 1 of its window, if it is in one of the window
 * program. A program that adds to a plot has those of the program that made it.
 */
void
_giza_set_screen_colours (void)
{
  const giza_screen_device_t *screen = Dev[id].screen;

  if (!screen)
    return;
  giza_set_colour_representation (GIZA_BACKGROUND_COLOUR, screen->background[0],
                                  screen->background[1], screen->background[2]);
  giza_set_colour_representation (GIZA_FOREGROUND_COLOUR, screen->foreground[0],
                                  screen->foreground[1], screen->foreground[2]);
}

/* Sets a color to that of the name in an environment variable, if it is set */
static void
_giza_set_colour_from_environment (int ci, const char *variable)
{
  const char *name = _giza_environment (variable);

  if (name)
    _giza_set_colour_by_name (ci, name);
}

/**
 * Sets the colors that a device opened by PGOPEN or cpgopen starts with. They
 * are PGPLOT's, in black on white in a vector file, as on paper, and in white
 * on black on a screen or an image of one. As in pgopen.f, on PGPLOT's pages
 * PGPLOT_BACKGROUND and PGPLOT_FOREGROUND can name other colors for the two. A window
 * of the window program has colors that it was made with.
 */
void
_giza_init_pgplot_colours (void)
{
  const int screen = Dev[id].isInteractive || Dev[id].type == GIZA_DEVICE_NULL
    || Dev[id].type == GIZA_DEVICE_PNG || Dev[id].type == GIZA_DEVICE_MP4;
  const double background = screen ? 0. : 1.;
  const double foreground = 1. - background;

  giza_set_colour_palette (GIZA_COLOUR_PALETTE_PGPLOT);
  giza_set_colour_representation (GIZA_BACKGROUND_COLOUR,
                                  background, background, background);
  giza_set_colour_representation (GIZA_FOREGROUND_COLOUR,
                                  foreground, foreground, foreground);
  if (Dev[id].screen)
    {
      _giza_set_screen_colours ();
    }
  else if (Dev[id].page.units_per_inch > 0.)
    {
      _giza_set_colour_from_environment (GIZA_BACKGROUND_COLOUR, "PGPLOT_BACKGROUND");
      _giza_set_colour_from_environment (GIZA_FOREGROUND_COLOUR, "PGPLOT_FOREGROUND");
    }
  _giza_init_spare_colours ();
  _giza_draw_new_background ();
}
