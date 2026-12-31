/* giza - a scientific plotting library built on cairo
 *
 * The sizes of text, markers, ticks and dashes on PGPLOT's pages.
 *
 * PGPLOT's character height is 1/40 of the smaller side of the panel, and
 * everything else follows from it but dashes, which follow the height of the
 * page. Its symbols are digitized on a grid with 32.5 units to the character
 * height, on which a capital letter is 21 units high. Drawings are measured by
 * the bounding boxes of PostScript files, which are in whole points, and by the
 * pixels of PNG files.
 */
#include "check.h"

#include <cairo/cairo.h>
#include <cpgplot.h>
#include <fcntl.h>
#include <giza.h>
#include <math.h>
#include <stdint.h>
#include <sys/stat.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-sizes-pgplot.dir"

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

#define GRID_PER_CHARACTER 32.5
#define CAPITAL (21. / GRID_PER_CHARACTER)

/* The character height at size 1, in inches */
#define PAGE_CHARACTER (7.8 / 40.)
#define PNG_CHARACTER (8. / 40.)

/* The place on the paper of the lower left corner of a portrait page, inches */
#define PAGE_LEFT 0.35
#define PAGE_BOTTOM 0.25

/* A point, by which each side of a bounding box can be too large, in inches */
#define POINT (1. / 72.)

typedef struct
{
  double x1, y1, x2, y2;
} box_t;

static int
near (double a, double b, double tolerance)
{
  if (fabs (a - b) <= tolerance)
    return 1;
  fprintf (stderr, "%g, not %g\n", a, b);
  return 0;
}

/* Open a device and make world coordinates inches from the lower left corner */
static void
open_inches (const char *device, float character_height)
{
  float x1, x2, y1, y2;

  CHECK (cpgopen (device) > 0);
  cpgqvsz (1, &x1, &x2, &y1, &y2);
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., x2, 0., y2);
  cpgsch (character_height);
}

/* Close b.ps/VCPS and find the ink on it, in inches from the lower left corner
 * of the page */
static box_t
close_and_measure (void)
{
  box_t box = { 0., 0., 0., 0. };
  int x1, y1, x2, y2, found;
  const char *line;
  char *text;

  cpgclos ();
  text = slurp ("b.ps");
  line = text ? strstr (text, "%%BoundingBox:") : NULL;
  found = line && sscanf (line, "%%%%BoundingBox: %d %d %d %d", &x1, &y1, &x2, &y2) == 4;
  CHECK (found);
  if (found)
    {
      box.x1 = x1 * POINT - PAGE_LEFT;
      box.y1 = y1 * POINT - PAGE_BOTTOM;
      box.x2 = x2 * POINT - PAGE_LEFT;
      box.y2 = y2 * POINT - PAGE_BOTTOM;
    }
  free (text);
  return box;
}

/* Whether each side is in its place, to within a point and the tolerance */
static int
box_is (box_t box, double x1, double y1, double x2, double y2, double tolerance)
{
  tolerance += POINT;
  if (fabs (box.x1 - x1) <= tolerance && fabs (box.y1 - y1) <= tolerance
      && fabs (box.x2 - x2) <= tolerance && fabs (box.y2 - y2) <= tolerance)
    return 1;
  fprintf (stderr, "ink from %.3f %.3f to %.3f %.3f, not %.3f %.3f to %.3f %.3f\n",
           box.x1, box.y1, box.x2, box.y2, x1, y1, x2, y2);
  return 0;
}

/* pgsch.f, pgqcs.f, pgvstd.f, pgsubp.f and pgpap.f */
static void
check_character_height (const char *device)
{
  float xch, ych, x1, x2, y1, y2, width, height;

  open_inches (device, 1.);
  cpgqvsz (1, &x1, &width, &y1, &height);

  cpgqcs (1, &xch, &ych);
  CHECK (near (xch, 0.195, 0.001) && near (ych, 0.195, 0.001));
  cpgqcs (2, &xch, &ych);
  CHECK (near (xch, 4.953, 0.03) && near (ych, 4.953, 0.03));
  cpgqcs (3, &xch, &ych);
  CHECK (near (xch, 195., 1.) && near (ych, 195., 1.));
  cpgqcs (0, &xch, &ych);
  CHECK (near (xch, 0.195 / width, 0.0001) && near (ych, 0.195 / height, 0.0001));
  cpgswin (width, 0., 0., 10. * height);
  cpgqcs (4, &xch, &ych);
  CHECK (near (xch, -0.195, 0.001) && near (ych, 1.95, 0.01));

  cpgsch (2.);
  cpgqcs (1, &xch, &ych);
  CHECK (near (ych, 0.390, 0.001));
  cpgsch (1.);

  /* a font has no effect */
  cpgscf (4);
  cpgqcs (1, &xch, &ych);
  CHECK (near (ych, 0.195, 0.001));

  cpgvstd ();
  cpgqvp (1, &x1, &x2, &y1, &y2);
  CHECK (near (x1, 0.78, 0.002) && near (y1, 0.78, 0.002));
  CHECK (near (x2, width - 0.78, 0.002) && near (y2, height - 0.78, 0.002));

  /* panels have a size of their own, and the character size is kept */
  cpgsch (2.);
  cpgsubp (2, 2);
  cpgqch (&ych);
  CHECK (near (ych, 2., 0.));
  cpgqcs (1, &xch, &ych);
  CHECK (near (ych, 0.195, 0.001));
  cpgsch (1.);
  cpgqcs (1, &xch, &ych);
  CHECK (near (ych, 0.0975, 0.0005));
  cpgqcs (0, &xch, &ych);
  CHECK (near (xch, 0.195 / width, 0.0001) && near (ych, 0.195 / height, 0.0001));
  cpgpage ();
  cpgqcs (1, &xch, &ych);
  CHECK (near (ych, 0.0975, 0.0005));
  /* a margin of 0.39 inches is this part of a panel */
  cpgvstd ();
  cpgqvp (0, &x1, &x2, &y1, &y2);
  CHECK (near (x1, 0.78 / width, 0.0002) && near (y1, 0.78 / height, 0.0002));
  cpgsubp (1, 1);
  cpgqcs (1, &xch, &ych);
  CHECK (near (ych, 0.195, 0.001));

  /* the smaller side is the height, then the width */
  cpgpap (6., 0.5);
  cpgqcs (1, &xch, &ych);
  CHECK (near (ych, 0.075, 0.0005));
  cpgpap (4., 1.5);
  cpgqcs (1, &xch, &ych);
  CHECK (near (ych, 0.1, 0.0005));
  cpgclos ();
}

/* A capital letter is 21 units of the grid high, whatever the font and even if
 * that changes inside the string. Letters of the script font can have swashes, and
 * there it is the lowest of three. */
static void
check_text (void)
{
  static const char *codes[] = { "", "\\fn", "\\fr", "\\fi", "\\fs", "\\fs\\fr" };
  static const char letters[] = "HEI";
  const float size = 20.;
  const double capital = size * PAGE_CHARACTER * CAPITAL;
  box_t box;
  int font, i, letter;

  for (font = 1; font <= 4; font++)
    for (i = 0; i < 6; i++)
      {
        const int script = i == 4 || (i == 0 && font == 4);
        double least = 1.e30;

        for (letter = 0; letter < (script ? 3 : 1); letter++)
          {
            char string[20];

            snprintf (string, sizeof (string), "%s%c", codes[i], letters[letter]);
            open_inches ("b.ps/VCPS", size);
            cpgscf (font);
            cpgptxt (1., 3., 0., 0., string);
            box = close_and_measure ();
            least = MIN (least, box.y2 - box.y1);
            if (letter == 0)
              CHECK (near (box.y1, 3., 0.03 * capital + POINT));
          }
        CHECK (near (least, capital + POINT, 0.03 * capital + POINT));
      }

  open_inches ("b.ps/VCPS", size);
  cpgptxt (5., 3., 90., 0., "\\frH");
  box = close_and_measure ();
  CHECK (near (box.x2 - box.x1, capital + POINT, 0.03 * capital + POINT));
}

