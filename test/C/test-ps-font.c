/* giza - a scientific plotting library built on cairo
 *
 * The fonts of a device with one of PGPLOT's pages, and PGPLOT_PS_FONT, which
 * chooses the family of those of PostScript, PDF and SVG files.
 *
 * A computer need not have any of the families, so the one that is asked for is
 * tested apart from the one that is used in its place.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-set-font-private.h"
#include "giza-text-private.h"
#include "giza-transforms-private.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-ps-font.dir"

#define NORMAL CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL
#define ITALIC CAIRO_FONT_SLANT_ITALIC, CAIRO_FONT_WEIGHT_NORMAL
#define BOLD CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD
#define BOLD_ITALIC CAIRO_FONT_SLANT_ITALIC, CAIRO_FONT_WEIGHT_BOLD

/* The families, with a value of the variable that asks for each and what can be
 * used for it */
static const struct
{
  const char *value;
  const char *names[7];
} families[] = {
  { "Times", { "Times" } },
  { "Helvetica", { "Helvetica", "Times" } },
  { "Courier", { "Courier", "Times" } },
  { "NewCentury", { "New Century Schoolbook", "C059", "Century Schoolbook L",
                    "TeX Gyre Schola", "Century Schoolbook", "Times" } },
  { "Zapf", { "Zapf Chancery", "Z003", "URW Chancery L", "TeX Gyre Chorus",
              "Apple Chancery", "Times" } },
};

#define N_FAMILIES 5

static void
set_variable (const char *name, const char *value)
{
  if (value)
    setenv (name, value, 1);
  else
    unsetenv (name);
}

/* Open a device with a value for PGPLOT_PS_FONT, or NULL for none */
static int
open_with (const char *device, const char *value)
{
  set_variable ("PGPLOT_PS_FONT", value);
  return cpgopen (device) > 0;
}

/* The family of the current font */
static const char *
current_family (void)
{
  static char family[80];

  memset (family, 0, sizeof (family));
  giza_get_font (family, sizeof (family));
  return family;
}

static int
is_family (const char *family)
{
  return strcasecmp (current_family (), family) == 0;
}

/* Whether a print family is in force, and the current font is it or one that can
 * be used for it */
static int
is_print_family (const char *family)
{
  const char *asked = _giza_print_family ();
  int i, j;

  if (!asked || strcmp (asked, family) != 0)
    return 0;
  for (i = 0; i < N_FAMILIES; i++)
    if (strcmp (families[i].names[0], family) == 0)
      for (j = 0; families[i].names[j]; j++)
        if (is_family (families[i].names[j]))
          return 1;
  return 0;
}

/* Whether the current font has a slant, which Helvetica and Courier have as an
 * oblique, and a weight */
static int
is_style (cairo_font_slant_t slant, cairo_font_weight_t weight)
{
  const giza_font_t *font = Dev[id].Font;

  return (font->slant != CAIRO_FONT_SLANT_NORMAL) == (slant != CAIRO_FONT_SLANT_NORMAL)
    && font->weight == weight;
}

static int
font_number (void)
{
  int font = -1;

  cpgqcf (&font);
  return font;
}

/* A device starts in font 1, with a value for the variable. Fonts 1 to 4 are then
 * a family's, or if that is NULL Giza's own. */
static void
check_fonts (const char *device, const char *value, const char *family)
{
  static const char *const own[] = { "Arial", "Times", "Times", "cursive" };
  int font, before = failures;

  CHECK (open_with (device, value));
  CHECK (font_number () == 1);
  for (font = 0; font <= 4; font++)
    {
      const int number = MAX (font, 1);

      /* 0 is the font at the start */
      if (font > 0)
        cpgscf (font);
      CHECK (font_number () == number);
      if (family)
        {
          CHECK (is_print_family (family));
          CHECK ((Dev[id].Font->slant != CAIRO_FONT_SLANT_NORMAL)
                 == (number == 2 || number == 4));
          CHECK ((Dev[id].Font->weight == CAIRO_FONT_WEIGHT_BOLD) == (number > 2));
        }
      else
        {
          CHECK (_giza_print_family () == NULL);
          CHECK (is_family (own[number - 1]));
          CHECK (number == 3 ? is_style (ITALIC) : is_style (NORMAL));
        }
    }
  cpgclos ();

  if (failures > before)
    fprintf (stderr, "%s with '%s'\n", device, value ? value : "(not set)");
}

static void
check_names (void)
{
  static const char *const devices[] = {
    "f.ps/PS", "f.ps/CPS", "f.ps/VPS", "f.ps/VCPS", "f.pdf/PDF", "f.pdf/VPDF",
    "f.svg/SVG", "f.svg/VSVG"
  };
  size_t i;

  for (i = 0; i < sizeof (devices) / sizeof (devices[0]); i++)
    {
      check_fonts (devices[i], NULL, NULL);
      check_fonts (devices[i], "Courier", "Courier");
    }

  /* fewer than three characters, without the blanks at the end, are no name */
  check_fonts ("f.ps/CPS", "no", NULL);
  check_fonts ("f.ps/CPS", "NO", NULL);
  check_fonts ("f.ps/CPS", "", NULL);
  check_fonts ("f.ps/CPS", "     ", NULL);
  check_fonts ("f.ps/CPS", "Co", NULL);
  check_fonts ("f.ps/CPS", "Co   ", NULL);

  /* the first letters are enough, in either case */
  check_fonts ("f.ps/CPS", "Times", "Times");
  check_fonts ("f.ps/CPS", "hel", "Helvetica");
  check_fonts ("f.pdf/PDF", "COURIER", "Courier");
  check_fonts ("f.svg/SVG", "tim", "Times");
  check_fonts ("f.ps/CPS", "NewCentury", "New Century Schoolbook");
  check_fonts ("f.ps/CPS", "NEW ", "New Century Schoolbook");
  check_fonts ("f.ps/CPS", "Zapf", "Zapf Chancery");
  check_fonts ("f.ps/CPS", "zapfchancery", "Zapf Chancery");

  /* Times for any other, as for a font whose characters are not letters */
  check_fonts ("f.ps/CPS", "Garamond", "Times");
  check_fonts ("f.ps/CPS", "Timesx", "Times");
  check_fonts ("f.ps/CPS", " Courier", "Times");
  check_fonts ("f.ps/CPS", "Courier New", "Times");
  check_fonts ("f.ps/CPS", "Symbol", "Times");

  /* PNG files have PGPLOT's own fonts */
  check_fonts ("f.png/PNG", "Courier", NULL);
}

