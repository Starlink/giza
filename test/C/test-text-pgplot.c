/* giza - a scientific plotting library built on cairo
 *
 * Text on PGPLOT's pages, which is read by the rules of grsyds.f, and the
 * strings that are made for it.
 *
 * Something is drawn on a page of its own, and the file and the lengths that
 * PGPLOT's routines return are compared with those of something equal: another
 * string, or characters whose places the test calculates with Cairo itself.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-drawing-private.h"
#include "giza-set-font-private.h"
#include "giza-text-private.h"
#include "giza-transforms-private.h"
#include "giza-drivers-private.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <giza.h>
#include <math.h>
#include <stdint.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-text-pgplot.dir"

/* Where a string starts, in world coordinates of 0 to 10 */
#define X 1.f
#define Y 5.f

#define CHARACTER_SIZE 3.f

/* U+2212, which is longer than the hyphen of most fonts */
#define MINUS "\u2212"

/* The font is the one that strings are compared in on the device */
static const struct
{
  const char *device, *file;
  int font;
} devices[] = {
  { "a.svg/SVG", "a.svg", 1 },
  { "a.ps/CPS", "a.ps", 2 },
  { "a.png/PNG", "a.png", 4 },
};

#define SVG 0
#define PS 1
#define PNG 2
#define N_DEVICES 3

/* What is put on a page */
typedef void (*draw_t) (const char *text);

typedef struct
{
  float length;           /* PGLEN, in inches */
  float xbox[4], ybox[4]; /* PGQTXT */
  char *bytes;            /* the file, without dates and the numbers of surfaces */
  size_t size;
} page_t;

/* The size in bytes of the UTF-8 character at the start of a string */
static int
utf8_size (const char *text)
{
  const unsigned char c = (unsigned char) *text;

  return c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
}

/* What there is to do for a character in the font that it is drawn in */
static double
show_character (const char *character)
{
  _giza_ink_text (character);
  return 0.;
}

static double
get_advance (const char *character)
{
  cairo_text_extents_t extents;

  cairo_text_extents (Dev[id].context, character, &extents);
  return extents.x_advance;
}

/* Do it for each character of a string by itself, and add up the results. A character
 * that the font does not have is in the font that the library borrows it from, which
 * test-ps-font checks. */
static double
each_character (const char *text, double (*action) (const char *character))
{
  double sum = 0.;

  for (; *text; text += utf8_size (text))
    {
      char one[5] = "";
      giza_saved_font_t own;
      int borrowed;

      memcpy (one, text, (size_t) utf8_size (text));
      borrowed = _giza_borrow_font (one, &own);
      sum += action (one);
      if (borrowed)
        _giza_return_font (&own);
    }
  return sum;
}

/* The advances of the characters by themselves, in units of the device */
static double
plain_length (const char *text)
{
  const int trans = _giza_get_trans ();
  double length;

  _giza_set_trans (GIZA_TRANS_IDEN);
  length = each_character (text, get_advance);
  _giza_set_trans (trans);
  return length;
}

static void
write_text (const char *text)
{
  cpgptxt (X, Y, 0., 0., text);
}

/* The characters as they are, with nothing of the library's reading of text */
static void
write_plain (const char *text)
{
  const int trans = _giza_get_trans ();
  double x = X, y = Y;

  cairo_save (Dev[id].context);
  _giza_expand_clipping ();
  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_user_to_device (Dev[id].context, &x, &y);
  _giza_set_trans (GIZA_TRANS_IDEN);
  cairo_move_to (Dev[id].context, x, y);
  each_character (text, show_character);
  cairo_restore (Dev[id].context);
  _giza_set_trans (trans);
}

/* Leave out the date of a PostScript file, and the numbers that Cairo gives to
 * surfaces in an SVG file, which count on through the program. The list of what is drawn
 * at the end of an SVG file is left out too: it has the places with all of their digits. */
static void
normalize (page_t *page)
{
  static const char *numbered[] = { "surface", "source-" };
  const char *in = page->bytes, *end = in + page->size;
  char *out = page->bytes;
  size_t i;

  while (in < end)
    {
      if (strncmp (in, "%%CreationDate", 14) == 0)
        while (in < end && *in != '\n')
          in++;
      if (strncmp (in, "<metadata><giza:drawing", 23) == 0)
        while (in < end && *in != '\n')
          in++;
      for (i = 0; i < 2; i++)
        if (strncmp (in, numbered[i], strlen (numbered[i])) == 0)
          {
            memmove (out, in, strlen (numbered[i]));
            out += strlen (numbered[i]);
            in += strlen (numbered[i]);
            while (*in >= '0' && *in <= '9')
              in++;
          }
      if (in < end)
        *out++ = *in++;
    }
  page->size = (size_t) (out - page->bytes);
}

static int
open_page (const char *device, int font)
{
  if (cpgopen (device) <= 0)
    return 0;
  cpgpage ();
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., 10., 0., 10.);
  cpgsch (CHARACTER_SIZE);
  cpgscf (font);
  return 1;
}