/* The size of the text below, a unit of its grid in inches, and where it starts. There is
 * room on the page for two blanks and a letter in a font where all are equally wide. */
#define TEXT_SIZE 16.
#define TEXT_GRID (TEXT_SIZE * PAGE_CHARACTER / GRID_PER_CHARACTER)
#define TEXT_X 1.
#define TEXT_Y 5.
#define UPWARD_X 5.
/* what the edge of a letter can be out by, a point apart */
#define TEXT_TOLERANCE (POINT + 0.2 * TEXT_GRID)

static box_t
measure_text (int font, float angle, float just, const char *string)
{
  open_inches ("b.ps/VCPS", TEXT_SIZE);
  cpgscf (font);
  /* what is above the baseline of text that goes up the page is to its left */
  cpgptxt (angle > 0. ? UPWARD_X : TEXT_X, TEXT_Y, angle, just, string);
  return close_and_measure ();
}

/* grtext.f: \u goes up by 16 units of the grid at the present size, and \d goes
 * down by 16 at the size that follows it. The size is 0.75 to the power of the
 * number of levels from the baseline. Fonts have no part in it. */
static void
check_scripts (void)
{
  /* the baseline of the letter, and its size */
  static const struct { const char *string; double baseline, size; } scripts[] = {
    { "H", 0., 1. },
    { "\\uH", 16., 0.75 },
    { "\\dH", -12., 0.75 },
    { "\\u\\uH", 28., 0.5625 },
    { "\\d\\dH", -21., 0.5625 },
    { "\\u\\u\\dH", 16., 0.75 },
    { "\\d\\d\\uH", -12., 0.75 },
    { "\\u \\dH", 0., 1. },
    { "\\d \\uH", 0., 1. },
    { "\\u \\u \\d \\dH", 0., 1. },
    { "\\u\\fs \\d\\frH", 0., 1. },
    { "\\u\\fn \\d\\frH", 0., 1. },
    { "\\d\\fs \\u\\frH", 0., 1. },
    { "\\u\\fs \\u\\fn \\d\\fi \\d\\frH", 0., 1. },
    { "\\d\\fs \\d\\fn \\u\\fr \\uH", 0., 1. },
    { "\\fs\\u\\frH", 16., 0.75 },
    { "\\u \\d\\bH", 0., 1. },
    { "\\u \\b\\d\\d \\b\\uH", 0., 1. }
  };
  float xbox[4], ybox[4], ch;
  box_t box, plain;
  int i, font;

  for (font = 1; font <= 2; font++)
    for (i = 0; i < (int) (sizeof (scripts) / sizeof (scripts[0])); i++)
      {
        const double bottom = scripts[i].baseline * TEXT_GRID;
        const double top = bottom + 21. * scripts[i].size * TEXT_GRID;
        int good;

        box = measure_text (font, 0., 0., scripts[i].string);
        good = near (box.y1, TEXT_Y + bottom, TEXT_TOLERANCE)
          & near (box.y2, TEXT_Y + top, TEXT_TOLERANCE);
        /* up is to the left when the text goes up the page */
        box = measure_text (font, 90., 0., scripts[i].string);
        good &= near (box.x2, UPWARD_X - bottom, TEXT_TOLERANCE)
          & near (box.x1, UPWARD_X - top, TEXT_TOLERANCE);

        open_inches ("b.ps/VCPS", TEXT_SIZE);
        cpgscf (font);
        cpgqtxt (TEXT_X, TEXT_Y, 0., 0., scripts[i].string, xbox, ybox);
        cpgclos ();
        good &= near (ybox[0], TEXT_Y + bottom - 4. * TEXT_GRID, TEXT_TOLERANCE)
          & near (ybox[1], TEXT_Y + top + 4. * TEXT_GRID, TEXT_TOLERANCE);
        if (!good)
          {
            fprintf (stderr, "'%s' in font %d\n", scripts[i].string, font);
            failures++;
          }
      }

  /* a symbol, whose center is 9 units above the baseline */
  box = measure_text (1, 0., 0., "\\u\\m16");
  CHECK (near (box.y1, TEXT_Y + (16. + 0.75 * 5.) * TEXT_GRID, TEXT_TOLERANCE));
  CHECK (near (box.y2, TEXT_Y + (16. + 0.75 * 13.) * TEXT_GRID, TEXT_TOLERANCE));

  /* a string that ends in a superscript has no effect on the next */
  plain = measure_text (1, 0., 0., "H");
  open_inches ("b.ps/VCPS", TEXT_SIZE);
  cpgscf (1);
  cpgptxt (1., 1., 0., 0., "\\u\\fs ");
  cpglen (1, "\\d\\fs ", &xbox[0], &ybox[0]);
  cpgqtxt (1., 1., 0., 0., "\\u\\fs ", xbox, ybox);
  cpgqch (&ch);
  CHECK (near (ch, TEXT_SIZE, 0.));
  cpgptxt (TEXT_X, TEXT_Y, 0., 0., "H");
  box = close_and_measure ();
  CHECK (box_is (box, plain.x1, plain.y1, plain.x2, plain.y2, 0.));
}

/* The marks of degrees, minutes and seconds of arc are small in a font, as they are made
 * to be written beside digits at the size of these. In a superscript they keep that size,
 * and the upper edge of a capital letter there stays where it is: 16 + 0.75 * 21 units
 * above the baseline. All is compared with the marks beside digits, as fonts differ. */
