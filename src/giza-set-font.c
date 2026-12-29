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

#include "giza-private.h"
#include "giza-text-private.h"
#include "giza-io-private.h"
#include "giza-set-font-private.h"
#include "giza-transforms-private.h"
#include <giza.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Depending on cairo version + capabilities enable FreeType and/or FontConfig support */
#undef GIZA_HAS_FT_FONT
#undef GIZA_HAS_FC_FONT

#include <cairo/cairo.h>
#if CAIRO_VERSION >= CAIRO_VERSION_ENCODE(1, 8, 0)
#   ifdef CAIRO_HAS_FT_FONT
#       define  GIZA_HAS_FT_FONT
#       include <cairo/cairo-ft.h>
#   endif /* CAIRO has FreeType support */
#   ifdef CAIRO_HAS_FC_FONT
#       define GIZA_HAS_FC_FONT
#       include <fontconfig/fontconfig.h>
#   endif /* CAIRO has FontConfig support */
#endif /* cairo >= 1.8.0 */


/* internal font cache actions */
void          _giza_cache_release_font(giza_font_t*);

#define MEASURED_SIZE 1000.

/* The fonts of text in FONTNAME of psdriv.f, in the same order and counting from 1.
 * Each family has a normal font, an italic, a bold and a bold italic. For the last
 * of all psdriv.f has URWGroteskT-Bold, as Zapf Chancery has no such font. */
static const char *const print_fonts[] = {
  "Times-Roman", "Times-Italic", "Times-Bold", "Times-BoldItalic",
  "Helvetica", "Helvetica-Oblique", "Helvetica-Bold", "Helvetica-BoldOblique",
  "Courier", "Courier-Oblique", "Courier-Bold", "Courier-BoldOblique",
  "NewCenturySchlbk-Roman", "NewCenturySchlbk-Italic", "NewCenturySchlbk-Bold",
  "NewCenturySchlbk-BoldItalic",
  "ZapfChancery", "ZapfChancery-Oblique", "ZapfChancery-Bold", "ZapfChancery-BoldOblique"
};

#define N_PRINT_FONTS ((int) (sizeof (print_fonts) / sizeof (print_fonts[0])))
#define N_STYLES 4

/* Their families, each with others that are like it, to use if it is not installed */
static const struct
{
  const char *name;
  cairo_font_slant_t slant; /* of its italic */
  const char *others[5];
} print_families[] = {
  { "Times", CAIRO_FONT_SLANT_ITALIC, { NULL } },
  { "Helvetica", CAIRO_FONT_SLANT_OBLIQUE, { NULL } },
  { "Courier", CAIRO_FONT_SLANT_OBLIQUE, { NULL } },
  { "New Century Schoolbook", CAIRO_FONT_SLANT_ITALIC,
    { "C059", "Century Schoolbook L", "TeX Gyre Schola", "Century Schoolbook", NULL } },
  { "Zapf Chancery", CAIRO_FONT_SLANT_ITALIC,
    { "Z003", "URW Chancery L", "TeX Gyre Chorus", "Apple Chancery", NULL } },
};

#define N_PRINT_FAMILIES (N_PRINT_FONTS / N_STYLES)

/* The codes in text that choose these families, in the same order */
static const char family_codes[] = "THCMZ";

/* The number last given to PGSCF in Giza's own style, where PGQCF returns it for any
 * device */
static int own_number = 1;

/**
 * Settings: giza_set_font
 *
 * Synopsis: Sets the current font to the family specified in font, otherwise it is unchanged.
 *
 * Input:
 *  -font :- the font family to be used.
 */
void
giza_set_font (const char *font)
{
   if (!_giza_check_device_ready ("giza_set_font"))
    return;

   _giza_set_font(font,CAIRO_FONT_SLANT_NORMAL,CAIRO_FONT_WEIGHT_NORMAL);

}

/**
 * Settings: giza_set_font_bold
 *
 * Synopsis: Sets the current font to the family specified in font, otherwise it is unchanged.
 *
 * Input:
 *  -font :- the font family to be used.
 */
void
giza_set_font_bold (const char *font)
{
   if (!_giza_check_device_ready ("giza_set_font_bold"))
    return;

   _giza_set_font(font,CAIRO_FONT_SLANT_NORMAL,CAIRO_FONT_WEIGHT_BOLD);
}

/**
 * Settings: giza_set_font_italic
 *
 * Synopsis: Sets the current font to the family specified in font, otherwise it is unchanged.
 *
 * Input:
 *  -font :- the font family to be used.
 */