static page_t
close_page (const char *file)
{
  page_t page = { 0 };
  struct stat info;

  cpgclos ();
  page.bytes = slurp (file);
  CHECK (page.bytes != NULL && stat (file, &info) == 0);
  if (page.bytes)
    {
      page.size = (size_t) info.st_size;
      normalize (&page);
    }
  return page;
}

static page_t
draw (int device, int font, draw_t write, const char *text)
{
  page_t page = { 0 };
  float length, vertical, xbox[4], ybox[4];

  remove (devices[device].file);
  CHECK (open_page (devices[device].device, font));

  if (write == write_plain)
    length = (float) (plain_length (text) / Dev[id].page.units_per_inch);
  else
    cpglen (1, text, &length, &vertical);
  cpgqtxt (X, Y, 0., 0., text, xbox, ybox);

  /* so that there is a page even if nothing is written */
  cpgpt1 (9., 9., 2);
  write (text);

  page = close_page (devices[device].file);
  page.length = length;
  memcpy (page.xbox, xbox, sizeof (xbox));
  memcpy (page.ybox, ybox, sizeof (ybox));
  return page;
}

static int
same_file (page_t a, page_t b)
{
  return a.bytes && b.bytes && a.size > 0 && a.size == b.size
    && memcmp (a.bytes, b.bytes, a.size) == 0;
}

static int
same_box (page_t a, page_t b)
{
  int i;

  for (i = 0; i < 4; i++)
    if (fabs (a.xbox[i] - b.xbox[i]) > 1.e-4 || fabs (a.ybox[i] - b.ybox[i]) > 1.e-4)
      return 0;
  return 1;
}

/* Whether a string is drawn, and measured, as another is that is written in
 * some way. If it is not, say what differs. */
static int
compare (const char *text, draw_t write, const char *other)
{
  int device, same = 1;

  for (device = 0; device < N_DEVICES; device++)
    {
      page_t a = draw (device, devices[device].font, write_text, text);
      page_t b = draw (device, devices[device].font, write, other);
      const char *difference =
        !same_file (a, b) ? "file" : fabs (a.length - b.length) > 1.e-4 ? "length"
        : write == write_text && !same_box (a, b) ? "box" : NULL;

      if (difference)
        fprintf (stderr, "'%s' and '%s' have not the same %s: %s\n",
                 text, other, difference, devices[device].device);
      same = same && !difference;
      free (a.bytes);
      free (b.bytes);
    }
  return same;
}

#define SAME(a, b) CHECK (compare (a, write_text, b))

/* The first string is the characters of the second, and nothing else */
#define PLAIN(a, b) CHECK (compare (a, write_plain, b))

/* The drawing of two strings is not the same, and if lengths is set neither is their
 * length. That can depend on the font for different characters. */
static void
different (const char *a, const char *b, int lengths)
{
  int device;

  for (device = 0; device < N_DEVICES; device++)
    {
      page_t first = draw (device, 1, write_text, a);
      page_t second = draw (device, 1, write_text, b);

      CHECK (first.bytes && second.bytes && !same_file (first, second));
      CHECK (!lengths || fabs (first.length - second.length) > 0.01);
      free (first.bytes);
      free (second.bytes);
    }
}

/* What is markup to Giza but not to PGPLOT */
static void
check_plain (void)
{
  PLAIN ("m31_smooth_v2.sdf", "m31_smooth_v2.sdf");
  PLAIN ("W/m^2 {raw} 5$ ~a%b@c", "W/m^2 {raw} 5$ ~a%b@c");
  PLAIN ("__ ^^ }{ _{ab} ^{cd}", "__ ^^ }{ _{ab} ^{cd}");
  PLAIN ("\\\\alpha \\\\sum \\\\int", "\\alpha \\sum \\int");
  PLAIN ("\\alpha \\sum \\int \\pi", "\\alpha \\sum \\int \\pi");
  PLAIN ("\\times \\odot \\Sun \\rm", "\\times \\odot \\Sun \\rm");
}