static void
check_marks (void)
{
  static const char *marks[] = {
    "\\(2729)", "\\(2727)", "\\(2728)", "\\(2218)", "\\(0716)", "\\(0717)",
    "\u00b0", "\u2032", "\u2033", "\260"
  };
  const double raised = (16. + 0.75 * 21. - 21.) * TEXT_GRID;
  /* strings with a mark in a superscript, and others where it is as large and as far to
   * the right. What is drawn last has the same place across the text in both if on_line. */
  static const struct { const char *script, *plain; int on_line; } same[] = {
    { "\\u\\(2729)\\d", "\\(2729)", 0 },
    { "\\u\\(2729)", "\\(2729)", 0 },
    { "\\u\\fr\\(2729)\\d", "\\fr\\(2729)", 0 },
    { "\\u\\(2727)\\(2727)\\d", "\\(2727)\\(2727)", 0 },
    { "\\d\\u\\u\\(2729)\\d", "\\(2729)", 0 },
    { "\\u\\(2729)\\dH", "\\(2729)H", 1 },
    { "00\\u\\(2729)\\d00\\u\\(2727)\\dH", "00\\(2729)00\\(2727)H", 1 },
    { "00.\\b\\u\\(2728)\\dH", "00\\(2728)H", 1 },
  };
  /* where it is beside other characters of the superscript, or in a subscript, it has the
   * size of these */
  static const struct { const char *script, *plain; double baseline; } small[] = {
    { "\\u-\\(2729)\\d", "-\\(2729)", 16. },
    { "\\u\\ga\\(2729)\\d", "\\ga\\(2729)", 16. },
    { "\\d\\(2729)\\u", "\\(2729)", -12. },
    { "\\d-\\(2727)\\u", "-\\(2727)", -12. },
  };
  float xbox[4], ybox[4], xplain[4], yplain[4], length, plain_length, unused;
  char string[32];
  box_t box, plain;
  int font, i, good;

  for (font = 1; font <= 2; font++)
    {
      for (i = 0; i < (int) (sizeof (marks) / sizeof (marks[0])); i++)
        {
          snprintf (string, sizeof (string), "\\u%s\\d", marks[i]);
          plain = measure_text (font, 0., 0., marks[i]);
          box = measure_text (font, 0., 0., string);
          good = near (box.x1, plain.x1, TEXT_TOLERANCE)
            & near (box.x2, plain.x2, TEXT_TOLERANCE)
            & near (box.y1, plain.y1 + raised, TEXT_TOLERANCE)
            & near (box.y2, plain.y2 + raised, TEXT_TOLERANCE);
          /* it is at the upper edge of the digits, and reaches above it */
          good &= box.y1 > TEXT_Y + 0.75 * 21. * TEXT_GRID
            && box.y2 > TEXT_Y + 1.25 * 21. * TEXT_GRID;

          /* up is to the left when the text goes up the page */
          plain = measure_text (font, 90., 0., marks[i]);
          box = measure_text (font, 90., 0., string);
          good &= near (box.y1, plain.y1, TEXT_TOLERANCE)
            & near (box.y2, plain.y2, TEXT_TOLERANCE)
            & near (box.x1, plain.x1 - raised, TEXT_TOLERANCE)
            & near (box.x2, plain.x2 - raised, TEXT_TOLERANCE);

          /* the box and the length are those of what is drawn */
          open_inches ("b.ps/VCPS", TEXT_SIZE);
          cpgscf (font);
          cpgqtxt (TEXT_X, TEXT_Y, 0., 0., marks[i], xplain, yplain);
          cpgqtxt (TEXT_X, TEXT_Y, 0., 0., string, xbox, ybox);
          cpglen (1, marks[i], &plain_length, &unused);
          cpglen (1, string, &length, &unused);
          cpgclos ();
          good &= near (xbox[0], xplain[0], 0.001) & near (xbox[2], xplain[2], 0.001)
            & near (ybox[0], yplain[0] + raised, 0.001)
            & near (ybox[2], yplain[2] + raised, 0.001)
            & near (length, plain_length, 0.001);
          if (!good)
            {
              fprintf (stderr, "mark '%s' in font %d\n", marks[i], font);
              failures++;
            }
        }

      for (i = 0; i < (int) (sizeof (same) / sizeof (same[0])); i++)
        {
          plain = measure_text (font, 0., 0., same[i].plain);
          box = measure_text (font, 0., 0., same[i].script);
          good = near (box.x1, plain.x1, TEXT_TOLERANCE)
            & near (box.x2, plain.x2, TEXT_TOLERANCE)
            & near (box.y1, plain.y1 + (same[i].on_line ? 0. : raised), TEXT_TOLERANCE);
          if (!same[i].on_line)
            good &= near (box.y2, plain.y2 + raised, TEXT_TOLERANCE);
          if (!good)
            {
              fprintf (stderr, "'%s' in font %d\n", same[i].script, font);
              failures++;
            }
        }

      for (i = 0; i < (int) (sizeof (small) / sizeof (small[0])); i++)
        {
          const double line = TEXT_Y + small[i].baseline * TEXT_GRID;

          plain = measure_text (font, 0., 0., small[i].plain);
          box = measure_text (font, 0., 0., small[i].script);
          good = near (box.x2 - box.x1, 0.75 * (plain.x2 - plain.x1), TEXT_TOLERANCE)
            & near (box.y1 - line, 0.75 * (plain.y1 - TEXT_Y), TEXT_TOLERANCE)
            & near (box.y2 - line, 0.75 * (plain.y2 - TEXT_Y), TEXT_TOLERANCE);
          if (!good)
            {
              fprintf (stderr, "'%s' in font %d\n", small[i].script, font);
              failures++;
            }
        }
    }
}

/* PGLEN, PGQTXT and the place of justified text agree with what is drawn */
static void
check_text_length (void)
{
  /* What is before a letter, how far that moves it and its box, and how far the blanks
   * reach, both in blanks. In grtext.f \b goes back by the width of the last character, at
   * the size of the next, each time. The length is that to the furthest point reached,
   * which is not the end of the letter if the blanks are as wide. */
  static const struct { const char *before; double blanks, reached; } shifts[] = {
    { "", 0., 0. },
    { "  ", 2., 2. },
    { "\\u \\d", 0.75, 0.75 },
    { "\\d \\u", 0.75, 0.75 },
    { "\\u \\u \\d\\d", 1.3125, 1.3125 },
    { " \\b", 0., 1. },
    { "   \\b\\b", 1., 3. },
    { "H\\b", 0., 0. },
    { " \\u\\b\\d", 0.25, 1. },
    { "\\u \\d\\b", -0.25, 0.75 },
    { "\\b", 0., 0. }
  };
  static const char *strings[] = {
    "IH", "\\uH", "I\\u\\uH", "I\\dH\\u", "\\u\\fsI\\d\\frH", "\\uH\\d\\bH", "IH\\b"
  };
  const double y = TEXT_Y;
  box_t box, plain;
  float blank, letter, length, unused, xbox[4], ybox[4], xletter[4], just;
  char string[64];
  int font, i;

  for (font = 1; font <= 2; font++)
    {
      plain = measure_text (font, 0., 0., "H");
      for (i = 0; i < (int) (sizeof (shifts) / sizeof (shifts[0])); i++)
        {
          int good;

          snprintf (string, sizeof (string), "%sH", shifts[i].before);
          open_inches ("b.ps/VCPS", TEXT_SIZE);
          cpgscf (font);
          cpglen (1, " ", &blank, &unused);
          cpglen (1, "H", &letter, &unused);
          cpgqtxt (TEXT_X, y, 0., 0., "H", xletter, ybox);
          cpglen (1, string, &length, &unused);
          cpgqtxt (TEXT_X, y, 0., 0., string, xbox, ybox);
          cpgclos ();
          box = measure_text (font, 0., 0., string);

          good = near (box.x2 - plain.x2, shifts[i].blanks * blank, POINT)
            & near (length, MAX (shifts[i].blanks * blank + letter,
                                 shifts[i].reached * blank), 0.001)
            & near (xbox[3] - xletter[3], shifts[i].blanks * blank, 0.001);
          /* what is before it can be drawn too, and is then a part of the box */
          if (strchr (shifts[i].before, 'H') == NULL)
            good &= near (xbox[0] - xletter[0], shifts[i].blanks * blank, 0.001);
          if (!good)
            {
              fprintf (stderr, "'%s' in font %d\n", string, font);
              failures++;
            }
        }

      /* centered and right-justified text is moved by its length */
      for (i = 0; i < (int) (sizeof (strings) / sizeof (strings[0])); i++)
        {
          open_inches ("b.ps/VCPS", TEXT_SIZE);
          cpgscf (font);
          cpglen (1, strings[i], &length, &unused);
          cpgclos ();
          plain = measure_text (font, 90., 0., strings[i]);
          for (just = 0.5; just <= 1.; just += 0.5)
            {
              box = measure_text (font, 90., just, strings[i]);
              if (!box_is (box, plain.x1, plain.y1 - just * length,
                           plain.x2, plain.y2 - just * length, 0.))
                {
                  fprintf (stderr, "'%s' in font %d\n", strings[i], font);
                  failures++;
                }
            }
        }
    }
}

/* The box of a string, with the page's corner at 0, 0 and in inches */
static void
measure_box (int font, float size, float angle, float just, const char *string,
             float xbox[4], float ybox[4])
{
  open_inches ("b.ps/VCPS", size);
  cpgscf (font);
  cpgqtxt (TEXT_X, TEXT_Y, angle, just, string, xbox, ybox);
}

/* grqtxt.f: the box of what is drawn, 5 units of the grid wider at each side and 4
 * above and below. A unit is that of the string's own size, also for a superscript,
 * and the font and the line width have no part in it. */