void
giza_set_font_italic (const char *font)
{
   if (!_giza_check_device_ready ("giza_set_font_italic"))
    return;

   _giza_set_font(font,CAIRO_FONT_SLANT_ITALIC,CAIRO_FONT_WEIGHT_NORMAL);
}

/**
 * Settings: giza_set_font_bold_italic
 *
 * Synopsis: Sets the current font to the family specified in font, otherwise it is unchanged.
 *
 * Input:
 *  -font :- the font family to be used.
 */
void
giza_set_font_bold_italic (const char *font)
{
   if (!_giza_check_device_ready ("giza_set_font_bold_italic"))
    return;

   _giza_set_font(font,CAIRO_FONT_SLANT_ITALIC,CAIRO_FONT_WEIGHT_BOLD);
}


/* Whether a font has all the characters of a string */
static int
_giza_face_has_text (cairo_scaled_font_t *scaled, const char *text)
{
  cairo_glyph_t *glyphs = NULL;
  int n = 0, i, has;

  has = cairo_scaled_font_text_to_glyphs (scaled, 0., 0., text, -1, &glyphs, &n,
                                          NULL, NULL, NULL) == CAIRO_STATUS_SUCCESS;
  for (i = 0; has && i < n; i++)
    has = glyphs[i].index != 0;
  cairo_glyph_free (glyphs);
  return has && n > 0;
}

/* The size of some text in a font whose size is MEASURED_SIZE, which is 0 if the font
 * does not have all of it. It is large, as Cairo rounds what it measures on an image
 * to whole pixels. */
static cairo_text_extents_t
_giza_measure_face (cairo_font_face_t *face, const char *text)
{
  cairo_matrix_t font_matrix, identity;
  cairo_font_options_t *options = cairo_font_options_create ();
  cairo_scaled_font_t *scaled;
  cairo_text_extents_t extents = { 0., 0., 0., 0., 0., 0. };

  cairo_font_options_set_hint_style (options, CAIRO_HINT_STYLE_NONE);
  cairo_font_options_set_hint_metrics (options, CAIRO_HINT_METRICS_OFF);
  cairo_matrix_init_scale (&font_matrix, MEASURED_SIZE, MEASURED_SIZE);
  cairo_matrix_init_identity (&identity);
  scaled = cairo_scaled_font_create (face, &font_matrix, &identity, options);
  if (cairo_scaled_font_status (scaled) == CAIRO_STATUS_SUCCESS
      && _giza_face_has_text (scaled, text))
    cairo_scaled_font_text_extents (scaled, text, &extents);
  cairo_scaled_font_destroy (scaled);
  cairo_font_options_destroy (options);
  return extents;
}

/* Find the height of the capital letters of a font. The letters of a script font can
 * have swashes, so it is that of the lowest of three which are equally high in others.
 * A font of symbols can have Greek letters only, or none. */
static void
_giza_measure_capital (giza_font_t *font)
{
  static const char *const letters[] = { "H", "E", "I" };
  double least = 0.;
  size_t i;

  for (i = 0; i < sizeof (letters) / sizeof (letters[0]); i++)
    {
      const double height = _giza_measure_face (font->font, letters[i]).height;

      if (height > 0. && (least <= 0. || height < least))
        least = height;
    }
  if (least <= 0.)
    least = _giza_measure_face (font->font, "\u0397").height;

  font->capital = least > 0. ? least / MEASURED_SIZE : -1.;
}

/**
 * The height of the capital letters of the current font, as a fraction of the font
 * size. A font that has none is given the size in points of the one before it, or
 * if it lends characters, of the one that borrows them.
 */
double
_giza_font_capital (void)
{
  giza_font_t *current = Dev[id].Font;

  if (current && current->capital == 0.)
    _giza_measure_capital (current);
  if (current && current->capital > 0.)
    Dev[id].capital = current->capital;

  return Dev[id].capital > 0. ? Dev[id].capital : 1.;
}

/**
 * Lets a context write in a font, with letters that are smoothed in gray. Fontconfig can ask
 * for the red, green and blue parts of the pixels of a screen to be used instead. That is
 * wrong in a file, which is looked at on other screens, scaled and printed, and an image with
 * a transparent background cannot hold it.
 *
 * For letters CAIRO_ANTIALIAS_GOOD is the same as CAIRO_ANTIALIAS_GRAY, but until Cairo 1.17.4
 * what fontconfig asks for takes the place of the latter.
 */