/* The escape sequences, in the order of grsyds.f */
static void
check_escapes (void)
{
  /* one backslash, and what follows is not read with it */
  PLAIN ("C:\\\\dir", "C:\\dir");
  PLAIN ("\\\\\\\\u", "\\\\u");
  SAME ("a\\\\\\ub\\d", "a\\m92\\ub\\d");

  /* up, down and backspace, in either case */
  different ("10\\u-19\\d", "10-19", 1);
  different ("x\\d1\\u", "x1", 1);
  SAME ("10\\U-19\\D", "10\\u-19\\d");
  SAME ("o\\B/", "o\\b/");

  /* one case only */
  PLAIN ("\\A", "\u00c5");
  PLAIN ("\\x", "\u00d7");
  PLAIN ("3\\x4 \\A", "3\u00d74 \u00c5");
  SAME ("3\\.5", "3\u22c55");
  different ("3\\.5", "3.5", 0);
  PLAIN ("\\a\\X", "\\a\\X");

  /* Hershey symbols, of any number of digits */
  PLAIN ("\\(2001)\\(501)", "AA");
  PLAIN ("\\(002001)2", "A2");
  SAME ("\\(2001x\\(2001", "AxA");
  SAME ("\\(2001 )", "A )");
  SAME ("a\\()b\\(", "ab");
  SAME ("a\\(99999999999999999999)b", "ab");
  SAME ("\\(2281)", "\u2609");
  /* those that a character or an escape sequence stands for too */
  SAME ("\\(804)\\(590)\\(2235)\\(2078)a\\(2199)b", "\\\\_\\x\\Aa b");
  SAME ("\\(841)\\(845)\\(0840)\\(850)\\(907)", "\\m0\\m2\\m4\\m17\\m27");

  /* graph markers, of up to two digits, where 32 and above are characters */
  SAME ("\\M4\\m04", "\\m4\\m4");
  SAME ("a\\mb\\m", "a\\m0b\\m0");
  different ("\\m27", "\\m2", 1);
  PLAIN ("\\m65\\m956\\m94\\m99a\\m32b", "A_6^ca b");

  /* fonts, where anything but n, r, i and s gives n */
  SAME ("\\FNa\\FRb\\FIc\\FSd", "\\fna\\frb\\fic\\fsd");
  SAME ("\\fzA\\fsB\\fbC\\fs\\f\\D", "\\fnA\\fsB\\fnC\\fs\\fnD");
  SAME ("a\\f", "a");
  /* any number of times */
  SAME ("\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn"
        "\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\fr\\fn\\frA", "\\frA");

  /* Greek letters, where anything else gives character 255 */
  PLAIN ("\\gA\\gB\\gG\\gD\\gE\\gZ\\gY\\gH\\gI\\gK\\gL\\gM\\gN\\gC\\gO\\gP\\gR\\gS\\gT\\gU\\gF\\gX\\gQ\\gW",
         "\u0391\u0392\u0393\u0394\u0395\u0396\u0397\u0398\u0399\u039a\u039b\u039c"
         "\u039d\u039e\u039f\u03a0\u03a1\u03a3\u03a4\u03a5\u03a6\u03a7\u03a8\u03a9");
  PLAIN ("\\Ga\\Gb\\Gg\\Gd\\Ge\\Gz\\Gy\\Gh\\Gi\\Gk\\Gl\\Gm\\Gn\\Gc\\Go\\Gp\\Gr\\Gs\\Gt\\Gu\\Gf\\Gx\\Gq\\Gw",
         "\u03b1\u03b2\u03b3\u03b4\u03b5\u03b6\u03b7\u03b8\u03b9\u03ba\u03bb\u03bc"
         "\u03bd\u03be\u03bf\u03c0\u03c1\u03c3\u03c4\u03c5\u03c6\u03c7\u03c8\u03c9");
  PLAIN ("\\gja\\g", "\u00ffa\u00ff");

  /* a backslash that starts nothing is one */
  PLAIN ("\\", "\\");
  PLAIN ("a\\", "a\\");
  PLAIN ("\\ \\1\\_\\{\\-", "\\ \\1\\_\\{\\-");
}

/* Bytes that are not ASCII */
static void
check_bytes (void)
{
  char text[8], other[8];
  int byte;

  /* characters in UTF-8, and escape sequences beside them */
  PLAIN ("\u00e9 \u03b1\u20ac", "\u00e9 \u03b1\u20ac");
  PLAIN ("\u00e9\\x\u03b1\\\\\u20ac", "\u00e9\u00d7\u03b1\\\u20ac");
  different ("\u00e9\\u\u00e9\\d", "\u00e9\u00e9", 1);
  SAME ("\\f\u00e9a\\g\u03b1b", "\\fna\\g?b");

  /* the rest are characters of Latin-1, and there are none from 127 to 159. The
   * last string has the bytes of a character that Cairo refuses. */
  PLAIN ("\xe9t\xe9 5\xb5m", "\u00e9t\u00e9 5\u00b5m");
  PLAIN ("\xe9", "\u00e9");
  PLAIN ("a\x7f" "b\x80" "c\x9f" "d", "a b c d");
  PLAIN ("\xc3\\x\xe2\x82", "\u00c3\u00d7\u00e2 ");
  PLAIN ("\xc0\xaf\xf5", "\u00c0\u00af\u00f5");
  PLAIN ("\xef\xbf\xbe", "\u00ef\u00bf\u00be");

  /* 1 to 31 are the graph markers */
  for (byte = 1; byte < 32; byte++)
    {
      snprintf (text, sizeof (text), "a%cb", byte);
      snprintf (other, sizeof (other), "a\\m%02db", byte);
      SAME (text, other);
    }
}

/* The heuristic for minus signs. An ASCII hyphen is one before a number if nothing is directly
 * before it, or an operator, a bracket that opens, a blank, or \u or \d. */