static void
check_text_box (void)
{
  /* a string, the part of it that has a length for the justification, and the lowest
   * and highest parts of its box in units above the baseline */
  static const struct { const char *string, *justified; double bottom, top; } boxes[] = {
    { "H", "H", -4., 25. },
    { "  H  ", "  H", -4., 25. },
    { "\\uH", "\\uH", 12., 35.75 },
    { "H\\uH\\d", "H\\uH\\d", -4., 35.75 },
    { "\\dH", "\\dH", -16., 7.75 },
  };
  static const struct { const char *string, *justified; } blanks[] = {
    { "", "" }, { "   ", "" }, { "\\u \\d\\fr", "\\u \\d\\fr" }, { "\\d \\u  ", "\\d \\u" }
  };
  static const float angles[] = { 90., 30., -120. };
  float xbox[4], ybox[4], xflat[4], yflat[4], length, unused, just;
  int i, j, corner, font, half, line_width;

  for (i = 0; i < (int) (sizeof (boxes) / sizeof (boxes[0])); i++)
    for (font = 1; font <= 2; font++)
      for (half = 0; half <= 1; half++)
        {
          const char *string = boxes[i].string;
          const double size = half ? 0.5 * TEXT_SIZE : TEXT_SIZE;
          const double unit = size * PAGE_CHARACTER / GRID_PER_CHARACTER;
          /* cairo's box of a letter is a little too large before it is in whole points */
          const double tolerance = POINT + 0.05 * unit;
          box_t ink;
          int good;

          open_inches ("b.ps/VCPS", size);
          cpgscf (font);
          cpgptxt (TEXT_X, TEXT_Y, 0., 0., string);
          ink = close_and_measure ();

          measure_box (font, size, 0., 0., string, xflat, yflat);
          good = near (xflat[0], ink.x1 - 5. * unit, tolerance)
            & near (xflat[2], ink.x2 + 5. * unit, tolerance)
            & near (yflat[0], ink.y1 - 4. * unit, tolerance)
            & near (yflat[2], ink.y2 + 4. * unit, tolerance)
            & near (yflat[0], TEXT_Y + boxes[i].bottom * unit, 0.5 * unit)
            & near (yflat[2], TEXT_Y + boxes[i].top * unit, 0.5 * unit)
            /* lower left, upper left, upper right, lower right */
            & near (xflat[1], xflat[0], 1.e-5) & near (xflat[3], xflat[2], 1.e-5)
            & near (yflat[1], yflat[2], 1.e-5) & near (yflat[3], yflat[0], 1.e-5);

          for (line_width = 10; line_width <= 100; line_width *= 10)
            {
              cpgslw (line_width);
              cpgqtxt (TEXT_X, TEXT_Y, 0., 0., string, xbox, ybox);
              good &= memcmp (xbox, xflat, sizeof (xbox)) == 0
                && memcmp (ybox, yflat, sizeof (ybox)) == 0;
            }
          cpgclos ();

          /* at an angle it is turned around the start of the string */
          for (j = 0; j < 3; j++)
            for (just = 0.; just <= 1.; just += 0.5)
              {
                const double c = cos (angles[j] * M_PI / 180.);
                const double s = sin (angles[j] * M_PI / 180.);

                measure_box (font, size, angles[j], just, string, xbox, ybox);
                cpglen (1, boxes[i].justified, &length, &unused);
                cpgclos ();
                for (corner = 0; corner < 4; corner++)
                  {
                    const double along = xflat[corner] - TEXT_X - just * length;
                    const double up = yflat[corner] - TEXT_Y;

                    good &= near (xbox[corner], TEXT_X + c * along - s * up, 1.e-4)
                      & near (ybox[corner], TEXT_Y + s * along + c * up, 1.e-4);
                  }
              }
          if (!good)
            {
              fprintf (stderr, "box of '%s' in font %d at size %g\n", string, font, size);
              failures++;
            }
        }

  /* going up the page, the box is around what is drawn there */
  {
    const box_t ink = measure_text (1, 90., 0., "H\\uH\\d");

    open_inches ("b.ps/VCPS", TEXT_SIZE);
    cpgqtxt (UPWARD_X, TEXT_Y, 90., 0., "H\\uH\\d", xbox, ybox);
    cpgclos ();
    CHECK (near (xbox[0], ink.x2 + 4. * TEXT_GRID, POINT));
    CHECK (near (ybox[0], ink.y1 - 5. * TEXT_GRID, POINT));
    CHECK (near (xbox[2], ink.x1 - 4. * TEXT_GRID, POINT));
    CHECK (near (ybox[2], ink.y2 + 5. * TEXT_GRID, POINT));
  }

  /* with nothing drawn all four corners are at the start, which for a string of only
   * blanks is the point that is given */
  for (i = 0; i < 4; i++)
    for (just = 0.; just <= 1.; just += 0.5)
      {
        measure_box (1, TEXT_SIZE, 90., just, blanks[i].string, xbox, ybox);
        cpglen (1, blanks[i].justified, &length, &unused);
        cpgclos ();
        for (corner = 0; corner < 4; corner++)
          CHECK (near (xbox[corner], TEXT_X, 1.e-4)
                 && near (ybox[corner], TEXT_Y - just * length, 1.e-4));
      }
}

/* The font has the right size after all that changes the character height, whether
 * text, a symbol or a length comes first: text and lengths set the font again for
 * what follows, and cpgqcs does not look at it. */
static void
check_font_size (void)
{
  static const char *changes[] = {
    "nothing", "cpgsubp", "cpgpap", "cpgpage", "cpgunsa", "cpgslct"
  };
  const float size = 10.;
  double relative_length = 0.;
  int change, use;

  for (change = 0; change < 6; change++)
    for (use = 0; use < 3; use++)
      {
        double height = size * PAGE_CHARACTER * CAPITAL;
        int first, second = 0, good;
        float ch, length, unused;
        box_t box;

        first = cpgopen ("b.ps/VCPS");
        CHECK (first > 0);
        cpgscf (1);
        cpgsch (size);
        switch (change)
          {
          case 1:
            cpgsubp (2, 1);
            cpgpage ();
            height *= 0.5;
            break;
          case 2:
            cpgpap (4., 1.5);
            cpgqch (&ch);
            height = ch * 0.1 * CAPITAL;
            break;
          case 3:
            cpgpage ();
            break;
          case 4:
            cpgsave ();
            cpgscf (4);
            cpgsch (3.);
            cpgunsa ();
            break;
          case 5:
            second = cpgopen ("p.png/PNG");
            CHECK (second > 0);
            cpgscf (4);
            cpgsch (3.);
            cpgslct (first);
            break;
          }
        cpgsvp (0., 1., 0., 1.);
        cpgswin (0., 1., 0., 1.);
        if (use == 0)
          cpgptxt (0.1, 0.3, 0., 0., "H");
        else if (use == 1)
          cpgpt1 (0.5, 0.5, 'H');
        else
          {
            cpglen (1, "H", &length, &unused);
            cpgclos ();
          }

        if (use < 2)
          {
            box = close_and_measure ();
            good = near (box.y2 - box.y1, height + POINT, 0.02 * height + POINT);
          }
        else
          {
            /* that of a font whose capitals are an inch high */
            if (change == 0)
              relative_length = length / height;
            good = relative_length > 0.
              && near (length, relative_length * height, 0.001);
          }
        if (!good)
          {
            fprintf (stderr, "after %s, use %d\n", changes[change], use);
            failures++;
          }
        if (second > 0)
          {
            cpgslct (second);
            cpgclos ();
          }
      }
}

/* The ink of each symbol, in units of the grid from its position: the
 * coordinates in GRPS03 of psdriv.f, and half the thickness of its pen, which is
 * one unit, with square ends and pointed corners */