void
_giza_use_font (cairo_t *context, const giza_font_t *font)
{
  cairo_font_options_t *options = cairo_font_options_create ();

  cairo_get_font_options (context, options);
  cairo_font_options_set_antialias (options, CAIRO_ANTIALIAS_GOOD);
  cairo_set_font_options (context, options);
  cairo_font_options_destroy (options);
  cairo_set_font_face (context, font->font);
}

/* Selects a font. If it has no capital letters, it is given the size of a font in which
 * they have this height, or if that is 0, of the one before it. */
static void
_giza_select_font (const char *font, cairo_font_slant_t slant, cairo_font_weight_t weight,
                   double capital)
{
   if (!_giza_check_device_ready ("_giza_set_font"))
    return;

   if(!font || strlen(font)==0)
     {
       _giza_warning ("_giza_set_font", "No font string passed, font unchanged.");
       return;
     }

   /* Get a handle for the requested font */
   giza_font_t*       fontptr = _giza_cache_get_font(font, slant, weight);

   if( fontptr==NULL ) {
       _giza_error("_giza_set_font", "Failed to get font for font=%s, slant=%d, weight=%d for Dev[%d] (font unchanged)", font, slant, weight, id);
       return;
   }

   /* store existing font matrix */
   cairo_matrix_t     mat;
   cairo_get_font_matrix (Dev[id].context, &mat);

   const int          firstFont = Dev[id].Font==NULL;
   const double       oldCapital = _giza_font_capital ();

   /* Release the Dev's current font and install the new one */
   _giza_cache_release_font(Dev[id].Font);
   Dev[id].Font = fontptr;
   Dev[id].Font->refCount++;
   if( capital>0. )
     Dev[id].capital = capital;

   /* And tell cairo to use this'un */
   _giza_use_font (Dev[id].context, Dev[id].Font);

   double oldCh;
   giza_get_character_height (&oldCh);
   giza_set_character_height (oldCh);

   /* The matrix before the first font is Cairo's own, which is not the size of any text,
    * so that of the character height stays */
   if( !firstFont && Dev[id].page.units_per_inch<=0. )
     {
       /* restore font matrix */
       cairo_set_font_matrix (Dev[id].context, &mat);
     }
   else if( !firstFont )
     {
       /* As in PGPLOT capital letters are equally high in all fonts. The old
        * matrix also has the angle of the text, and the size of a superscript. */
       const double scale = oldCapital / _giza_font_capital ();
       const int oldTrans = _giza_get_trans ();

       cairo_matrix_scale (&mat, scale, scale);
       _giza_set_trans (GIZA_TRANS_IDEN);
       cairo_set_font_matrix (Dev[id].context, &mat);
       cairo_font_extents (Dev[id].context, &Dev[id].fontExtents);
       _giza_set_trans (oldTrans);
     }

   _giza_glyph_cache_invalidate ();
}

void
_giza_set_font (const char *font, cairo_font_slant_t slant, cairo_font_weight_t weight)
{
  _giza_select_font (font, slant, weight, 0.);
}

/**
 * Whether the current device has one of PGPLOT's pages. A window of the window program has one
 * in both styles.
 */
int
_giza_has_pgplot_page (void)
{
  return Dev[id].page.units_per_inch > 0.;
}

/**
 * Keeps the current font and its number, for _giza_restore_font
 */
void
_giza_save_font (giza_saved_font_t *saved)
{
  saved->font = Dev[id].Font;
  saved->capital = _giza_has_pgplot_page () ? _giza_font_capital () : 0.;
  saved->number = Dev[id].numbered.number;
  saved->by_number = saved->font && saved->font == Dev[id].numbered.font;
}

/**
 * Selects a font for characters that a saved font does not have
 */
void
_giza_lend_font (const char *family, const giza_saved_font_t *borrower)
{
  _giza_select_font (family, CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL,
                     borrower->capital);
}

/**
 * Goes back to the saved font itself, without regard to its number
 */
void
_giza_return_font (const giza_saved_font_t *borrower)
{
  _giza_select_font (borrower->font->family, borrower->font->slant, borrower->font->weight,
                     borrower->capital);
}

/**
 * Goes back to a font. One that has a number is that of the number now, as text and
 * a new page can change the family.
 */