static void
check_minus_signs (void)
{
  static const char *const signs[][2] = {
    { "-1 %/cm", MINUS "1 %/cm" },
    { "-30:15", MINUS "30:15" },
    { "-.5", MINUS ".5" },
    { "x = -1", "x = " MINUS "1" },
    { "(-3,-4)", "(" MINUS "3," MINUS "4)" },
    { "+/-5", "+/" MINUS "5" },
    { "km s\\u-1\\d", "km s\\u" MINUS "1\\d" },
    { "H\\d-1\\u", "H\\d" MINUS "1\\u" },
    { "x10\\u-5\\d", "x10\\u" MINUS "5\\d" },
    { "\\x10\\u-5\\d", "\\x10\\u" MINUS "5\\d" },
    /* the exponent of a number, also in another font */
    { "1.5E-3", "1.5E" MINUS "3" },
    { "2e-07", "2e" MINUS "07" },
    { "1.E-05", "1.E" MINUS "05" },
    { "2\\fre\\fn-7", "2\\fre\\fn" MINUS "7" },
    /* after an escape sequence that draws nothing it is what comes before that */
    { "=\\fi-1", "=\\fi" MINUS "1" },
    { "=\\b-1", "=\\b" MINUS "1" },
    { "=\\(9999)-1", "=" MINUS "1" },
    /* operators and arrows as escape sequences, symbols, UTF-8 and Latin-1 */
    { "\\x-1", "\\x" MINUS "1" },
    { "\\.-1", "\\." MINUS "1" },
    { "\\(2233)-1", "\\(2233)" MINUS "1" },
    { "\u00b1-1", "\u00b1" MINUS "1" },
    { "\u00d7-1", "\u00d7" MINUS "1" },
    { "\u00f7-1", "\u00f7" MINUS "1" },
    { "\u2190-1", "\u2190" MINUS "1" },
    { "\u22ff-1", "\u22ff" MINUS "1" },
    { "\xb1-1", "\u00b1" MINUS "1" },
    { "\\\\-1", "\\\\" MINUS "1" },
    { "\\-1", "\\" MINUS "1" },
    /* only the first one */
    { "-1-2", MINUS "1-2" },
    { "-10--5", MINUS "10--5" },
    /* beside bytes that are not a whole character in UTF-8, of which 0x88 and 0x92 are blanks */
    { "-1\xe2", MINUS "1\u00e2" },
    { "\xe2\x88-1", "\u00e2 " MINUS "1" },
    { "\x92-1", " " MINUS "1" },
    /* a minus sign that a program writes itself */
    { "\\(2231)5", MINUS "5" },
    { "\\(1231)5 " MINUS "x a" MINUS "5", MINUS "5 " MINUS "x a" MINUS "5" },
    /* a character that not every font has, before a hyphen */
    { "\u2013-1", "\u2013\\m451" },
    { "\u218f-1", "\u218f\\m451" },
    { "\u2300-1", "\u2300\\m451" }
  };
  static const char *const hyphens[][2] = {
    { "2026-12-31", "2026-12-31" },
    { "10-20", "10-20" },
    { "NGC-1068", "NGC-1068" },
    { "3C-273", "3C-273" },
    { "f(x)-1", "f(x)-1" },
    { "a--5", "a--5" },
    { "-", "-" },
    { "- 5", "- 5" },
    { "-x", "-x" },
    { "K-band", "K-band" },
    { "\\ga-1", "\u03b1-1" },
    { "a_-1", "a_-1" },
    { "x]-1", "x]-1" },
    { "x}-1", "x}-1" },
    { "3.-5", "3.-5" },
    { "p.-5", "p.-5" },
    { "-.x", "-.x" },
    { "\\A-1", "\u00c5-1" },
    { "\\g?-1", "\u00ff-1" },
    { "\\(2001)-1", "A-1" },
    { "\\(700)-1", "0-1" },
    { "\u00e9-1", "\u00e9-1" },
    { "\xe9-1", "\u00e9-1" },
    /* not an exponent */
    { "E-3", "E-3" },
    { "Ne-3", "Ne-3" },
    { "1ee-3", "1ee-3" },
    { ".e-3", ".e-3" },
    { "a.e-3", "a.e-3" },
    /* an exponent as Fortran writes it in double precision, which the rule does not know */
    { "1.2D-3", "1.2D-3" },
    /* the code of a hyphen, and one that belongs to an escape sequence */
    { "\\m451", "-1" },
    { "\\g-1", "\u00ff1" },
    /* at the ends of a string, and beside bytes that are not a whole character */
    { "5-", "5-" },
    { "-.", "-." },
    { "\\-", "\\-" },
    { "-\xe2", "-\u00e2" },
    { "-\xe2\x88", "-\u00e2 " },
    { "-.\xe2", "-.\u00e2" },
    { "\xe2-1", "\u00e2-1" },
    { "\xe2-", "\u00e2-" }
  };
  size_t i;

  for (i = 0; i < sizeof (signs) / sizeof (signs[0]); i++)
    SAME (signs[i][0], signs[i][1]);
  for (i = 0; i < sizeof (hyphens) / sizeof (hyphens[0]); i++)
    PLAIN (hyphens[i][0], hyphens[i][1]);

  /* with escape sequences that change how the next characters are drawn */
  SAME ("HD\\fr-1", "HD\\fr\\m451");
  SAME ("8\\b-1", "8\\b\\m451");
  SAME ("\\m2-1", "\\m2\\m451");
  SAME ("2\\ue-7\\d", "2\\ue\\m457\\d");
  SAME ("\\f-1", "\\fn1");
}