static const struct
{
  int symbol;
  double left, bottom, right, top;
} symbols[] = {
  { 0, -6.5, -6.5, 6.5, 6.5 },
  { 1, -1., -1., 1., 1. },
  { 2, -7.5, -7.5, 7.5, 7.5 },
  { 3, -5.69, -6.5, 5.69, 6.5 },
  { 4, -7.5, -7.5, 7.5, 7.5 },
  { 5, -5.71, -5.71, 5.71, 5.71 },
  { 6, -6.5, -6.5, 6.5, 6.5 },
  { 7, -7.87, -4.5, 7.87, 8.99 },
  { 8, -7.5, -7.5, 7.5, 7.5 },
  { 9, -7.5, -7.5, 7.5, 7.5 },
  { 10, -10.12, -10.12, 10.12, 10.12 },
  { 11, -6.59, -10.97, 6.59, 10.97 },
  { 12, -9.43, -8.45, 9.43, 10.58 },
  { 13, -7., -4., 7., 8. },
  { 14, -6.5, -6.5, 6.5, 6.5 },
  { 15, -7.87, -8.99, 7.87, 8.99 },
  { 16, -4., -4., 4., 4. },
  { 17, -4.5, -4.5, 4.5, 4.5 },
  { 18, -8., -7., 8., 9. },
  { 19, -12.5, -12.5, 12.5, 12.5 },
  { 20, -2.5, -2.5, 2.5, 2.5 },
  { 21, -4.5, -4.5, 4.5, 4.5 },
  { 22, -5.5, -5.5, 5.5, 5.5 },
  { 23, -7.5, -7.5, 7.5, 7.5 },
  { 24, -11.5, -11.5, 11.5, 11.5 },
  { 25, -17.5, -17.5, 17.5, 17.5 },
  { 26, -22.5, -22.5, 22.5, 22.5 },
  { 27, -41.5, -41.5, 41.5, 41.5 },
  { 28, -9.9, -5.71, 9.5, 5.71 },
  { 29, -9.5, -5.71, 9.9, 5.71 },
  { 30, -5.71, -9.5, 5.71, 9.9 },
  { 31, -5.71, -9.9, 5.71, 9.5 },
  /* a filled polygon of radius 8, from grmker.f */
  { -4, -8., -8., 8., 8. }
};

static void
check_symbols (void)
{
  const double x = 3.9, y = 5.;
  int i, line_width;

  for (i = 0; i < (int) (sizeof (symbols) / sizeof (symbols[0])); i++)
    {
      const float size = symbols[i].right > 13. ? 5. : 20.;
      const double grid = size * PAGE_CHARACTER / GRID_PER_CHARACTER;
      const double extent = grid * (symbols[i].right - symbols[i].left);

      /* the pen is in proportion to the symbol, whatever the line width */
      for (line_width = 1; line_width <= 10; line_width += 9)
        {
          open_inches ("b.ps/VCPS", size);
          cpgslw (line_width);
          cpgpt1 (x, y, symbols[i].symbol);
          if (!box_is (close_and_measure (),
                       x + grid * symbols[i].left, y + grid * symbols[i].bottom,
                       x + grid * symbols[i].right, y + grid * symbols[i].top,
                       0.025 * extent))
            {
              fprintf (stderr, "symbol %d, line width %d\n", symbols[i].symbol, line_width);
              failures++;
            }
        }
    }

  /* a character is as large as it is in text */
  open_inches ("b.ps/VCPS", 20.);
  cpgpt1 (x, y, 'H');
  {
    const double capital = 20. * PAGE_CHARACTER * CAPITAL;
    const box_t box = close_and_measure ();

    CHECK (near (box.y2 - box.y1, capital + POINT, 0.03 * capital + POINT));
  }
}

/* A viewport from 2 to 6 inches across and 4 to 8 inches up a portrait page */
static void
open_viewport (float character_height)
{
  open_inches ("b.ps/VCPS", character_height);
  cpgvsiz (2., 6., 4., 8.);
  cpgswin (0., 1., 0., 1.);
}

/* grmker.f and grdot1.f: a symbol whose center is in the viewport or on its edge
 * is drawn whole, but not beyond the page, and otherwise it is not drawn */
static void
check_symbols_on_edges (void)
{
  /* 0 to 31, characters and polygons are drawn by different parts of grmker.f */
  static const int kinds[] = { 0, 4, 16, 31, 'H', -4 };
  static const float outside[4][2] = { { -0.001, 0.5 }, { 1.001, 0.5 }, { 0.5, -0.001 }, { 0.5, 1.001 } };
  const float size = 5.;
  int i, x, y, clip;

  for (i = 0; i < (int) (sizeof (kinds) / sizeof (kinds[0])); i++)
    {
      box_t whole, box;

      open_viewport (size);
      cpgpt1 (0.5, 0.5, kinds[i]);
      whole = close_and_measure ();
      CHECK (whole.x2 - whole.x1 > 0.1);

      /* in the corners and the middle of the edges, with clipping on and off */
      for (clip = 0; clip < 2; clip++)
        for (x = -1; x <= 1; x++)
          for (y = -1; y <= 1; y++)
            {
              open_viewport (size);
              cpgsclp (clip);
              cpgpt1 (0.5 + 0.5 * x, 0.5 + 0.5 * y, kinds[i]);
              box = close_and_measure ();
              if (!box_is (box, whole.x1 + 2. * x, whole.y1 + 2. * y,
                           whole.x2 + 2. * x, whole.y2 + 2. * y, 0.))
                {
                  fprintf (stderr, "symbol %d at %d %d, clip %d\n", kinds[i], x, y, clip);
                  failures++;
                }
            }

      /* 0.004 inches outside it is only there if clipping is off */
      for (x = 0; x < 4; x++)
        for (clip = 0; clip < 2; clip++)
          {
            const double dx = clip ? 0. : 4. * (outside[x][0] - 0.5);
            const double dy = clip ? 0. : 4. * (outside[x][1] - 0.5);

            open_viewport (size);
            cpgsclp (clip);
            cpgpt1 (0.5, 0.5, kinds[i]);
            cpgpt1 (outside[x][0], outside[x][1], kinds[i]);
            box = close_and_measure ();
            CHECK (box_is (box, whole.x1 + MIN (dx, 0.), whole.y1 + MIN (dy, 0.),
                           whole.x2 + MAX (dx, 0.), whole.y2 + MAX (dy, 0.), 0.));
          }

      /* grmker.f allows for 0.01 of a unit of the page */
      open_viewport (size);
      cpgswin (0., 4000., 0., 4000.);
      cpgpt1 (-0.005, 2000., kinds[i]);
      box = close_and_measure ();
      CHECK (box_is (box, whole.x1 - 2., whole.y1, whole.x2 - 2., whole.y2, 0.));

      /* on the edge of the page */
      open_inches ("b.ps/VCPS", size);
      cpgpt1 (0., 6., kinds[i]);
      box = close_and_measure ();
      CHECK (box_is (box, 0., whole.y1, whole.x2 - 4., whole.y2, 0.));
    }

  /* a dot has no such allowance, and is whole as well */
  open_viewport (1.);
  cpgslw (100);
  cpgpt1 (0., 0.5, -1);
  CHECK (box_is (close_and_measure (), 1.75, 5.75, 2.25, 6.25, 0.005));
  open_viewport (1.);
  cpgslw (100);
  cpgswin (0., 4000., 0., 4000.);
  cpgpt1 (2000., 2000., -1);
  cpgpt1 (-0.005, 2000., -1);
  CHECK (box_is (close_and_measure (), 3.75, 5.75, 4.25, 6.25, 0.005));
}