/* A name in full is font 1, and the next in psdriv.f's list are the others */
static void
check_full_names (void)
{
  CHECK (open_with ("f.ps/CPS", "helvetica-bold"));
  CHECK (is_print_family ("Helvetica") && is_style (BOLD));
  cpgscf (2);
  CHECK (is_style (BOLD_ITALIC));
  cpgscf (3);
  CHECK (is_style (NORMAL));
  cpgclos ();

  CHECK (open_with ("f.ps/CPS", "ZapfChancery-Bold"));
  CHECK (is_print_family ("Zapf Chancery") && is_style (BOLD));
  /* past the end of the list */
  cpgscf (4);
  CHECK (is_family ("Times") && is_style (NORMAL));
  cpgclos ();
}

/* In Giza's own style there is no print family, the first font is Times, and a
 * number is kept as it was given */
static void
check_giza_style (void)
{
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  CHECK (open_with ("g.ps/CPS", "Courier"));
  CHECK (_giza_print_family () == NULL);
  CHECK (is_family ("Times") && is_style (NORMAL));
  cpgscf (1);
  CHECK (is_family ("Arial"));
  cpgscf (3);
  CHECK (is_family ("Times") && is_style (ITALIC));
  CHECK (font_number () == 3);
  cpgscf (7);
  CHECK (is_family ("Arial"));
  CHECK (font_number () == 7);
  cpgclos ();
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
}

/* The height and width of some letters of the current font at a large size */
static cairo_text_extents_t
measure_letters (void)
{
  cairo_text_extents_t extents;

  cairo_save (Dev[id].context);
  cairo_identity_matrix (Dev[id].context);
  cairo_set_font_size (Dev[id].context, 1000.);
  cairo_text_extents (Dev[id].context, "Hamburgefonstiv", &extents);
  cairo_restore (Dev[id].context);
  return extents;
}

static int
same_size (cairo_text_extents_t a, cairo_text_extents_t b)
{
  return a.x_advance == b.x_advance && a.width == b.width && a.height == b.height;
}

/* What is used for a family is not the font that Cairo gives for any name. It can
 * be if it is Times, or if that font is a Helvetica. */
static void
check_installed (void)
{
  int i;

  for (i = 0; i < N_FAMILIES; i++)
    {
      char used[80];
      cairo_text_extents_t extents, arbitrary;

      CHECK (open_with ("f.ps/CPS", families[i].value));
      snprintf (used, sizeof (used), "%s", current_family ());
      extents = measure_letters ();
      CHECK (extents.x_advance > 0.);
      giza_set_font ("no font has this name");
      arbitrary = measure_letters ();
      if (strcmp (used, "Times") != 0 && strcmp (used, "Helvetica") != 0)
        CHECK (!same_size (extents, arbitrary));
      cpgclos ();
    }
}

/* What a string leaves behind */
typedef struct
{
  char *bytes;     /* the file, without its date */
  size_t size;
  float length;    /* PGLEN, in inches */
} page_t;

/* Select font 1 to 4. For 0 the value is a name instead, or some with commas between
 * them that are selected one after the other. */
static void
select_font (const char *value, int font)
{
  char names[200], *name;

  if (font > 0)
    {
      cpgscf (font);
      return;
    }
  snprintf (names, sizeof (names), "%s", value);
  for (name = strtok (names, ","); name; name = strtok (NULL, ","))
    giza_set_font (name);
}

/* Close a device and read its file */
static page_t
close_page (const char *file)
{
  page_t page = { NULL, 0, 0.f };
  struct stat info;
  char *date;

  CHECK (cairo_status (Dev[id].context) == CAIRO_STATUS_SUCCESS);
  cpgclos ();

  page.bytes = slurp (file);
  CHECK (page.bytes != NULL && stat (file, &info) == 0);
  if (page.bytes)
    page.size = (size_t) info.st_size;
  date = page.bytes ? strstr (page.bytes, "%%CreationDate") : NULL;
  if (date)
    memset (date, ' ', strcspn (date, "\n"));
  return page;
}

static int
same_bytes (page_t a, page_t b)
{
  return a.bytes && b.bytes && a.size == b.size && memcmp (a.bytes, b.bytes, a.size) == 0;
}

/* The device of write_page */
static struct
{
  const char *device, *file;
} written = { "s.ps/CPS", "s.ps" };

static void
write_on_png (int png)
{
  written.device = png ? "s.png/PNG" : "s.ps/CPS";
  written.file = png ? "s.png" : "s.ps";
}

/* A page with a string in font 1 to 4, with a value for the variable, or for font 0 in
 * the font of that name. With no string there is only something for a page to be made. */
static page_t
write_page (const char *value, int font, const char *text)
{
  page_t page;
  float length = 0.f, vertical;

  remove (written.file);
  CHECK (open_with (written.device, font > 0 ? value : NULL));
  cpgpage ();
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., 10., 0., 10.);
  cpgsch (3.);
  select_font (value, font);
  cpgpt1 (9., 9., 2);
  if (text)
    {
      cpglen (1, text, &length, &vertical);
      cpgptxt (1., 5., 30., 0.5, text);
    }
  page = close_page (written.file);
  page.length = length;
  return page;
}

/* The character height for the size of a drawing, and the height of its capitals in
 * points: 21 units of a grid that has 32.5 to the character height */