static void
write_centered (const char *text)
{
  cpgptxt (X, Y, 30., 0.5, text);
}

static void
write_at_side (const char *text)
{
  cpgsvp (0.2, 0.8, 0.2, 0.8);
  cpgmtxt ("T", 1., 0.5, 0.5, text);
  cpgmtxt ("RV", 1., 0.5, 1., text);
  cpglab (text, text, text);
}

/* Whether a string gives the same file when it is written in the same way */
static int
same_written (draw_t write, const char *a, const char *b)
{
  int device, same = 1;

  for (device = 0; device < N_DEVICES; device++)
    {
      page_t first = draw (device, 1, write, a);
      page_t second = draw (device, 1, write, b);

      same = same && same_file (first, second);
      free (first.bytes);
      free (second.bytes);
    }
  return same;
}

/* pgptxt.f, pgmtxt.f and pgqtxt.f leave out trailing blanks, and pglen.f does
 * not. The box of pgqtxt.f is that of what can be seen. */
static void
check_blanks (void)
{
  page_t text = draw (PS, 1, write_text, "H H");
  page_t trailing = draw (PS, 1, write_text, "H H  ");
  page_t leading = draw (PS, 1, write_text, "  H H");
  page_t blank = draw (PS, 1, write_text, "   ");
  page_t raised = draw (PS, 1, write_text, "H H\\u \\d");
  const float two = trailing.length - text.length; /* blanks, in inches */
  int i;

  CHECK (same_written (write_centered, "H H  ", "H H"));
  CHECK (same_written (write_at_side, "H H  ", "H H"));
  CHECK (!same_written (write_centered, "  H H", "H H"));
  CHECK (!same_written (write_at_side, "  H H", "H H"));
  CHECK (same_written (write_centered, "   ", ""));

  CHECK (two > 0.2);
  CHECK (fabs (leading.length - trailing.length) < 1.e-5);
  CHECK (fabs (blank.length - 1.5 * two) < 1.e-5);
  CHECK (raised.length > text.length);

  CHECK (same_box (trailing, text));
  CHECK (same_box (raised, text));
  for (i = 0; i < 4; i++)
    {
      /* world coordinates are 10 to the width of the page, 10.5 inches */
      CHECK (fabs (leading.xbox[i] - text.xbox[i] - two / 1.05) < 1.e-4);
      CHECK (fabs (leading.ybox[i] - text.ybox[i]) < 1.e-4);
      CHECK (fabs (blank.xbox[i] - X) < 1.e-4 && fabs (blank.ybox[i] - Y) < 1.e-4);
    }

  free (text.bytes);
  free (trailing.bytes);
  free (leading.bytes);
  free (blank.bytes);
  free (raised.bytes);
}

/* PGNUMB, whose results are those of pgnumb.f */
static void
check_numbers (void)
{
  static const struct
  {
    int mantissa, power, form;
    const char *pgplot, *giza;
  } numbers[] = {
    { 0, 5, 0, "0", "0" },
    { 12, 5, 0, "1.2\\x10\\u6\\d", "1.2\\times10^{6}" },
    { -12, 5, 0, "-1.2\\x10\\u6\\d", "-1.2\\times10^{6}" },
    { 1, 5, 0, "10\\u5\\d", "1\\times10^{5}" },
    { -1, -7, 0, "-10\\u-7\\d", "-1\\times10^{-7}" },
    { 1000, 1, 0, "10\\u4\\d", "1\\times10^{4}" },
    { 11, 5, 0, "1.1\\x10\\u6\\d", "1.1\\times10^{6}" },
    { 1, 4, 1, "10000", "10000" },
    { 1, 10, 1, "10\\u10\\d", "1\\times10^{10}" },
    { 5, 0, 2, "5", "5" },
    { 10, 0, 2, "10\\u1\\d", "1\\times10^{1}" },
    { 12, -3, 0, "0.012", "0.012" },
    { 12, -4, 0, "1.2\\x10\\u-3\\d", "1.2\\times10^{-3}" },
    { 314159, -5, 0, "3.14159", "3.14159" },
  };
  const size_t n = sizeof (numbers) / sizeof (numbers[0]);
  char buffer[40];
  int length, style;
  size_t i;

  /* with no device open the style is that of the next, and otherwise that of
   * the current device */
  for (style = 0; style < 4; style++)
    {
      const int next = style & 1 ? GIZA_PAGE_STYLE_GIZA : GIZA_PAGE_STYLE_PGPLOT;
      const int current = style & 2 ? GIZA_PAGE_STYLE_GIZA + GIZA_PAGE_STYLE_PGPLOT - next : next;

      giza_set_page_style (current);
      if (style & 2)
        CHECK (cpgopen ("n.ps/CPS") > 0);
      giza_set_page_style (next);
      for (i = 0; i < n; i++)
        {
          length = sizeof (buffer);
          cpgnumb (numbers[i].mantissa, numbers[i].power, numbers[i].form, buffer, &length);
          CHECK (strcmp (buffer, current == GIZA_PAGE_STYLE_PGPLOT ? numbers[i].pgplot
                                                                  : numbers[i].giza) == 0);
          CHECK (length == (int) strlen (buffer));
        }
      if (style & 2)
        cpgclos ();
    }
  giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT);

  /* the length includes the null character */
  length = 13;
  cpgnumb (12, 5, 0, buffer, &length);
  CHECK (strcmp (buffer, "1.2\\x10\\u6\\d") == 0 && length == 12);
  length = 12;
  cpgnumb (12, 5, 0, buffer, &length);
  CHECK (strcmp (buffer, "*") == 0 && length == 1);
}