/* pgbox.f, pgmtxt.f, pglab.f, pgtikl.f and pgarro.f */
static void
check_axes (void)
{
  const double character = 10. * PAGE_CHARACTER;
  const double capital = CAPITAL * character;
  const double tick = 0.6 * character * 10. / 13.;
  /* the thickness of a line */
  const double pen = 0.005;
  const float x = 0.5, y = 0.5, y1 = 0.25, y2 = 0.75, error = 0.25;
  box_t box;

  CHECK (near (tick / 10., 0.090, 0.0001));

  /* major ticks, outside the box */
  open_viewport (10.);
  cpgbox ("BTI", 0.5, 1, "", 0., 0);
  CHECK (box_is (close_and_measure (), 2., 4. - tick, 6., 4., pen));
  open_viewport (10.);
  cpgbox ("", 0., 0, "BTI", 0.5, 1);
  CHECK (box_is (close_and_measure (), 2. - tick, 4., 2., 8., pen));
  /* and half of one outside with P */
  open_viewport (10.);
  cpgbox ("BTP", 0.5, 1, "", 0., 0);
  CHECK (box_is (close_and_measure (), 2., 4. - 0.5 * tick, 6., 4. + tick, pen));
  open_viewport (10.);
  cpgbox ("", 0., 0, "BTP", 0.5, 1);
  CHECK (box_is (close_and_measure (), 2. - 0.5 * tick, 4., 2. + tick, 8., pen));

  /* the baseline of text is a number of character heights from the edge */
  open_viewport (10.);
  cpgmtxt ("B", 1.5, 0.5, 0.5, "H");
  box = close_and_measure ();
  CHECK (near (box.y1, 4. - 1.5 * character, 0.03 * capital + POINT));
  open_viewport (10.);
  cpgmtxt ("T", 0.5, 0.5, 0.5, "H");
  box = close_and_measure ();
  CHECK (near (box.y1, 8. + 0.5 * character, 0.03 * capital + POINT));
  open_viewport (5.);
  cpgmtxt ("L", 1.5, 0.5, 0.5, "H");
  box = close_and_measure ();
  CHECK (near (box.x2, 2. - 0.75 * character, 0.03 * capital + POINT));
  open_viewport (5.);
  cpgmtxt ("R", 1.5, 0.5, 0.5, "H");
  box = close_and_measure ();
  CHECK (near (box.x2, 6. + 0.75 * character, 0.03 * capital + POINT));
  open_viewport (10.);
  cpgmtxt ("LV", 0.5, 0.5, 0., "H");
  box = close_and_measure ();
  CHECK (near (box.y1, 6. - 0.3 * character, 0.03 * capital + POINT));

  open_viewport (3.);
  cpglab ("", "H", "");
  box = close_and_measure ();
  CHECK (near (box.x2, 2. - 2.2 * 0.3 * character, 0.03 * capital + POINT));
  open_viewport (3.);
  cpglab ("H", "", "");
  box = close_and_measure ();
  CHECK (near (box.y1, 4. - 3.2 * 0.3 * character, 0.03 * capital + POINT));

  /* the numbers of an axis, without and with outside ticks */
  open_viewport (5.);
  cpgbox ("N", 1., 1, "", 0., 0);
  box = close_and_measure ();
  CHECK (near (box.y1, 4. - 1.2 * 0.5 * character, 0.05 * capital + POINT));
  open_viewport (5.);
  cpgbox ("NI", 1., 1, "", 0., 0);
  box = close_and_measure ();
  CHECK (near (box.y1, 4. - 1.5 * 0.5 * character, 0.05 * capital + POINT));

  /* the ends of an error bar are 0.3 of a character's width */
  open_viewport (10.);
  cpgerry (1, &x, &y1, &y2, 1.);
  box = close_and_measure ();
  CHECK (box_is (box, 4. - 0.25 * tick, 5., 4. + 0.25 * tick, 7., pen));
  open_viewport (10.);
  cpgerrx (1, &y1, &y2, &y, 1.);
  box = close_and_measure ();
  CHECK (box_is (box, 3., 6. - 0.25 * tick, 5., 6. + 0.25 * tick, pen));
  open_viewport (10.);
  cpgerrb (6, 1, &x, &y, &error, 1.);
  box = close_and_measure ();
  CHECK (box_is (box, 4. - 0.25 * tick, 5., 4. + 0.25 * tick, 7., pen));

  /* the head of an arrow is as long as a character is high: its sides are at 45
   * degrees to the shaft */
  open_viewport (5.);
  cpgsah (1, 90., 0.);
  cpgarro (0.5, 0., 0.5, 1.);
  box = close_and_measure ();
  CHECK (near (box.x2 - box.x1, 0.5 * character * sqrt (2.), 0.03 * character + 2. * POINT));
}

/* A PNG file that has been read back */
typedef struct
{
  cairo_surface_t *surface;
  int width, height;
} image_t;

static image_t
close_and_load (const char *file)
{
  image_t image;

  cpgclos ();
  image.surface = cairo_image_surface_create_from_png (file);
  CHECK (cairo_surface_status (image.surface) == CAIRO_STATUS_SUCCESS);
  image.width = cairo_image_surface_get_width (image.surface);
  image.height = cairo_image_surface_get_height (image.surface);
  return image;
}

/* How white a pixel is, from 0 to 1. Rows are counted from the bottom. */
static double
white (image_t image, int column, int row)
{
  uint32_t value;

  if (column < 0 || column >= image.width || row < 0 || row >= image.height)
    return 0.;
  memcpy (&value, cairo_image_surface_get_data (image.surface)
          + (image.height - 1 - row) * cairo_image_surface_get_stride (image.surface)
          + 4 * column, sizeof (value));
  return (value & 0xff) / 255.;
}

/* The width and height of the ink on an image, in pixels */
static void
measure_image (image_t image, int *width, int *height)
{
  int x1 = image.width, x2 = -1, y1 = image.height, y2 = -1, x, y;

  for (y = 0; y < image.height; y++)
    for (x = 0; x < image.width; x++)
      if (white (image, x, y) > 0.3)
        {
          x1 = MIN (x1, x);
          x2 = MAX (x2, x);
          y1 = MIN (y1, y);
          y2 = MAX (y2, y);
        }
  *width = x2 - x1 + 1;
  *height = y2 - y1 + 1;
  cairo_surface_destroy (image.surface);
}

/* The lengths of the marks and gaps by turns along a row, starting with the first
 * mark. An end of a mark that is part of a pixel makes that part white. Returns how
 * many there are before the last mark, which is cut off by the end of the line. */
static int
measure_dashes (image_t image, int row, double *lengths, int most)
{
  double start = 0., end = 0.;
  int n = 0, column, marking = 0;

  for (column = 0; column < image.width && n < most; column++)
    {
      const double level = white (image, column, row);

      if (level > 0.05)
        {
          if (!marking)
            {
              start = column + 1. - level;
              if (n > 0)
                lengths[n++] = start - end;
            }
          marking = 1;
          end = column + level;
        }
      else if (marking)
        {
          lengths[n++] = end - start;
          marking = 0;
        }
    }
  return n;
}

/* PATERN in grsls.f: marks and gaps by turns, in 1/1000 of the page's height at
 * line width 1 */
static const double patterns[4][8] = {
  { 10., 10., 10., 10., 10., 10., 10., 10. },
  { 8., 6., 1., 6., 8., 6., 1., 6. },
  { 1., 6., 1., 6., 1., 6., 1., 6. },
  { 8., 6., 1., 6., 1., 6., 1., 6. }
};

/* The dashes of the last broken line in a PostScript file, in units of the
 * thickness of the line. Returns how many there are. */
static int
read_dashes (const char *file, double dashes[8], double *offset)
{
  char *text = slurp (file), *line;
  double thickness = 0., line_thickness = 0.;
  int n = 0, i;

  for (line = text ? strtok (text, "\n") : NULL; line; line = strtok (NULL, "\n"))
    {
      double value, numbers[8];
      char operator = 0;
      int length, found = 0;

      if (sscanf (line, "%lf %c", &value, &operator) == 2 && operator == 'w')
        line_thickness = value;
      if (line[0] != '[')
        continue;
      for (line++; found < 8 && sscanf (line, "%lf%n", &value, &length) == 1; line += length)
        numbers[found++] = value;
      if (found > 0 && sscanf (line, " ] %lf %c", &value, &operator) == 2 && operator == 'd')
        {
          n = found;
          memcpy (dashes, numbers, sizeof (numbers));
          *offset = value;
          thickness = line_thickness;
        }
    }
  free (text);
  for (i = 0; i < n; i++)
    dashes[i] /= thickness;
  return thickness > 0. ? n : 0;
}