#define LARGE 20.f
#define LARGE_CAPITAL (LARGE * 7.8 / 40. * 21. / 32.5 * 72.)

/* The height of the ink of a string in points, by the bounding box of its file, which
 * can be up to 2 points larger. The font is as for write_page. */
static double
drawn_height (const char *value, int font, const char *text)
{
  int x1, y1, x2, y2;
  const char *line;
  char *bytes;
  double height = 0.;

  remove ("h.ps");
  CHECK (open_with ("h.ps/VCPS", font > 0 ? value : NULL));
  cpgpage ();
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., 10., 0., 10.);
  cpgsch (LARGE);
  select_font (value, font);
  cpgptxt (2., 5., 0., 0., text);
  cpgclos ();

  bytes = slurp ("h.ps");
  line = bytes ? strstr (bytes, "%%BoundingBox:") : NULL;
  if (line && sscanf (line, "%%%%BoundingBox: %d %d %d %d", &x1, &y1, &x2, &y2) == 4)
    height = y2 - y1;
  CHECK (height > 0.);
  free (bytes);
  return height;
}

/* Whether a height from drawn_height is in a range */
static int
is_height (double height, double least, double most)
{
  if (height >= least - 0.5 && height <= most + 2.5)
    return 1;
  fprintf (stderr, "%g points, not %g to %g\n", height, least, most);
  return 0;
}

/* Whether a string in one font, with a value for the variable, is drawn and
 * measured as another is in another font, with its own value */
static int
same (const char *value, int font, const char *text,
      const char *other_value, int other_font, const char *other)
{
  page_t blank = write_page (value, font, NULL);
  page_t a = write_page (value, font, text);
  page_t b = write_page (other_value, other_font, other);
  const int drawn = blank.bytes && a.bytes && b.bytes && !same_bytes (a, blank);
  const int equal = drawn && same_bytes (a, b) && fabs (a.length - b.length) < 1.e-4;

  if (!equal)
    fprintf (stderr, "%s: '%s' in font %d of %s: %s\n", written.device, text, font,
             value ? value : "(not set)", drawn ? "differs" : "nothing written");
  free (blank.bytes);
  free (a.bytes);
  free (b.bytes);
  return equal;
}

/* The italic, bold and bold italic of each family are the fonts that Cairo gives for
 * them, and not the normal one unless Cairo has no other */
static void
check_styles (void)
{
  static const struct
  {
    int font;
    void (*set) (const char *);
  } styles[] = {
    { 2, giza_set_font_italic }, { 3, giza_set_font_bold }, { 4, giza_set_font_bold_italic }
  };
  int i, style;

  for (i = 0; i < N_FAMILIES; i++)
    for (style = 0; style < 3; style++)
      {
        char used[80];
        cairo_text_extents_t normal, own, print;

        CHECK (open_with ("f.ps/CPS", families[i].value));
        snprintf (used, sizeof (used), "%s", current_family ());
        normal = measure_letters ();
        styles[style].set (used);
        own = measure_letters ();
        cpgscf (styles[style].font);
        print = measure_letters ();
        CHECK (print.width > 0.);
        if (!same_size (own, normal))
          CHECK (!same_size (print, normal));
        cpgclos ();
      }
}

/* The codes in text are those of psdriv.f */
static void
check_codes (void)
{
  const char *courier = "Courier";

  /* styles of the family, whatever the font */
  CHECK (same (courier, 3, "\\fnAb", courier, 1, "Ab"));
  CHECK (same (courier, 2, "\\frAb", courier, 1, "Ab"));
  CHECK (same (courier, 1, "\\fiAb", courier, 2, "Ab"));
  CHECK (same (courier, 1, "\\fRAb", courier, 3, "Ab"));
  CHECK (same (courier, 1, "\\fIAb", courier, 4, "Ab"));
  CHECK (same (courier, 1, "\\FRAb", courier, 3, "Ab"));
  CHECK (same (courier, 4, "\\fxAb", courier, 1, "Ab"));
  CHECK (same (courier, 4, "\\f\u00e9Ab", courier, 1, "Ab"));
  CHECK (same (courier, 1, "a\\f", courier, 1, "a"));

  /* the cursive font, which is not one of the family */
  CHECK (same (courier, 1, "\\fsAb", NULL, 4, "Ab"));
  CHECK (same (courier, 1, "\\fSAb", NULL, 4, "Ab"));

  /* families */
  CHECK (same (courier, 1, "\\fTAb", "Times", 1, "Ab"));
  CHECK (same (courier, 1, "\\fHAb", "Helvetica", 1, "Ab"));
  CHECK (same ("Times", 1, "\\fCAb", courier, 1, "Ab"));
  CHECK (same (courier, 1, "\\fMAb", "NewCentury", 1, "Ab"));
  CHECK (same (courier, 1, "\\fZAb", "Zapf", 1, "Ab"));
  CHECK (same ("Times", 3, "\\fC\\fRAb\\fi c", courier, 3, "Ab\\fi c"));
  CHECK (same ("Times", 1, "\\fR\\fCAb", courier, 1, "Ab"));

  /* a font by its number in psdriv.f's list, as the character 32 after it */
  CHECK (same ("Times", 1, "\\f*Ab", courier, 2, "Ab"));
  CHECK (same (courier, 1, "\\f$Ab", "Times", 4, "Ab"));
  CHECK (same (courier, 1, "\\f@Ab", "Times", 1, "Ab"));

  /* without the variable they are those of grsyds.f */
  CHECK (same (NULL, 1, "\\fRAb", NULL, 2, "Ab"));
  CHECK (same (NULL, 2, "\\fIAb", NULL, 3, "Ab"));
  CHECK (same (NULL, 2, "\\fCAb", NULL, 1, "Ab"));
  CHECK (same (NULL, 2, "\\fTAb", NULL, 1, "Ab"));
}

/* Without the variable the codes are fonts 1 to 4 of PGSCF, as in grsyds.f, whatever
 * the font before them */