/* The labels of an axis, against the same strings written one by one */
typedef struct
{
  const char *options;
  float first, last, interval;
  struct
  {
    float value;
    const char *text;
  } labels[11]; /* the last has no text */
} axis_t;

static const axis_t *axis;

static void
write_box (const char *text)
{
  (void) text;
  cpgsch (1.);
  cpgsvp (0.2, 0.8, 0.2, 0.8);
  cpgswin (axis->first, axis->last, axis->first, axis->last);
  cpgbox (axis->options, axis->interval, 0, axis->options, axis->interval, 0);
}

static void
write_box_labels (const char *text)
{
  int i, side;

  (void) text;
  cpgsch (1.);
  cpgsvp (0.2, 0.8, 0.2, 0.8);
  cpgswin (axis->first, axis->last, axis->first, axis->last);
  for (side = 0; side < 2; side++)
    for (i = 0; axis->labels[i].text; i++)
      {
        const float place = (axis->labels[i].value - axis->first) / (axis->last - axis->first);

        cpgmtxt (side ? "L" : "B", side ? 0.7 : 1.2, place, 0.5, axis->labels[i].text);
      }
}

/* pgbox.f */
static void
check_box (void)
{
  static const axis_t axes[] = {
    /* logarithms, as numbers and not as powers of 10 where those are short */
    { "NL", -4., 5., 0.,
      { { -4., "10\\u" MINUS "4\\d" }, { -3., "10\\u" MINUS "3\\d" }, { -2., "0.01" },
        { -1., "0.1" }, { 0., "1" }, { 1., "10" }, { 2., "100" }, { 3., "1000" },
        { 4., "10\\u4\\d" }, { 5., "10\\u5\\d" } } },
    { "NL2", -1., 2., 0.,
      { { -1., "10\\u" MINUS "1\\d" }, { 0., "1" }, { 1., "10\\u1\\d" }, { 2., "10\\u2\\d" } } },
    { "NL1", 3., 5., 0., { { 3., "1000" }, { 4., "10000" }, { 5., "100000" } } },
    /* the labels between them come with option S */
    { "NL", 5., 6., 0., { { 5., "10\\u5\\d" }, { 6., "10\\u6\\d" } } },
    { "NLS", 5., 6., 0.,
      { { 5., "10\\u5\\d" }, { 6., "10\\u6\\d" }, { 5.30103, "2\\x10\\u5\\d" },
        { 5.69897, "5\\x10\\u5\\d" } } },
    /* an interval is written with all its digits */
    { "N", 0., 1., 0.25,
      { { 0., "0" }, { 0.25, "0.25" }, { 0.5, "0.5" }, { 0.75, "0.75" }, { 1., "1" } } },
    { "N", 0., 5.e6, 1.25e6,
      { { 0., "0" }, { 1.25e6, "1.25\\x10\\u6\\d" }, { 2.5e6, "2.5\\x10\\u6\\d" },
        { 3.75e6, "3.75\\x10\\u6\\d" }, { 5.e6, "5\\x10\\u6\\d" } } },
    /* with more digits than an integer has if the interval is given five */
    { "N1", 2450000., 2450004., 2.,
      { { 2450000., "2450000" }, { 2450002., "2450002" }, { 2450004., "2450004" } } },
  };
  size_t i;

  for (i = 0; i < sizeof (axes) / sizeof (axes[0]); i++)
    {
      page_t box, labels;

      axis = &axes[i];
      box = draw (PNG, 1, write_box, "");
      labels = draw (PNG, 1, write_box_labels, "");
      if (!same_file (box, labels))
        fprintf (stderr, "axis %d: options %s\n", (int) i, axis->options);
      CHECK (same_file (box, labels));
      free (box.bytes);
      free (labels.bytes);
    }
}

static void
write_axis (const char *text)
{
  (void) text;
  cpgsch (1.);
  cpgaxis (axis->options, 1., 5., 9., 5., axis->first, axis->last, axis->interval, 0,
           0., 0., 0., 0.5, 0.);
}

static void
write_axis_labels (const char *text)
{
  int i;

  (void) text;
  cpgsch (1.);
  cpgaxis ("", 1., 5., 9., 5., axis->first, axis->last, axis->interval, 0,
           0., 0., 0., 0.5, 0.);
  for (i = 0; axis->labels[i].text; i++)
    cpgtick (1., 5., 9., 5., (axis->labels[i].value - axis->first) / (axis->last - axis->first),
             0., 0., 0.5, 0., axis->labels[i].text);
}