/* The ends of a line are round, and add its thickness to a mark. That is not part
 * of the lengths in a PostScript file. */
static void
check_dashes (const char *device, double page_height)
{
  const float x[] = { 1., 7. }, y[] = { 4., 4. };
  double dashes[8], offset;
  int style, line_width, i, n, ls, before;

  for (style = 2; style <= 5; style++)
    for (line_width = 1; line_width <= 4; line_width += 3)
      for (before = 0; before < 2; before++)
        {
          const double unit = page_height / 1000. * sqrt (line_width);

          open_inches (device, 1.);
          /* the width can be set before the style or after it */
          if (before)
            cpgslw (line_width);
          cpgsls (style);
          if (!before)
            cpgslw (line_width);
          cpgline (2, x, y);
          cpgqls (&ls);
          CHECK (ls == style);
          cpgclos ();

          n = read_dashes ("d.ps", dashes, &offset);
          CHECK (n > 0 && 8 % n == 0);
          CHECK (near (offset, 0., 1.e-6));
          for (i = 0; n > 0 && i < 8; i++)
            CHECK (near (dashes[i % n] * 0.005 * line_width, patterns[style - 2][i] * unit, 1.e-5));
        }
}

/* Draw two lines in b.ps from 1 to 7 inches after a setting, and count a warning.
 * The device is left open. */