static void
check_own_codes (void)
{
  static const char codes[] = "nris";
  int start, number;

  for (start = 0; start <= 4; start++)
    for (number = 1; number <= 4; number++)
      {
        char text[20];

        snprintf (text, sizeof (text), "\\f%cAbgq", codes[number - 1]);
        /* 0 is a font that was chosen by its name */
        CHECK (same (start > 0 ? NULL : "Helvetica", start, text, NULL, number, "Abgq"));
        snprintf (text, sizeof (text), "\\fs\\fi\\f%cAbgq", codes[number - 1]);
        CHECK (same (start > 0 ? NULL : "Helvetica", start, text, NULL, number, "Abgq"));
      }
}

/* The capital letters of every font have the height of PGPLOT's. Those of a script
 * font can have swashes, and it is the lowest that has this height. */
static void
check_capitals (void)
{
  static const char *const letters[] = { "H", "E", "I" };
  int family, font, i;

  for (family = -1; family < N_FAMILIES; family++)
    for (font = 1; font <= 4; font++)
      {
        const char *value = family < 0 ? NULL : families[family].value;
        double least = 1.e30;

        for (i = 0; i < 3; i++)
          {
            const double height = drawn_height (value, font, letters[i]);

            least = MIN (least, height);
          }
        if (!is_height (least, LARGE_CAPITAL, LARGE_CAPITAL))
          {
            fprintf (stderr, "font %d of %s\n", font, value ? value : "(not set)");
            failures++;
          }
      }
}

/* Write a string, after which the family is one of psdriv.f's */
static int
family_after_text (const char *text, const char *family)
{
  cpgptxt (0.5, 0.5, 0., 0., text);
  return is_print_family (family);
}

/* A family that is chosen in text stays until the end of the page, if psdriv.f is
 * given the string */
static void
check_page (void)
{
  float length, vertical, xbox[4], ybox[4];
  int first;

  CHECK (open_with ("p.ps/CPS", "Times"));
  cpgpage ();
  cpgscf (2);

  /* it is not when a string is only measured */
  cpglen (1, "\\fCa", &length, &vertical);
  CHECK (length > 0.f);
  CHECK (is_print_family ("Times"));
  cpgqtxt (0.5, 0.5, 0., 0.5, "\\fCa", xbox, ybox);
  CHECK (is_print_family ("Times"));

  /* nor when it is one that grtext.f draws with PGPLOT's own fonts */
  CHECK (family_after_text ("\\fCa\\m5", "Times"));
  CHECK (family_after_text ("\\M5\\fCa", "Times"));
  CHECK (family_after_text ("\\fCa\\(2281)", "Times"));
  CHECK (family_after_text ("\\fCa\\fsb", "Times"));
  CHECK (family_after_text ("\\fCa\\fSb", "Times"));
  CHECK (is_style (ITALIC));

  CHECK (family_after_text ("\\fCa \\\\m \\gfs", "Courier"));
  CHECK (is_style (ITALIC));
  CHECK (font_number () == 2);
  CHECK (family_after_text ("a\\fRb", "Courier"));
  CHECK (is_style (ITALIC));
  cpgscf (3);
  CHECK (is_print_family ("Courier") && is_style (BOLD));
  cpgsave ();
  CHECK (family_after_text ("a\\fHb", "Helvetica"));
  cpgscf (1);
  cpgunsa ();
  CHECK (is_print_family ("Helvetica") && is_style (BOLD));

  cpgpage ();
  CHECK (is_print_family ("Times") && is_style (BOLD));
  CHECK (font_number () == 3);

  /* another size of page is another page */
  CHECK (family_after_text ("\\fCa", "Courier"));
  cpgpap (5., 1.);
  CHECK (is_print_family ("Times") && is_style (BOLD));

  /* another panel is not */
  cpgsubp (2, 1);
  cpgpage ();
  CHECK (family_after_text ("\\fCa", "Courier"));
  cpgpage ();
  CHECK (is_print_family ("Courier"));
  cpgpage ();
  CHECK (is_print_family ("Times"));
  cpgclos ();

  /* and each device has its own */
  CHECK (open_with ("p.ps/CPS", "Times"));
  cpgqid (&first);
  CHECK (family_after_text ("\\fCa", "Courier"));
  CHECK (open_with ("q.pdf/PDF", "Helvetica"));
  CHECK (is_print_family ("Helvetica"));
  cpgslct (first);
  CHECK (is_print_family ("Courier"));
  cpgend ();
}

/* The font is that of the number after it has been saved, after a string, and on
 * the next page, with its style */
static void
check_kept (const char *device, const char *value)
{
  const char *family = value ? "Courier" : "Times";
  int first;

  CHECK (open_with (device, value));
  cpgqid (&first);
  cpgpage ();
  cpgscf (3);
  cpgptxt (0.5, 0.5, 0., 0., "a \\fsb\\frc");
  CHECK (is_style (value ? CAIRO_FONT_SLANT_NORMAL : CAIRO_FONT_SLANT_ITALIC,
                   value ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL));
  CHECK (value ? is_print_family (family) : is_family (family));
  CHECK (font_number () == 3);

  cpgsave ();
  cpgscf (1);
  cpgsave ();
  cpgscf (4);
  cpgunsa ();
  CHECK (font_number () == 1);
  CHECK (value ? is_print_family (family) : is_family ("Arial"));
  CHECK (is_style (NORMAL));
  cpgpage ();
  CHECK (font_number () == 1);
  cpgunsa ();
  CHECK (font_number () == 3);
  CHECK (value ? is_print_family (family) && is_style (BOLD)
         : is_family (family) && is_style (ITALIC));

  cpgptxt (0.5, 0.5, 0., 0., "a");
  cpgpage ();
  CHECK (font_number () == 3);
  CHECK (value ? is_print_family (family) && is_style (BOLD)
         : is_family (family) && is_style (ITALIC));

  /* as in grsfnt.f */
  cpgscf (5);
  CHECK (font_number () == 1);
  cpgscf (2);
  cpgscf (0);
  CHECK (font_number () == 1);
  CHECK (value ? is_print_family (family) : is_family ("Arial"));

  /* each device has its own number */
  cpgscf (4);
  CHECK (cpgopen ("l.ps/CPS") > 0);
  CHECK (font_number () == 1);
  cpgslct (first);
  CHECK (font_number () == 4);
  cpgend ();
}