void
_giza_restore_font (const giza_saved_font_t *saved)
{
  if (!_giza_has_pgplot_page ())
    {
      /* in Giza's own style it becomes upright, and a long name loses its end */
      char family[GIZA_FONT_LEN];

      snprintf (family, sizeof (family), "%s", saved->font ? saved->font->family : "");
      giza_set_font (family);
    }
  else if (saved->by_number)
    _giza_set_pgplot_font (saved->number);
  else if (saved->font)
    {
      /* there is no number if it was saved on a device in Giza's own style */
      Dev[id].numbered.number = MAX (saved->number, 1);
      _giza_return_font (saved);
    }
}

/* The size of some letters in the font that Cairo gives for a family */
static cairo_text_extents_t
_giza_measure_family (const char *family)
{
  cairo_text_extents_t extents = { 0., 0., 0., 0., 0., 0. };
  int from_file;
  cairo_font_face_t *face = _giza_resolve_font (family, CAIRO_FONT_SLANT_NORMAL,
                                                CAIRO_FONT_WEIGHT_NORMAL, &from_file);

  if (face)
    {
      extents = _giza_measure_face (face, "Hamburg");
      cairo_font_face_destroy (face);
    }
  return extents;
}

/* Whether there is a font for a family. Cairo cannot be asked, and gives a font for
 * any name, so the family's is compared with the one for a name that no font has. That
 * one is often Helvetica, or has its widths, and then it is right for that family. */
static int
_giza_has_family (const char *family)
{
  /* the widths of the letters in Helvetica, in 1/1000 of its size */
  const double helvetica = 722. + 556. + 833. + 556. + 556. + 333. + 556.;
  const cairo_text_extents_t font = _giza_measure_family (family);
  const cairo_text_extents_t any = _giza_measure_family ("no font has this name");

  if (font.x_advance <= 0.)
    return 0;
  if (font.x_advance != any.x_advance || font.width != any.width
      || font.height != any.height)
    return 1;
  return strcmp (family, "Helvetica") == 0
    && fabs (1000. * font.x_advance / MEASURED_SIZE - helvetica) < 5.;
}

/* The name to use for one of the families: its own, that of another like it, or
 * Times, which is what psdriv.f takes when it does not know a name */
static const char *
_giza_installed_family (int family)
{
  static const char *installed[N_PRINT_FAMILIES]; /* those that have been looked for */
  const char *const *other;

  if (family == 0)
    return print_families[0].name;

  if (!installed[family] && _giza_has_family (print_families[family].name))
    installed[family] = print_families[family].name;
  for (other = print_families[family].others; !installed[family] && *other; other++)
    if (_giza_has_family (*other))
      installed[family] = *other;
  if (!installed[family])
    installed[family] = print_families[0].name;
  return installed[family];
}

/* The first of psdriv.f's fonts whose name starts with a value of PGPLOT_PS_FONT,
 * or Times-Roman, by the rules of GRPSFF. As there, fewer than three characters are
 * no name, and give 0. */
static int
_giza_find_print_font (const char *name)
{
  size_t length = name ? strlen (name) : 0;
  int i;

  while (length > 0 && name[length - 1] == ' ')
    length--;
  if (length < 3)
    return 0;

  for (i = 0; i < N_PRINT_FONTS; i++)
    if (strncasecmp (print_fonts[i], name, length) == 0)
      return i + 1;
  return 1;
}

/* Select one of Giza's own fonts for PGSCF */
static void
_giza_use_own_font (int number)
{
  switch (number)
    {
    case 4:
      giza_set_font ("cursive");
      break;
    case 3:
      giza_set_font_italic ("times");
      break;
    case 2:
      giza_set_font ("times");
      break;
    default:
      giza_set_font ("arial");
      break;
    }
}

/* Select one of psdriv.f's fonts. The other numbers are for its fonts without letters,
 * such as Symbol, or for none, and give Times-Roman. */