/* pgaxis.f and pgaxlg.f */
static void
check_axis (void)
{
  static const axis_t axes[] = {
    { "NL", 2., 6., 1.,
      { { 2., "100" }, { 3., "1000" }, { 4., "10\\u4\\d" }, { 5., "10\\u5\\d" },
        { 6., "10\\u6\\d" } } },
    { "NL", -5., -3., 1.,
      { { -5., "10\\u" MINUS "5\\d" }, { -4., "10\\u" MINUS "4\\d" },
        { -3., "10\\u" MINUS "3\\d" },
        { -4.69897, "2\\x10\\u" MINUS "5\\d" }, { -4.30103, "5\\x10\\u" MINUS "5\\d" },
        { -3.69897, "2\\x10\\u" MINUS "4\\d" }, { -3.30103, "5\\x10\\u" MINUS "4\\d" } } },
    { "N", 0., 1., 0.25,
      { { 0., "0" }, { 0.25, "0.25" }, { 0.5, "0.5" }, { 0.75, "0.75" }, { 1., "1" } } },
    { "N2", 0., 5., 2.5, { { 0., "0" }, { 2.5, "2.5" }, { 5., "5" } } },
  };
  size_t i;

  for (i = 0; i < sizeof (axes) / sizeof (axes[0]); i++)
    {
      page_t whole, labels;

      axis = &axes[i];
      whole = draw (PNG, 1, write_axis, "");
      labels = draw (PNG, 1, write_axis_labels, "");
      if (!same_file (whole, labels))
        fprintf (stderr, "axis %d: options %s\n", (int) i, axis->options);
      CHECK (same_file (whole, labels));
      free (whole.bytes);
      free (labels.bytes);
    }
}

static void
write_marker (const char *text)
{
  cpgpt1 (X, Y, (unsigned char) *text);
}

/* The first character, placed as grmker.f does: the center of its width at the
 * point, and its baseline 9 units of the grid below */
static void
write_around (const char *text)
{
  const char one[2] = { *text, '\0' };
  const double unit = CHARACTER_SIZE * MIN (Dev[id].width, Dev[id].height) / 40. / 32.5;
  double x = X, y = Y;

  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_user_to_device (Dev[id].context, &x, &y);
  _giza_set_trans (GIZA_TRANS_IDEN);
  cairo_move_to (Dev[id].context, x - 0.5 * plain_length (one), y + 9. * unit);
  _giza_ink_text (one);
}

/* A symbol of PGPT from 32 to 127 is a character, whatever it means in text */
static void
check_character_markers (void)
{
  static const int blanks[] = { 32, 127 };
  char text[2] = "";
  int device, i;

  for (device = 0; device < N_DEVICES; device++)
    for (text[0] = 33; text[0] < 127; text[0]++)
      {
        page_t marker = draw (device, 2, write_marker, text);
        page_t plain = draw (device, 2, write_around, text);

        if (!same_file (marker, plain))
          fprintf (stderr, "marker '%s'\n", text);
        CHECK (same_file (marker, plain));
        free (marker.bytes);
        free (plain.bytes);
      }

  for (i = 0; i < 2; i++)
    {
      page_t marker, nothing;

      text[0] = (char) blanks[i];
      marker = draw (PNG, 2, write_marker, text);
      nothing = draw (PNG, 2, write_text, "");
      CHECK (same_file (marker, nothing));
      free (marker.bytes);
      free (nothing.bytes);
    }
}

static void
write_numbered_marker (const char *number)
{
  cpgpt1 (X, Y, atoi (number));
}

/* A symbol by its number in a string, placed as grmker.f does: with 9 units of the grid
 * between the point and the baseline */
static void
write_numbered (const char *number)
{
  const double unit = CHARACTER_SIZE * MIN (Dev[id].width, Dev[id].height) / 40. / 32.5;
  char text[10];
  double x = X, y = Y;

  snprintf (text, sizeof (text), "\\(%04d)", atoi (number));
  _giza_set_trans (GIZA_TRANS_WORLD);
  cairo_user_to_device (Dev[id].context, &x, &y);
  y += 9. * unit;
  cairo_device_to_user (Dev[id].context, &x, &y);
  _giza_set_trans (GIZA_TRANS_IDEN);
  giza_ptext (x, y, 0., 0.5, text);
}

/* A symbol of PGPT above 127 is the one that has this number in text. There can be none. */
static void
check_numbered_markers (void)
{
  static const char *const numbers[] = { "2281", "2284", "583", "844" };
  page_t marker, other;
  int device, i;

  for (device = 0; device < N_DEVICES; device++)
    for (i = 0; i < 4; i++)
      {
        marker = draw (device, 2, write_numbered_marker, numbers[i]);
        other = draw (device, 2, write_numbered, numbers[i]);
        CHECK (same_file (marker, other));
        free (marker.bytes);
        free (other.bytes);
        other = draw (device, 2, write_marker, "A");
        CHECK (!same_file (marker, other));
        free (other.bytes);
      }

  catch_messages ();
  marker = draw (PNG, 2, write_numbered_marker, "130");
  free (caught_messages ());
  other = draw (PNG, 2, write_text, "");
  CHECK (same_file (marker, other));
  free (marker.bytes);
  free (other.bytes);
}