/* GIZA_FONT is the first font, and not one of those with a number */
static void
check_giza_font (void)
{
  setenv ("GIZA_FONT", "Times", 1);
  CHECK (open_with ("v.ps/CPS", NULL));
  cpgpage ();
  CHECK (is_family ("Times") && font_number () == 1);
  cpgsave ();
  cpgscf (3);
  cpgunsa ();
  CHECK (is_family ("Times") && is_style (NORMAL) && font_number () == 1);
  cpgscf (1);
  CHECK (is_family ("Arial"));
  cpgclos ();

  setenv ("GIZA_FONT", "Arial", 1);
  CHECK (open_with ("v.ps/CPS", "Courier"));
  cpgpage ();
  CHECK (is_family ("Arial") && font_number () == 1);
  cpgptxt (0.5, 0.5, 0., 0., "a\\fRb");
  CHECK (is_family ("Arial") && is_style (NORMAL));
  cpgpage ();
  CHECK (is_family ("Arial"));
  cpgscf (1);
  CHECK (is_print_family ("Courier") && is_style (NORMAL));
  cpgclos ();
  unsetenv ("GIZA_FONT");
}

/* The fonts that characters are borrowed from, in this order */
static const char *const lenders[] = {
  "Times", "Arial", "Symbol", "Standard Symbols PS", "Apple Symbols", "DejaVu Sans"
};

#define N_LENDERS (sizeof (lenders) / sizeof (lenders[0]))

/* Whether the current font has a character */
static int
has_character (const char *character)
{
  cairo_glyph_t *glyphs = NULL;
  int n = 0, has;

  cairo_save (Dev[id].context);
  cairo_identity_matrix (Dev[id].context);
  has = cairo_scaled_font_text_to_glyphs (cairo_get_scaled_font (Dev[id].context), 0., 0.,
                                          character, -1, &glyphs, &n, NULL, NULL, NULL)
    == CAIRO_STATUS_SUCCESS && n > 0 && glyphs[0].index != 0;
  cairo_glyph_free (glyphs);
  cairo_restore (Dev[id].context);
  return has;
}

/* The font in which a character is drawn that is written in font 1 to 4, with a value
 * for the variable */
enum { OWN_FONT, LENDER, NO_FONT };

static int
find_font (const char *device, const char *value, int font, const char *character,
           char *name, size_t size)
{
  size_t lender;
  int found = NO_FONT;

  CHECK (open_with (device, value));
  cpgscf (font);
  snprintf (name, size, "%s", current_family ());
  if (has_character (character))
    found = OWN_FONT;
  for (lender = 0; found == NO_FONT && lender < N_LENDERS; lender++)
    {
      snprintf (name, size, "%s", lenders[lender]);
      giza_set_font (name);
      if (has_character (character))
        found = LENDER;
    }
  cpgclos ();
  return found;
}

/* The height of the ink of a string as a part of that of a capital letter */
static double
part_of_capital (int png, const char *value, int font, const char *text)
{
  cairo_surface_t *image;
  const unsigned char *data;
  int x, y, stride, top = -1, bottom = -1;
  double inches;
  float xch, ych;

  if (!png)
    return drawn_height (value, font, text) / LARGE_CAPITAL;

  remove ("h.png");
  CHECK (open_with ("h.png/PNG", value));
  cpgpage ();
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., 10., 0., 10.);
  cpgsch (LARGE);
  select_font (value, font);
  cpgqcs (1, &xch, &ych);
  inches = Dev[id].page.units_per_inch;
  cpgptxt (2., 2.5, 0., 0., text);
  cpgclos ();

  image = cairo_image_surface_create_from_png ("h.png");
  CHECK (cairo_surface_status (image) == CAIRO_STATUS_SUCCESS);
  data = cairo_image_surface_get_data (image);
  stride = cairo_image_surface_get_stride (image);
  for (y = 0; data && y < cairo_image_surface_get_height (image); y++)
    for (x = 0; x < cairo_image_surface_get_width (image); x++)
      if (memcmp (data + y * stride + 4 * x, data, 3) != 0)
        {
          top = top < 0 ? y : top;
          bottom = y;
        }
  cairo_surface_destroy (image);
  CHECK (top >= 0);
  return (bottom - top + 1) / inches / (ych * 21. / 32.5);
}

/* The Greek letters and a nabla, as they are written and in UTF-8 */
#define N_SYMBOLS 49

static void
get_symbol (int i, char text[8], char character[4])
{
  static const char letters[] = "ABGDEZYHIKLMNCOPRSTUFXQWabgdezyhiklmncoprstufxqw";
  static const char greek[] =
    "\u0391\u0392\u0393\u0394\u0395\u0396\u0397\u0398\u0399\u039a\u039b\u039c"
    "\u039d\u039e\u039f\u03a0\u03a1\u03a3\u03a4\u03a5\u03a6\u03a7\u03a8\u03a9"
    "\u03b1\u03b2\u03b3\u03b4\u03b5\u03b6\u03b7\u03b8\u03b9\u03ba\u03bb\u03bc"
    "\u03bd\u03be\u03bf\u03c0\u03c1\u03c3\u03c4\u03c5\u03c6\u03c7\u03c8\u03c9";

  if (i < N_SYMBOLS - 1)
    {
      snprintf (text, 8, "\\g%c", letters[i]);
      snprintf (character, 4, "%.2s", greek + 2 * i);
    }
  else
    {
      snprintf (text, 8, "\\(0583)");
      snprintf (character, 4, "\u2207");
    }
}

/* Without the variable too, on any device with PGPLOT's pages, a character that the
 * font does not have is that of another font, and as high as with a print family */