static void
_giza_use_print_font (int font)
{
  const int index = font >= 1 && font <= N_PRINT_FONTS ? font - 1 : 0;
  const int family = index / N_STYLES, style = index % N_STYLES;
  const char *name = _giza_installed_family (family);
  cairo_font_slant_t slant = CAIRO_FONT_SLANT_NORMAL;

  if (style % 2 == 1)
    slant = strcmp (name, print_families[family].name) == 0
      ? print_families[family].slant : CAIRO_FONT_SLANT_ITALIC;
  _giza_set_font (name, slant, style >= 2 ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
}

/**
 * The family that PGPLOT_PS_FONT, or a code in text since, has chosen for fonts 1 to 4
 * of the current device, or NULL if they are Giza's own. It need not be installed.
 */
const char *
_giza_print_family (void)
{
  const int font = Dev[id].numbered.print_font;

  return font > 0 ? print_families[(font - 1) / N_STYLES].name : NULL;
}

/**
 * Changes the font for a code in text, which is the character after a backslash and f,
 * when there is a print family. As in psdriv.f the code for a family gives its normal
 * font and changes what fonts 1 to 4 are, a character before A is that of a font's
 * number plus 32, and one that is not a code gives the normal font.
 *
 * psdriv.f has no script font, so that is Giza's own. \fG gives the normal font of the
 * current family, where psdriv.f selects Symbol for the rest of the page.
 */
void
_giza_switch_print_font (char code)
{
  const char *family = strchr (family_codes, code);
  int font;

  if (code == 's' || code == 'S')
    {
      _giza_use_own_font (4);
      return;
    }

  if (code && family)
    Dev[id].numbered.print_font = 1 + N_STYLES * (int) (family - family_codes);
  font = Dev[id].numbered.print_font;
  if (code == 'i')
    font += 1;
  else if (code == 'R')
    font += 2;
  else if (code == 'I')
    font += 3;
  else if (code >= ' ' && code < 'A')
    font = code - ' ';
  _giza_use_print_font (font);
}

/**
 * Goes back to the family of PGPLOT_PS_FONT, as psdriv.f does when it begins a page. The
 * current font follows when it is restored.
 */
void
_giza_start_page_font (void)
{
  Dev[id].numbered.print_font = Dev[id].numbered.page_print_font;
}

/**
 * Selects one of fonts 1 to 4 without a change to the number that PGQCF returns
 */
void
_giza_use_pgplot_font (int number)
{
  if (Dev[id].numbered.print_font > 0)
    _giza_use_print_font (Dev[id].numbered.print_font + number - 1);
  else
    _giza_use_own_font (number);
}

/**
 * PGSCF: selects a font by its number. On PGPLOT's pages each device has its own, and
 * one that does not exist is font 1, as in grsfnt.f.
 */
void
_giza_set_pgplot_font (int number)
{
  if (!_giza_has_pgplot_page ())
    own_number = number;
  else if (number < 1 || number > N_STYLES)
    {
      _giza_warning ("PGSCF", "There is no font %d, using font 1", number);
      number = 1;
    }

  Dev[id].numbered.number = number;
  _giza_use_pgplot_font (number);
  Dev[id].numbered.font = Dev[id].Font;
}

/**
 * PGQCF: the number of the font
 */
void
_giza_get_pgplot_font (int *number)
{
  *number = _giza_has_pgplot_page () ? Dev[id].numbered.number : own_number;
}

/**
 * Settings: giza_get_font
 *
 * Sets font to a string representing the font family.
 *
 * Input:
 *  -font :- Gets set to the current font family
 *  -n    :- The length of memory allocated to font
 *
 * See Also: giza_set_font
 */
void
giza_get_font (char *font, int n)
{
   if (!_giza_check_device_ready ("giza_get_font"))
    return;

   if (n < 1)
     {
       _giza_warning ("giza_get_font", "Destination string is too short; sais %d characters available", n);
       return;
     }
   if( Dev[id].Font==NULL )
   {
       _giza_warning ("giza_get_font", "Device %d has no Font set?", id);
       font[0] = '\0';
       return;
   }
   /* note: the .family member is always valid */
   strncpy (font,  Dev[id].Font->family, n - 1);
}

/**
 * Sets the default font and character height.
 *
 * If the environment variable GIZA_FONT is set
 * it's value will be used to set the font family,
 * otherwise the system specific default is used.
 *
 * On PGPLOT's pages the default is font 1, and PGPLOT_PS_FONT chooses the family
 * of fonts 1 to 4, except on a PNG file.
 */
void
_giza_init_font (void)
{
  char *tmp = getenv ("GIZA_FONT");

  if (_giza_has_pgplot_page ())
    {
      if (!Dev[id].page.raster)
        Dev[id].numbered.page_print_font =
          _giza_find_print_font (_giza_environment ("PGPLOT_PS_FONT"));
      _giza_start_page_font ();
      _giza_set_pgplot_font (1);
      if (!tmp)
        return;
    }

  if(!tmp)
    {
      tmp = "Times";
    }
  giza_set_font (tmp);
}

/**
 * release the font for the current device
 */
void
_giza_free_font (void)
{
  _giza_cache_release_font( Dev[id].Font );
  Dev[id].Font = NULL;
}


#ifdef GIZA_HAS_FT_FONT
static void
_giza_destroy_ft_face(void *data)
{
    FT_Done_Face((FT_Face) data);
}
#endif

#ifdef GIZA_HAS_FC_FONT
/* What fontconfig is asked for to find a font, or NULL if there is no memory */
static FcPattern *
_giza_make_pattern (const char *family, cairo_font_slant_t slant, cairo_font_weight_t weight)
{
  return FcPatternBuild (NULL, FC_FAMILY, FcTypeString, family, FC_SLANT, FcTypeInteger,
                         slant == CAIRO_FONT_SLANT_ITALIC ? FC_SLANT_ITALIC
                         : slant == CAIRO_FONT_SLANT_OBLIQUE ? FC_SLANT_OBLIQUE
                         : FC_SLANT_ROMAN,
                         FC_WEIGHT, FcTypeInteger,
                         weight == CAIRO_FONT_WEIGHT_BOLD ? FC_WEIGHT_BOLD : FC_WEIGHT_NORMAL,
                         (char *) NULL);
}
#endif

int
_giza_has_outlines (const char *family, cairo_font_slant_t slant, cairo_font_weight_t weight)
{
#ifdef GIZA_HAS_FC_FONT
  FcPattern *search = _giza_make_pattern (family, slant, weight);
  FcPattern *found = NULL;
  FcResult result;
  FcBool is_scalable = FcTrue, is_coloured = FcFalse;

  /* what cairo does to find it */
  if (search && FcConfigSubstitute (NULL, search, FcMatchPattern))
    {
      FcDefaultSubstitute (search);
      found = FcFontMatch (NULL, search, &result);
    }
  if (found)
    {
      FcPatternGetBool (found, FC_SCALABLE, 0, &is_scalable);
#ifdef FC_COLOR
      FcPatternGetBool (found, FC_COLOR, 0, &is_coloured);
#endif
      FcPatternDestroy (found);
    }
  if (search)
    FcPatternDestroy (search);
  return is_scalable && !is_coloured;
#else
  (void) family;
  (void) slant;
  (void) weight;
  return 1;
#endif
}

/*
 * Attempt to load the specified font, using FT or FontConfig -
 * whichever is enabled and works. If from_file is NULL, the font is not
 * taken for the name of a file, and otherwise it says whether it is one */
cairo_font_face_t*
_giza_resolve_font(const char* font, cairo_font_slant_t slant, cairo_font_weight_t weight,
                   int* from_file)
{
    /* for error reporting, keep track of which mechanisms were tried to get the font*/
    char               tried[128] = {0,};
    /* The new font, if any */
    cairo_font_face_t* newFont = NULL;

    if( from_file )
        *from_file = 0;

#ifdef GIZA_HAS_FT_FONT
    /* Attempt one: try FreeType font.
     * We must remember (1) did we try to initalize the FT library and
     * (2) what was the result of that */
    static int                         didFtInit = 0, ftInitOk = 0;
    static FT_Library                  ft_library;
    static const cairo_user_data_key_t key = {0};

    if( !didFtInit ) {
       ftInitOk  = !FT_Init_FreeType( &ft_library ); 
       didFtInit = 1;
       if( !ftInitOk )
           _giza_warning("_giza_resolve_font","error initialising freetype library");
    }

    /* If FT Library was initialized we may ask it to get the font */
    if( ftInitOk && from_file ) {
        FT_Face newFace;
        if( FT_New_Face(ft_library, font, 0, &newFace)==0 ) {
            /* Can we make a font out of that one? */
            if( (newFont=cairo_ft_font_face_create_for_ft_face(newFace, 0)) != NULL ) {
                /* tie the lifetime of the FT_Face object to the
                 * cairo font object as per cairo documentation */
                cairo_font_face_set_user_data(newFont, &key, newFace, _giza_destroy_ft_face);
                *from_file = 1;
            } else {
                /* We got a FT_Face but not a cairo font */
                _giza_error("giza_set_font", "FT_Face succeeded for font %s but cairo_font_face_create_for_ft failed", font);
                /* The FT_Face can go now */
                FT_Done_Face(newFace);
            }
        }
        /* We did try FreeType */
        strcat(tried, "FreeType ");
    } /* FreeType lib initialized Ok */

#endif /* GIZA_HAS_FT_FONT */

#ifdef GIZA_HAS_FC_FONT
    /* Try fontconfig if we seem to has it and no new font yet.
     * Also need to keep track of wether the library was initialised
     * and if so what the result of that was */
    static FcBool    didFcInit = FcFalse, fcInitOk = FcFalse;
    static FcConfig* configPtr = NULL;

    if( didFcInit==FcFalse ) {
        fcInitOk  = FcInit();
        configPtr = (fcInitOk==FcTrue ? FcInitLoadConfigAndFonts() : NULL);
        fcInitOk  = (fcInitOk && configPtr!=NULL) ? FcTrue : FcFalse;
        didFcInit = FcTrue;
        if( fcInitOk==FcFalse )
           _giza_warning("giza_resolve_font","error initialising fontconfig library");
    }

    if( fcInitOk && newFont==NULL ) {
        /* See if we can load the requested font through FontConfig */
        FcPattern*  search = _giza_make_pattern(font, slant, weight);
        if( search ) {
            /* FontConfig yielded a result. Great. */
            if( (newFont=cairo_ft_font_face_create_for_pattern(search))==NULL )
                _giza_error("giza_resolve_font", "FontConfig search succeeded for font %s but cairo_ft_font_face_create_for_pattern didn't", font);
            /* Whichever the result was, we don't need the search result anymore */
            FcPatternDestroy( search );
        } else {
            _giza_warning("giza_resolve_font", "Could not create FontConfig search pattern for font %s", font);
        }
        /* We tried FontConfig */
        strcat(tried, "FontConfig ");
    } /* FontConfig OK and font not yet found */

#endif /* GIZA_HAS_FC_FONT */

    /* If still no font, try toy_font_face_create .... */
    if( newFont==NULL && (newFont=cairo_toy_font_face_create(font, slant, weight))==NULL )
        strcat(tried, "cairo_toy_font ");
   
    if( newFont==NULL ) 
        _giza_warning("_giza_resolve_font","No cairo_font_t for font=%s, slant=%d, weight=%d [tried: %s]", font, slant, weight, tried);
    return newFont;
}


/*************************************************************
 *
 *  The internal font cache
 *
 *************************************************************/

typedef struct _giza_font_cache_element_t {
    struct _giza_font_cache_element_t* next;
    struct _giza_font_cache_element_t* previous;
    giza_font_t                        font;
} giza_font_cache_element_t;

static giza_font_cache_element_t*   _giza_font_cache = NULL;

/* Check if an entry for the font already present in the cache.
 * - Yes? Just return the giza_font_t in that entry
 * - No?  Attempt to resolve the font (FreeType/FontConfig/Toy)
 *        and add a new entry to the cache with refcount == 1
 *
 * Parameters:
 * -family: name of the font, assume already tested for non-NULL-ness
 * -slant:  the requested slant of the font
 * -weigth: the requested weight of the font
 * -system_only: the family is not taken for the name of a file
 */
static giza_font_t*
_giza_cache_find_font(const char* family, cairo_font_slant_t slant, cairo_font_weight_t weight, int system_only)
{
    giza_font_cache_element_t*  cur;
    int                         from_file = 0;

    /* Check if we already have this one */
    for(cur = _giza_font_cache; cur!=NULL; cur = cur->next)
        /* case insensitive font family check */
        if( strcasecmp(cur->font.family, family)==0 && cur->font.slant==slant && cur->font.weight==weight &&
            !(system_only ? cur->font.from_file : cur->font.system_only) )
            break;
    if( cur!=NULL )
        return &cur->font;

    /* If we didn't find it, let's add one.
       Let cairo create a new font face */
    cairo_font_face_t*  newFont = _giza_resolve_font(family, slant, weight, system_only ? NULL : &from_file);
    if( newFont==NULL ) {
        _giza_error("_giza_cache_get_font", "Failed to load font (family=%s, slant=%d, weight=%d)", family, slant, weight);
        return NULL;
    }
    /* Create new entry */
    giza_font_cache_element_t*  newEntry = (giza_font_cache_element_t*)calloc( 1, sizeof(giza_font_cache_element_t) );
    if( newEntry==NULL ) {
        _giza_error("_giza_cache_get_font", "Out of memory allocating giza_font_cache entry");
        /* Release the cairo font */
        cairo_font_face_destroy( newFont );
        return NULL;
    }
    /* Fill in the new cache entry.
     * Memory allocation story: we initialize the refCount to '1' here.
     * This effectively means the font will remain in memory for the
     * lifetime of the library - devices opening, closing, changing font,
     * will never make the refcount drop to zero (*).
     *
     * Reason: otherwise each font would be unloaded _at every font change_
     *         which would be a tad inefficient, see this scenario:
     *      
     *      open device -> sets default font, refcount == 1
     *      application sets cursive font:
     *          - decrease ref on current font (default) => goes to 0 =>
     *            delete font
     *          - allocate cursive font, set refcount to 1
     *          - change back to default font:
     *              - decrease refcount on current font (cursive): 1 -> 0
     *                  delete cursive font
     *              - get entry for default font: oh no! we just deleted it,
     *                must re-create it ...
     *      etc etc
     *
     * The downside is that at program shutdown (PGEND), extra code is added
     * to force-unload the font cache.
     *
     * By the way, this is also the reason why we don't use the
     *   cairo_font_face_reference() counting mechanism because it would suffer from
     *   the same problem. If there's only one device with one current font,
     *   the refcount would toggle between 0,1,0 on every font change, making
     *   cairo delete+allocate+delete+allocate etc.
     * By the 2nd way: investigating cairo_font_face_reference_count() 
     *   seems to be out of sync with what WE do. When manually doing
     *   while( cairo_font_face_reference_count(face) )
     *     cairo_font_face_destroy(face);
     *   it immediately SIGSEGVs or bombs out with double delete.
     *   So relying on cairo's internal font refcounting seems not a good
     *   idea at this point.
     *
     * (*) Not /entirely/ true; in order to ensure _proper_ memory management,
     *     code was added to force-unload the font cache in case no open
     *     device(s) remain after PGCLOS. Some applications don't call PGEND.
     *     This means that the cache may be dropped/rebuilt over the
     *     lifetime of the library, e.g. if an application closes all
     *     devices and then starts opening new one(s) again.
     *     Still, this a significantly less overhead compared to
     *     loading/unloading fonts at every font change.
     */
    newEntry->font.family   = strdup(family); /* No worries, success will be checked below. */
    newEntry->font.slant    = slant;
    newEntry->font.weight   = weight;
    newEntry->font.refCount = 1;              /* This will keep the fonts in memory 'for ever' */
    newEntry->font.font     = newFont;
    newEntry->font.from_file   = from_file;
    newEntry->font.system_only = system_only;

    if( newEntry->font.family==NULL ) {
        _giza_error("_giza_cache_get_font", "Out of memory copying font family into cache");
        /* Release the cairo font */
        cairo_font_face_destroy( newFont );
        /* And the memory for the new entry */
        free( newEntry );
        return NULL;
    }
    /* Now we're all set to add this one to the cache.
     * Easiest is at the head of the list */
    if( _giza_font_cache )
        _giza_font_cache->previous = newEntry;
    newEntry->next   = _giza_font_cache;
    _giza_font_cache = newEntry;

    return &newEntry->font;
}

giza_font_t*
_giza_cache_get_font(const char* family, cairo_font_slant_t slant, cairo_font_weight_t weight)
{
    return _giza_cache_find_font(family, slant, weight, 0);
}

giza_font_t*
_giza_cache_get_font_again(const char* family, cairo_font_slant_t slant, cairo_font_weight_t weight, int from_file)
{
    return _giza_cache_find_font(family, slant, weight, !from_file);
}


/* If a device is closed or another font is set, release one instance of the
 * current font */
void
_giza_cache_release_font(giza_font_t* fontptr)
{
    giza_font_cache_element_t*  cur;

    /* Check which cache element has this font */
    for(cur = _giza_font_cache; cur!=NULL; cur = cur->next)
        if( &cur->font==fontptr )
            break;
    if( cur==NULL ) {
        /* this is an error if fontptr != NULL */
        if( fontptr!=NULL )
            _giza_error("_giza_cache_release_font", "Internal error: no cache element has font pointer == %p", (void*)fontptr);
        return;
    }
    /* Decrease refcount. If still > 0 we're quickly done */
    if( --cur->font.refCount > 0 )
        return;

    /* No more references to this font */
    cairo_font_face_destroy( cur->font.font );
    free( cur->font.family );
    /* remove it from the cache */
    if( cur->previous )
        cur->previous->next = cur->next;
    if( cur->next )
        cur->next->previous = cur->previous;
    /* Did we remove the head of the list? */
    if( cur==_giza_font_cache )
        _giza_font_cache = cur->next;
    /* and release the memory for the cache element */
    free( cur );
}

/* At program end (giza_close_devices) the whole font cache will be unloaded */
void
_giza_unload_font_cache (void)
{
  /* The simplest approach ... */
  while( _giza_font_cache )
    _giza_cache_release_font( &_giza_font_cache->font );
}