static int
count_warnings (void (*set) (int), int value, const char *warning)
{
  const float x[] = { 1., 7. }, y[] = { 4., 4. };
  const int error_output = dup (STDERR_FILENO);
  char *text;
  int file, n;

  fflush (stderr);
  file = open ("warnings.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
  CHECK (error_output >= 0 && file >= 0);
  dup2 (file, STDERR_FILENO);
  close (file);

  open_inches ("b.ps/VCPS", 1.);
  set (value);
  cpgline (2, x, y);
  cpgline (2, x, y);

  fflush (stderr);
  dup2 (error_output, STDERR_FILENO);
  close (error_output);
  text = slurp ("warnings.txt");
  CHECK (text != NULL);
  n = text ? count (text, warning) : -1;
  free (text);
  return n;
}

/* A change of line width sets the dashes again */
static void
set_style_and_width (int style)
{
  cpgsls (4);
  cpgsls (style);
  cpgslw (3);
}

/* grsls.f: an unknown line style becomes 1, with one warning */
static void
check_invalid_line_style (void)
{
  static const int styles[] = { 0, -1, 7, 99 };
  double dashes[8], offset;
  int i, value;

  for (i = 0; i < 4; i++)
    {
      CHECK (count_warnings (set_style_and_width, styles[i], "Invalid line style") == 1);
      cpgqls (&value);
      CHECK (value == 1);
      cpgclos ();
      CHECK (read_dashes ("b.ps", dashes, &offset) == 0);
    }
  CHECK (count_warnings (set_style_and_width, 5, "Invalid line style") == 0);
  cpgclos ();
  CHECK (read_dashes ("b.ps", dashes, &offset) > 0);
}

/* grslw.f: a line width that is not from 1 to 201 becomes 1, with one warning */
static void
check_invalid_line_width (void)
{
  static const int widths[] = { 0, -1, 202, 250 };
  int i, value;

  for (i = 0; i < 4; i++)
    {
      CHECK (count_warnings (cpgslw, widths[i], "Invalid line width") == 1);
      cpgqlw (&value);
      CHECK (value == 1);
      CHECK (box_is (close_and_measure (), 1., 3.9975, 7., 4.0025, 0.0025));
    }

  open_inches ("b.ps/VCPS", 1.);
  for (i = 1; i <= 201; i += 50)
    {
      cpgslw (i);
      cpgqlw (&value);
      CHECK (value == i);
    }
  cpgclos ();
}

/* The same on an image of 3400 by 3400 pixels, where a unit of the pattern is 3.4
 * pixels. The dashes are measured there as they are drawn. */
static void
check_image_dashes (void)
{
  float x[401], y[401];
  int style, line_width, points, i;

  for (i = 0; i <= 400; i++)
    {
      x[i] = 5. + 0.05 * i;
      /* the middle of a row of pixels */
      y[i] = 20. + 0.5 / 85.;
    }

  for (style = 2; style <= 5; style++)
    for (line_width = 1; line_width <= 4; line_width += 3)
      /* the pattern runs on through all the points of a line */
      for (points = 2; points <= 401; points += 399)
        {
          const double unit = 3.4 * sqrt (line_width);
          const double thickness = 1. + (line_width - 1) * 85. / 200.;
          double lengths[16];
          image_t image;
          float width, unused;

          CHECK (cpgopen ("d.png/PNG") > 0);
          cpgpap (40., 1.);
          cpgpage ();
          cpgqvsz (1, &unused, &width, &unused, &width);
          cpgsvp (0., 1., 0., 1.);
          cpgswin (0., width, 0., width);
          cpgsls (style);
          cpgslw (line_width);
          x[1] = points == 2 ? 25. : 5.05;
          cpgline (points, x, y);
          image = close_and_load ("d.png");
          CHECK (image.width == 3400);
          CHECK (measure_dashes (image, 1700, lengths, 15) >= 15);
          for (i = 0; i < 15; i++)
            CHECK (near (lengths[i], patterns[style - 2][i % 8] * unit
                         + (i % 2 == 0 ? thickness : -thickness), 0.5));
          cairo_surface_destroy (image.surface);
        }
}

/* The number of major ticks on an axis whose length is given in world coordinates */
static int
count_ticks (float length)
{
  image_t image;
  int column, n = 0;

  CHECK (cpgopen ("t.png/PNG") > 0);
  cpgsvp (0.1, 0.9, 0.1, 0.9);
  cpgswin (-1., length - 1., 0., 1.);
  cpgbox ("BT", 0., 0, "", 0., 0);
  image = close_and_load ("t.png");
  /* above the axis, which is in row 68 */
  for (column = 1; column < image.width; column++)
    n += white (image, column, 73) > 0.3 && white (image, column - 1, 73) <= 0.3;
  cairo_surface_destroy (image.surface);
  return n;
}

static void
check_png (void)
{
  /* the symbols that pndriv.c leaves to grmker.f, which draws them with lines
   * from the coordinates in grfont.dat: 8, 9, 13, 17 and 18 differ from
   * psdriv.f's */
  static const struct { int symbol; double width, height; } drawn[] = {
    { 2, 14., 14. }, { 4, 14., 14. }, { 6, 12., 12. }, { 7, 14., 12. },
    { 8, 22., 22. }, { 9, 21., 21. }, { 13, 10., 9. }, { 16, 8., 8. },
    { 17, 8., 8. }, { 18, 12., 11. }
  };
  const double grid = 10. * 17. / GRID_PER_CHARACTER;
  float xch, ych;
  int width, height, i;

  open_inches ("p.png/PNG", 1.);
  cpgqcs (1, &xch, &ych);
  CHECK (near (ych, PNG_CHARACTER, 0.001));
  cpgqcs (3, &xch, &ych);
  CHECK (near (ych, 17., 0.1));
  cpgptxt (2., 2., 0., 0., "H");
  measure_image (close_and_load ("p.png"), &width, &height);
  CHECK (near (height, 11., 1.));

  /* a tick is 7.8 pixels long, and the box one pixel thick */
  open_inches ("p.png/PNG", 1.);
  cpgsvp (0.2, 0.8, 0.2, 0.8);
  cpgbox ("BTI", 0., 0, "", 0., 0);
  measure_image (close_and_load ("p.png"), &width, &height);
  CHECK (near (height, 0.6 * 170. / 13. + 1., 1.));

  /* ticks are at least 7 characters' widths apart, which is 0.1346 of the axis:
   * the limit for an interval of 10 is 74.3 */
  CHECK (count_ticks (74.) == 8);
  CHECK (count_ticks (75.) == 4);

  /* grfa.f fills a polygon with lines of width 1, whatever the line width is */
  for (i = 1; i <= 10; i += 3)
    {
      open_inches ("p.png/PNG", 1.);
      cpgslw (i);
      cpgpt1 (5., 4., -4);
      measure_image (close_and_load ("p.png"), &width, &height);
      CHECK (width == 10 && height == 10);
    }

  /* a symbol on the edge of the viewport is whole */
  for (i = 0; i < 3; i++)
    {
      static const int kinds[] = { 16, 'H', -4 };
      int whole_width, whole_height;

      open_inches ("p.png/PNG", 5.);
      cpgpt1 (5., 4., kinds[i]);
      measure_image (close_and_load ("p.png"), &whole_width, &whole_height);
      open_inches ("p.png/PNG", 5.);
      cpgsvp (0.5, 0.8, 0.5, 0.8);
      cpgswin (0., 1., 0., 1.);
      cpgpt1 (0., 0., kinds[i]);
      cpgpt1 (-0.01, 0.9, kinds[i]);
      measure_image (close_and_load ("p.png"), &width, &height);
      CHECK (width == whole_width && height == whole_height);
    }

  for (i = 0; i < (int) (sizeof (drawn) / sizeof (drawn[0])); i++)
    {
      open_inches ("p.png/PNG", 10.);
      cpgpt1 (5., 4., drawn[i].symbol);
      measure_image (close_and_load ("p.png"), &width, &height);
      if (!near (width, drawn[i].width * grid + 1., 0.05 * drawn[i].width * grid)
          || !near (height, drawn[i].height * grid + 1., 0.05 * drawn[i].height * grid))
        {
          fprintf (stderr, "symbol %d of a PNG file\n", drawn[i].symbol);
          failures++;
        }
    }
}

/* How far a point is inside a box, whose corners go round it clockwise, or outside it
 * if it is negative */
static double
depth_in_box (const float xbox[4], const float ybox[4], double x, double y)
{
  double least = 1.e30;
  int i;

  for (i = 0; i < 4; i++)
    {
      const double dx = xbox[(i + 1) % 4] - xbox[i], dy = ybox[(i + 1) % 4] - ybox[i];

      least = MIN (least, ((x - xbox[i]) * dy - (y - ybox[i]) * dx) / hypot (dx, dy));
    }
  return least;
}

/* A white page */
static void
open_white_page (float character_height)
{
  open_inches ("w.png/PNG", character_height);
  cpgsfs (1);
  cpgrect (0., 10., 0., 8.);
}

/* pgptxt.f and pgmtxt.f fill the box of PGQTXT with the color of PGSTBG. The text is
 * written in that color, so that nothing else can be seen. */
static void
check_text_background (void)
{
  static const struct { const char *string; float angle, just; } texts[] = {
    { "H\\uH\\d", 0., 0. }, { "H\\uH\\d", 90., 0.5 }, { "HgH", 30., 0.5 }, { "\\u \\d ", 30., 0. }
  };
  const double pixel = 1. / 85.;
  float xbox[4], ybox[4];
  image_t image;
  int i, row, column, filled;

  for (i = 0; i < 4; i++)
    {
      int wrong = 0;

      open_white_page (10.);
      cpgstbg (0);
      cpgsci (0);
      cpgqtxt (5., 3., texts[i].angle, texts[i].just, texts[i].string, xbox, ybox);
      cpgptxt (5., 3., texts[i].angle, texts[i].just, texts[i].string);
      image = close_and_load ("w.png");

      filled = 0;
      for (row = 0; row < image.height; row++)
        for (column = 0; column < image.width; column++)
          {
            const int is_filled = white (image, column, row) < 0.5;
            const double depth = i == 3 ? -1. :
              depth_in_box (xbox, ybox, (column + 0.5) * pixel, (row + 0.5) * pixel);

            filled += is_filled;
            wrong += (depth > pixel && !is_filled) || (depth < -pixel && is_filled);
          }
      cairo_surface_destroy (image.surface);
      if (wrong > 0 || (filled > 0) != (i < 3))
        {
          fprintf (stderr, "background of '%s': %d pixels, %d are wrong\n",
                   texts[i].string, filled, wrong);
          failures++;
        }
    }

  /* pgiden.f and grmker.f do not fill it */
  open_white_page (5.);
  cpgstbg (0);
  cpgiden ();
  cpgpt1 (5., 3., 'H');
  image = close_and_load ("w.png");
  filled = 0;
  for (row = 0; row < image.height; row++)
    for (column = 0; column < image.width; column++)
      filled += white (image, column, row) < 0.5;
  cairo_surface_destroy (image.surface);
  CHECK (filled == 0);
}

/* In Giza's own style the height of a character follows the height of the page
 * and the font, and line styles have Giza's numbers */
static void
check_giza_style (void)
{
  float xch, wide, tall, x1, x2, y1, y2, xbox[4], ybox[4], length, script_length,
    unused;
  int ls;

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_GIZA) == 0);
  CHECK (cpgopen ("g.pdf/PDF") > 0);
  cpgpap (8., 1.);
  cpgqcs (1, &xch, &wide);
  cpgpap (4., 2.);
  cpgqcs (1, &xch, &tall);
  CHECK (near (tall, wide, 1.e-4));
  /* the ascent of a font whose size is 0.027 of the height */
  CHECK (tall > 0.5 * 0.027 * 8. && tall < 1.1 * 0.027 * 8.);
  cpgvstd ();
  cpgqvp (0, &x1, &x2, &y1, &y2);
  CHECK (near (x1, y1, 1.e-4));
  cpgsls (3);
  giza_get_line_style (&ls);
  CHECK (ls == GIZA_LS_LONG_DASH);

  /* the box of a string has no margin: its sides are at the ends of the string, and
   * it is on the baseline */
  cpgsvp (0., 1., 0., 1.);
  cpgswin (0., 4., 0., 8.);
  cpgsch (1.);
  cpglen (1, "HIH", &length, &unused);
  cpgqtxt (1., 1., 0., 0., "HIH", xbox, ybox);
  CHECK (near (xbox[0], 1., 1.e-4) && near (xbox[2], 1. + length, 1.e-4));
  CHECK (near (ybox[0], 1., 0.002));

  /* the mark of degrees is as small in a superscript as any character */
  cpgsch (20.);
  cpglen (1, "\\(2729)", &length, &unused);
  cpglen (1, "\\u\\(2729)\\d", &script_length, &unused);
  CHECK (near (script_length, 0.65 * length, 0.001));
  cpgclos ();
  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
}

int
main (void)
{
  unsetenv ("PGPLOT_BACKGROUND");
  unsetenv ("PGPLOT_FOREGROUND");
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
  check_character_height ("c.ps/CPS");
  check_character_height ("c.ps/VCPS");
  check_text ();
  check_scripts ();
  check_marks ();
  check_text_length ();
  check_text_box ();
  check_text_background ();
  check_font_size ();
  check_symbols ();
  check_symbols_on_edges ();
  check_axes ();
  check_dashes ("d.ps/CPS", 7.8);
  check_dashes ("d.ps/VCPS", 10.5);
  check_invalid_line_style ();
  check_invalid_line_width ();
  check_image_dashes ();
  check_png ();
  check_giza_style ();
  return failures != 0;
}