static void
check_own_characters (void)
{
  int i, font, png;

  for (i = 0; i < N_SYMBOLS; i++)
    {
      char text[8], character[4], name[80];
      double usual;

      get_symbol (i, text, character);
      if (find_font ("c.ps/CPS", "Times", 1, character, name, sizeof (name)) == NO_FONT)
        {
          fprintf (stderr, "no font to borrow from has %s\n", character);
          continue;
        }
      usual = part_of_capital (0, "Times", 1, text);
      for (png = 0; png < 2; png++)
        for (font = 1; font <= 4; font++)
          {
            const int found = find_font (png ? "c.png/PNG" : "c.ps/CPS", NULL, font,
                                         character, name, sizeof (name));
            double height;

            CHECK (found != NO_FONT);
            /* a font's own Greek letters can have another shape */
            if (found != LENDER)
              continue;
            write_on_png (png);
            CHECK (same (NULL, font, text, name, 0, text));
            height = part_of_capital (png, NULL, font, text);
            /* it can be too large by the size of some points or pixels */
            if (height < 0.85 * usual - 0.01 || height > 1.25 * usual + 0.02)
              {
                fprintf (stderr, "%s in font %d on %s is %g of a capital, not %g\n",
                         character, font, written.device, height, usual);
                failures++;
              }
          }
    }
  write_on_png (0);
}

/* A centered dot is the font's own one of Latin-1, if it does not have that of
 * mathematics, and is not borrowed */
static void
check_centered_dot (void)
{
  static const char *const values[] = { NULL, "Arial", "Times", "Courier", "Helvetica" };
  size_t i;
  int font, tested = 0;

  for (i = 0; i < sizeof (values) / sizeof (values[0]); i++)
    for (font = 1; font <= 4; font++)
      {
        CHECK (open_with ("d.ps/CPS", values[i]));
        cpgscf (font);
        if (!has_character ("\u22c5") && has_character ("\u00b7"))
          {
            float length, own_length, vertical;

            cpglen (1, "3\\.5", &length, &vertical);
            cpglen (1, "3\u00b75", &own_length, &vertical);
            if (fabsf (length - own_length) > 1.e-4f)
              {
                fprintf (stderr, "3\\.5 in %s is %g inches long, not %g\n",
                         current_family (), length, own_length);
                failures++;
              }
            tested++;
          }
        cpgclos ();
      }
  if (!tested)
    fprintf (stderr, "every font has a dot of mathematics\n");
}

/* A string with borrowed characters leaves the font and its number as they were, and
 * is measured as it is drawn */
static void
check_after_borrowed (const char *device, const char *value)
{
  const char *text = "a\\ga\\(583)\\u\\gW\\db\\fi\\gb";
  static const char *const parts[] = {
    "a", "\\ga", "\\(583)", "\\u\\gW\\d", "b", "\\fi\\gb"
  };
  int font, i;

  for (font = 1; font <= 4; font++)
    {
      cairo_matrix_t before, after;
      giza_font_t *first;
      float length, again, part, sum = 0.f, vertical, xbox[4], ybox[4];

      CHECK (open_with (device, value));
      cpgpage ();
      cpgsch (3.);
      cpgscf (font);
      first = Dev[id].Font;
      cairo_get_font_matrix (Dev[id].context, &before);

      cpglen (1, text, &length, &vertical);
      for (i = 0; i < 6; i++)
        {
          cpglen (1, parts[i], &part, &vertical);
          sum += part;
        }
      CHECK (length > 0.f && fabs (length - sum) < 1.e-3);
      cpgqtxt (0.1, 0.5, 0., 0., text, xbox, ybox);
      CHECK (Dev[id].Font == first && font_number () == font);
      cpgptxt (0.1, 0.5, 0., 0., text);
      CHECK (Dev[id].Font == first && font_number () == font);
      cpgptxt (0.1, 0.5, 0., 0., "\\ga");
      CHECK (Dev[id].Font == first && font_number () == font);

      cpglen (1, text, &again, &vertical);
      CHECK (fabs (length - again) < 1.e-5);
      cpgsch (3.);
      cairo_get_font_matrix (Dev[id].context, &after);
      CHECK (fabs (after.xx - before.xx) < 1.e-6 && fabs (after.yy - before.yy) < 1.e-6);
      cpgclos ();
    }
}

/* The box of PGQTXT is as high as the ink, and a margin of 4 units above and below. The
 * strings with a nabla are left out if no font has one. */
static void
check_borrowed_box (const char *value)
{
  static const char *const strings[] = { "\\gQ\\gb", "\\(583)", "x\\d\\(583)\\u" };
  char name[80];
  const int n = find_font ("q.ps/VCPS", value, 1, "\u2207", name, sizeof (name)) != NO_FONT
                ? 3 : 1;
  int font, i;

  if (n < 3)
    fprintf (stderr, "no box of a nabla was measured, as no font has one\n");
  for (font = 1; font <= 4; font++)
    for (i = 0; i < n; i++)
      {
        float xbox[4], ybox[4];
        double height;

        CHECK (open_with ("q.ps/VCPS", value));
        cpgpage ();
        cpgsvp (0., 1., 0., 1.);
        cpgswin (0., 7.8 * 72., 0., 10.5 * 72.);
        cpgsch (LARGE);
        cpgscf (font);
        cpgqtxt (100., 300., 0., 0., strings[i], xbox, ybox);
        cpgclos ();
        height = ybox[1] - ybox[0] - 2. * 4. / 21. * LARGE_CAPITAL;
        CHECK (is_height (drawn_height (value, font, strings[i]), height, height));
      }
}

/* In Giza's own style nothing is borrowed: Greek letters and a nabla are what Cairo
 * draws for them in the font, even if it does not have them. Font 3 is left out, as it
 * becomes upright there when text is measured. */