/* In a PDF file, a name is one piece of text: placed once, and shown once */
static void
check_one_piece (void)
{
  char *text;

  /* Cairo then does not compress the page */
  setenv ("CAIRO_DEBUG_PDF", "1", 1);
  CHECK (open_page ("p.pdf/PDF", 1));
  write_text ("m31_smooth_v2.sdf");
  cpgclos ();
  unsetenv ("CAIRO_DEBUG_PDF");

  text = slurp ("p.pdf");
  CHECK (count (text, " Tm\n") == 1);
  CHECK (count (text, "]TJ") + count (text, ">Tj") + count (text, ")Tj") == 1);
  free (text);
}

/* The length of a string in inches, on a page in Giza's own style */
static float
giza_length (const char *text)
{
  float length, vertical;

  cpglen (1, text, &length, &vertical);
  return length;
}

/* A page with a string and a line after it */
static page_t
text_and_line (const char *text)
{
  CHECK (open_page ("b.png/PNG", 1));
  write_text (text);
  cpgmove (X, Y - 2.f);
  cpgdraw (X + 5.f, Y - 1.f);
  return close_page ("b.png");
}

/* A page is the same with bytes that are not UTF-8 as with the characters that they stand
 * for, and what comes after the text is there */
static void
check_page_with_bytes (void)
{
  static const char *texts[][2] = {
    { "20\xb0" "C", "20\u00b0C" },
    { "\xe9", "\u00e9" },
    { "a\x80" "b \xc3", "a b \u00c3" },
    { "\xe2\x82 \u20ac", "\u00e2  \u20ac" },
  };
  page_t empty = text_and_line ("");
  size_t i;

  for (i = 0; i < sizeof (texts) / sizeof (texts[0]); i++)
    {
      page_t bytes = text_and_line (texts[i][0]);
      page_t characters = text_and_line (texts[i][1]);

      CHECK (same_file (bytes, characters));
      CHECK (!same_file (bytes, empty));
      free (bytes.bytes);
      free (characters.bytes);
    }
  free (empty.bytes);
}

/* In Giza's own style, markup is markup and escape sequences are Giza's */
static void
check_giza_style (void)
{
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  CHECK (open_page ("g.ps/CPS", 1));

  CHECK (giza_length ("m") > 0.1);
  CHECK (giza_length ("{m}") == giza_length ("m"));
  CHECK (giza_length ("m_{mm}") == giza_length ("m\\dmm\\u"));
  CHECK (giza_length ("m^m") == giza_length ("m\\um\\d"));
  CHECK (giza_length ("\\alpha") == giza_length ("\\ga"));
  CHECK (giza_length ("\\times") == giza_length ("\u00d7"));
  CHECK (fabs (giza_length ("\\x") - giza_length ("\\") - giza_length ("x")) < 1.e-5);
  CHECK (fabs (giza_length ("\\\\") - 2. * giza_length ("\\")) < 1.e-5);
  CHECK (fabs (giza_length ("m ") - giza_length ("m") - giza_length (" ")) < 1.e-5);
  /* a hyphen before a digit is as wide as one alone, which is never taken for a minus sign */
  CHECK (fabs (giza_length ("-1") - giza_length ("-") - giza_length ("1")) < 1.e-5);

  /* a character that is not that of a font, a marker or a Greek letter stays whole */
  CHECK (giza_length ("\\f\u00e9") == giza_length ("\u00e9"));
  CHECK (giza_length ("\\m\u20ac") == giza_length ("\u20ac"));
  CHECK (giza_length ("\\g\u00e9m") == giza_length ("\u00e9m"));
  CHECK (giza_length ("\\g\xe9m") == giza_length ("\u00e9m"));

  cpgclos ();
  check_page_with_bytes ();
  giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT);
}

int
main (void)
{
  unsetenv ("GIZA_FONT");
  unsetenv ("PGPLOT_PS_FONT");
  unsetenv ("PGPLOT_PS_WIDTH");
  unsetenv ("PGPLOT_PS_HEIGHT");
  unsetenv ("PGPLOT_PS_HOFFSET");
  unsetenv ("PGPLOT_PS_VOFFSET");
  unsetenv ("PGPLOT_PS_BBOX");
  unsetenv ("PGPLOT_PNG_WIDTH");
  unsetenv ("PGPLOT_PNG_HEIGHT");

  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  check_plain ();
  check_escapes ();
  check_bytes ();
  check_minus_signs ();
  check_page_with_bytes ();
  check_blanks ();
  check_numbers ();
  check_box ();
  check_axis ();
  check_character_markers ();
  check_numbered_markers ();
  check_one_piece ();
  check_giza_style ();
  return failures != 0;
}