static void
check_giza_characters (void)
{
  int png, font;

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  for (png = 0; png < 2; png++)
    for (font = 1; font <= 4; font += font == 2 ? 2 : 1)
      {
        page_t page[2];
        int plain;

        write_on_png (png);
        for (plain = 0; plain < 2; plain++)
          {
            char all[8 * N_SYMBOLS] = "";
            double x = 1., y = 5.;
            int i, trans;

            remove (written.file);
            CHECK (open_with (written.device, NULL));
            cpgpage ();
            cpgsvp (0., 1., 0., 1.);
            cpgswin (0., 10., 0., 10.);
            cpgscf (font);
            /* so that there is a page for what is drawn with Cairo */
            cpgpt1 (9., 9., 2);
            trans = _giza_get_trans ();
            cairo_save (Dev[id].context);
            _giza_set_trans (GIZA_TRANS_WORLD);
            cairo_user_to_device (Dev[id].context, &x, &y);
            _giza_set_trans (GIZA_TRANS_IDEN);
            cairo_move_to (Dev[id].context, x, y);
            for (i = 0; i < N_SYMBOLS; i++)
              {
                char text[8], character[4];

                get_symbol (i, text, character);
                strcat (all, text);
                if (plain)
                  _giza_ink_text (character);
              }
            cairo_restore (Dev[id].context);
            _giza_set_trans (trans);
            if (!plain)
              cpgptxt (1., 5., 0., 0., all);
            page[plain] = close_page (written.file);
          }
        if (!same_bytes (page[0], page[1]))
          {
            fprintf (stderr, "%s: font %d is not as Cairo draws it in Giza's own style\n",
                     written.device, font);
            failures++;
          }
        free (page[0].bytes);
        free (page[1].bytes);
      }
  write_on_png (0);
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
}

/* A font without capital letters that is borrowed from has the size in points of the
 * font that needs it, and not of those that were tried before it. This is for a
 * process in which Symbol stands for a font of pictures. */
static int
check_pictures (void)
{
  const char *airplane = "\u2708";
  static const struct { const char *value; int font; } from[] = {
    { "Courier", 1 }, { "Helvetica", 1 }, { "Times", 1 }, { NULL, 1 }, { NULL, 2 }, { NULL, 4 }
  };
  size_t i, checked = 0;
  int pictures;

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  CHECK (open_with ("w.ps/CPS", NULL));
  giza_set_font ("Symbol");
  pictures = has_character (airplane) && !has_character ("H") && !has_character ("E")
    && !has_character ("I") && !has_character ("\u0397");
  cpgclos ();

  for (i = 0; pictures && i < sizeof (from) / sizeof (from[0]); i++)
    {
      char name[80], names[100];

      if (find_font ("w.ps/CPS", from[i].value, from[i].font, airplane, name, sizeof (name))
          != LENDER || strcmp (name, "Symbol") != 0)
        continue;
      checked++;
      CHECK (open_with ("w.ps/CPS", from[i].value));
      cpgscf (from[i].font);
      snprintf (names, sizeof (names), "%s,Symbol", current_family ());
      cpgclos ();
      CHECK (same (from[i].value, from[i].font, airplane, names, 0, airplane));
    }
  if (checked == 0)
    fprintf (stderr, "no font without capital letters was borrowed from\n");
  return failures != 0;
}

/* Run check_pictures with a configuration of fontconfig in which Symbol is a font of
 * pictures. If Cairo does not use fontconfig, or there is no such font, it finds that
 * it has nothing to check. */
static void
run_check_pictures (const char *program)
{
  const char *usual = getenv ("FONTCONFIG_FILE");
  char path[PATH_MAX];
  int status = -1;
  pid_t child;
  FILE *config;

  mkdir ("config", 0777);
  mkdir ("config/fontconfig", 0777);
  config = fopen ("config/fontconfig/fonts.conf", "w");
  CHECK (config != NULL);
  if (!config || !getcwd (path, sizeof (path) - 40))
    return;
  fprintf (config, "<?xml version=\"1.0\"?>\n"
           "<!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\">\n<fontconfig>\n");
  if (usual)
    fprintf (config, "<include>%s</include>\n", usual);
  fprintf (config, "<match target=\"pattern\">\n"
           "<test name=\"family\" compare=\"eq\"><string>Symbol</string></test>\n"
           "<edit name=\"family\" mode=\"assign\" binding=\"strong\">"
           "<string>Zapf Dingbats</string><string>D050000L</string></edit>\n"
           "</match>\n</fontconfig>\n");
  fclose (config);

  strcat (path, "/config");
  child = fork ();
  if (child == 0)
    {
      setenv ("XDG_CONFIG_HOME", path, 1);
      if (usual)
        {
          strcat (path, "/fontconfig/fonts.conf");
          setenv ("FONTCONFIG_FILE", path, 1);
        }
      execl (program, program, "pictures", (char *) NULL);
      _exit (127);
    }
  CHECK (child > 0 && waitpid (child, &status, 0) == child);
  CHECK (WIFEXITED (status) && WEXITSTATUS (status) == 0);
}

/* Fonts that need not have capital letters are as large as the others */
static void
check_symbol_fonts (void)
{
  static const char *const names[] = {
    "Symbol", "Standard Symbols PS", "Apple Symbols", "Zapf Dingbats", "ITC Zapf Dingbats",
    "D050000L"
  };
  size_t i;

  for (i = 0; i < sizeof (names) / sizeof (names[0]); i++)
    {
      cairo_matrix_t before, after;
      int latin, greek;

      CHECK (open_with ("y.ps/CPS", NULL));
      cairo_get_font_matrix (Dev[id].context, &before);
      giza_set_font (names[i]);
      cairo_get_font_matrix (Dev[id].context, &after);
      latin = has_character ("H") || has_character ("E") || has_character ("I");
      greek = has_character ("\u0397");

      /* there is no height to go by, so the size in points stays */
      if (!latin && !greek)
        CHECK (fabs (after.xx - before.xx) < 1.e-6);
      cpgsch (2.);
      cairo_get_font_matrix (Dev[id].context, &after);
      if (!latin && !greek)
        CHECK (fabs (after.xx - 2. * before.xx) < 1.e-6);
      cpgsch (1.);

      /* also after characters were borrowed */
      cpgptxt (0.5, 0.5, 0., 0., "\\ga\\gW\\(583)\u2708");
      cpgsch (1.);
      cairo_get_font_matrix (Dev[id].context, &after);
      if (!latin && !greek)
        CHECK (fabs (after.xx - before.xx) < 1.e-6);

      /* and after another font was used between PGSAVE and PGUNSA */
      cpgsave ();
      giza_set_font ("Courier");
      cpgunsa ();
      cairo_get_font_matrix (Dev[id].context, &after);
      if (!latin && !greek)
        CHECK (fabs (after.xx - before.xx) < 1.e-6);

      cpgscf (1);
      cairo_get_font_matrix (Dev[id].context, &after);
      CHECK (fabs (after.xx - before.xx) < 1.e-6);
      cpgclos ();

      if (!latin && greek)
        CHECK (is_height (drawn_height (names[i], 0, "\\gY"), LARGE_CAPITAL, LARGE_CAPITAL));
    }
}

/* A nabla is about as high as a capital letter in all families, though most do not
 * have one. The nablas of common fonts are from 0.87 to 1.22 times as high. */
static void
check_borrowed_height (void)
{
  char name[80];
  int i, checked = 0;

  for (i = 0; i < N_FAMILIES; i++)
    {
      const int found = find_font ("c.ps/CPS", families[i].value, 1, "\u2207", name,
                                   sizeof (name)) != NO_FONT;

      checked += found;
      if (found && !is_height (drawn_height (families[i].value, 1, "\\(583)"),
                               0.85 * LARGE_CAPITAL, 1.25 * LARGE_CAPITAL))
        {
          fprintf (stderr, "nabla in %s\n", families[i].value);
          failures++;
        }
    }
  if (checked == 0)
    fprintf (stderr, "no nabla was measured, as no font has one\n");
}

/* A character that a family does not have comes from the first of some other fonts
 * that does, and what follows is in the family again */
static void
check_characters (void)
{
  static const struct
  {
    const char *text, *character;
  } characters[] = {
    { "\\ga", "\u03b1" }, { "\\gW", "\u03a9" }, { "\\x", "\u00d7" }, { "\\A", "\u00c5" },
    { "\u00b1", "\u00b1" }, { "\\(2233)", "\u00b1" }, { "\\(583)", "\u2207" }
  };
  int i, checked = 0;
  size_t c;

  for (i = 0; i < N_FAMILIES; i++)
    for (c = 0; c < sizeof (characters) / sizeof (characters[0]); c++)
      {
        const char *value = families[i].value;
        const char *text = characters[c].text;
        char with_letters[40], font[80];

        if (find_font ("c.ps/CPS", value, 1, characters[c].character, font, sizeof (font))
            == NO_FONT)
          continue;
        checked++;
        CHECK (same (value, 1, text, font, 0, text));

        /* its size is that of the string, even in a superscript */
        snprintf (with_letters, sizeof (with_letters), "b\\u%s\\db", text);
        {
          page_t before = write_page (value, 1, "b");
          page_t all = write_page (value, 1, with_letters);
          page_t one = write_page (font, 0, text);

          CHECK (fabs (all.length - 2. * before.length - 0.75 * one.length) < 1.e-3);
          free (before.bytes);
          free (all.bytes);
          free (one.bytes);
        }
      }
  CHECK (checked > 0);
}

/* Text in any family, there or not, is text in the file, and nothing fails */
static void
check_text (void)
{
  int i;

  for (i = 0; i < N_FAMILIES; i++)
    {
      page_t page = write_page (families[i].value, 1, "Galaxy \\ga \\fC1950.0");

      CHECK (page.length > 0.f);
      CHECK (count (page.bytes, "%%BeginResource: font") + count (page.bytes, "/FontType") >= 1);
      free (page.bytes);
    }

  CHECK (open_with ("z.pdf/PDF", "Zapf"));
  cpgenv (0., 1., 0., 1., 0, 0);
  cpglab ("x", "y", "Galaxy");
  CHECK (cairo_status (Dev[id].context) == CAIRO_STATUS_SUCCESS);
  cpgclos ();
}

int
main (int argc, char **argv)
{
  char program[PATH_MAX];
  static const char *const variables[] = {
    "GIZA_FONT", "PGPLOT_PS_FONT", "PGPLOT_PS_WIDTH", "PGPLOT_PS_HEIGHT",
    "PGPLOT_PS_HOFFSET", "PGPLOT_PS_VOFFSET", "PGPLOT_PS_BBOX", "PGPLOT_BACKGROUND",
    "PGPLOT_FOREGROUND"
  };
  size_t i;

  for (i = 0; i < sizeof (variables) / sizeof (variables[0]); i++)
    unsetenv (variables[i]);

  if (argc > 1 && strcmp (argv[1], "pictures") == 0)
    return check_pictures ();

  CHECK (realpath (argv[0], program) != NULL);
  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  check_names ();
  check_full_names ();
  check_installed ();
  check_styles ();
  check_codes ();
  check_own_codes ();
  check_capitals ();
  check_page ();
  check_kept ("k.ps/CPS", NULL);
  check_kept ("k.ps/CPS", "Courier");
  check_kept ("k.png/PNG", NULL);
  check_giza_font ();
  check_characters ();
  check_symbol_fonts ();
  check_borrowed_height ();
  check_own_characters ();
  check_centered_dot ();
  check_after_borrowed ("a.ps/CPS", NULL);
  check_after_borrowed ("a.png/PNG", NULL);
  check_after_borrowed ("a.ps/CPS", "Zapf");
  check_borrowed_box (NULL);
  check_borrowed_box ("Zapf");
  run_check_pictures (program);
  check_text ();
  check_giza_style ();
  check_giza_characters ();
  return failures != 0;
}
