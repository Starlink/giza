/* giza - a scientific plotting library built on cairo
 *
 * The defaults of windows in the user's X defaults file: which of its lines counts, for which
 * XrmGetResource has the rules, and what a value gives a new window.
 */
#include "check.h"
#include "giza-private.h"
#include "giza-window-defaults.h"

#include <math.h>
#include <sys/stat.h>

#define DEFAULTS ".Xdefaults"
#define RESOURCES ".Xresources"

/* The home directory of this test */
static char home[] = "/tmp/giza-defaults-XXXXXX";

/*************************************************************
 *
 *  Which line counts
 *
 *************************************************************/

/* Whether the text of a file has a value for a property of a window, or none if that is NULL */
static int
gives (const char *text, const char *window, const char *property, const char *property_class,
       const char *value)
{
  char *found = _giza_find_default (text, window, property, property_class);
  const int is_good = found && value ? strcmp (found, value) == 0 : found == value;

  if (!is_good)
    fprintf (stderr, "%s of \"%s\" is %s%s%s, and not %s, in:\n%s\n", property, window,
             found ? "\"" : "", found ? found : "nothing", found ? "\"" : "",
             value ? value : "nothing", text);
  free (found);
  return is_good;
}

#define BACKGROUND(text, window, value) \
  gives (text, window, "background", "Background", value)

/* The rules of precedence */
static void
check_matching (void)
{
  static const char general_first[] = "giza*background: a\ngiza*xwindows2*background: b\n";
  static const char general_last[] = "giza*xwindows2*background: b\ngiza*background: a\n";

  CHECK (BACKGROUND ("giza*background: wheat", "xwindows", "wheat"));
  CHECK (BACKGROUND (general_first, "xwindows", "a"));
  CHECK (BACKGROUND (general_first, "xwindows2", "b"));
  CHECK (BACKGROUND (general_last, "xwindows", "a"));
  CHECK (BACKGROUND (general_last, "xwindows2", "b"));
  CHECK (BACKGROUND ("*background: a\ngiza*background: b\n", "xwindows", "b"));
  CHECK (BACKGROUND ("giza*background: b\n*background: a\n", "xwindows", "b"));
  CHECK (BACKGROUND ("Giza*Background: a\ngiza*background: b\n", "xwindows", "b"));
  CHECK (BACKGROUND ("giza*background: b\nGiza*Background: a\n", "xwindows", "b"));
  CHECK (BACKGROUND ("giza.?.background: a", "xwindows", "a"));
  CHECK (BACKGROUND ("giza.background: a", "xwindows", NULL));

  /* the last of two lines that are the same */
  CHECK (BACKGROUND ("giza*background: a\ngiza*background: b\n", "xwindows", "b"));
  CHECK (BACKGROUND ("giza*background: a\ngiza**.background: b\n", "xwindows", "b"));
  /* the first level at which two lines differ decides */
  CHECK (BACKGROUND ("giza*background: a\n*xwindows.background: b\n", "xwindows", "a"));
  CHECK (BACKGROUND ("giza*Background: a\nGiza.xwindows.background: b\n", "xwindows", "a"));
  CHECK (BACKGROUND ("giza.?.background: a\ngiza*xwindows.Background: b\n", "xwindows", "b"));
  CHECK (BACKGROUND ("giza*background: a\ngiza.?.Background: b\n", "xwindows", "b"));
  CHECK (BACKGROUND ("?*background: a\n*background: b\n", "xwindows", "a"));
  CHECK (BACKGROUND ("*giza.xwindows.background: a\ngiza*background: b\n", "xwindows", "b"));
  CHECK (BACKGROUND ("giza.xwindows*background: a\ngiza.xwindows.background: b\n", "xwindows",
                     "b"));
  CHECK (BACKGROUND (".giza.xwindows.background: a", "xwindows", "a"));
  CHECK (BACKGROUND ("*?*background: a", "xwindows", "a"));

  /* what is not for these windows */
  CHECK (BACKGROUND ("xterm*background: a", "xwindows", NULL));
  CHECK (BACKGROUND ("giza*xwindows2*background: a", "xwindows", NULL));
  CHECK (BACKGROUND ("giza*foreground: a", "xwindows", NULL));
  CHECK (BACKGROUND ("GIZA*background: a", "xwindows", NULL));
  CHECK (BACKGROUND ("giza*a*b*background: a", "a", NULL));
  CHECK (BACKGROUND ("giza.a.b.c.d.background: a", "a", NULL));
  CHECK (BACKGROUND ("giza*background*?: a", "xwindows", NULL));
  CHECK (BACKGROUND ("giza*xwindows*: a", "xwindows", NULL));

  /* a window without a name, and names that no line, or only one with a blank, can have */
  CHECK (BACKGROUND ("giza*background: a", "", "a"));
  CHECK (BACKGROUND ("giza.?.background: a", "", "a"));
  CHECK (BACKGROUND ("giza*xwindows*background: a", "", NULL));
  CHECK (BACKGROUND ("giza..background: a", "", NULL));
  CHECK (BACKGROUND ("giza*a.b*background: a", "a.b", NULL));
  CHECK (BACKGROUND ("giza*background: a", "a.b", "a"));
  CHECK (BACKGROUND ("giza*my plot*background: a", "my plot", "a"));
}

/* The lines that files have for the windows of GWM */
static void
check_gwm (void)
{
  CHECK (BACKGROUND ("Gwm*background: a", "xwindows", "a"));
  CHECK (BACKGROUND ("gwm.xwindows.Background: a", "xwindows", "a"));
  CHECK (gives ("gwm*xwindows*geometry: 600x450", "xwindows", "geometry", "Geometry", "600x450"));
  CHECK (BACKGROUND ("gwm*xwindows*background: a", "xwindows2", NULL));
  CHECK (BACKGROUND ("gwm.background: a", "xwindows", NULL));
  CHECK (BACKGROUND ("GWM*background: a", "xwindows", NULL));

  /* a line that names no program is worse */
  CHECK (BACKGROUND ("*background: a\ngwm*background: b\n", "xwindows", "b"));
  CHECK (BACKGROUND ("gwm*background: b\n*background: a\n", "xwindows", "b"));
  CHECK (BACKGROUND ("Gwm*background: b\n?.xwindows.background: a\n", "xwindows", "b"));
  CHECK (BACKGROUND ("gwm*background: a\nGwm*background: b\n", "xwindows", "a"));

  /* giza is better than gwm, wherever its line is, if they are alike otherwise */
  CHECK (BACKGROUND ("giza*background: a\ngwm*background: b\n", "xwindows", "a"));
  CHECK (BACKGROUND ("gwm*background: b\ngiza*background: a\n", "xwindows", "a"));
  CHECK (BACKGROUND ("Giza*background: a\nGwm*background: b\n", "xwindows", "a"));
  CHECK (BACKGROUND ("Giza*background: a\ngwm*background: b\n", "xwindows", "b"));
  CHECK (BACKGROUND ("giza*Background: a\ngwm*background: b\n", "xwindows", "b"));
  CHECK (BACKGROUND ("gwm*xwindows*background: b\ngiza*background: a\n", "xwindows", "b"));
  CHECK (BACKGROUND ("gwm*xwindows*background: b\ngiza*background: a\n", "xwindows2", "a"));
  CHECK (BACKGROUND ("gwm*background: a\ngwm*background: b\n", "xwindows", "b"));
}

/* The syntax of a file, and of a value */
static void
check_syntax (void)
{
  CHECK (gives (" \t giza*geometry \t : \t 600x450\n", "xwindows", "geometry", "Geometry",
                "600x450"));
  CHECK (BACKGROUND ("! giza*background: a\nxterm*background: b\ngiza*background\n", "xwindows",
                     NULL));
  CHECK (gives ("giza*title: a \\\nb\n", "xwindows", "title", "Title", "a b"));

  /* nothing that is not valid takes another line with it */
  CHECK (BACKGROUND ("giza*background\ngiza*background: b", "xwindows", "b"));
  CHECK (BACKGROUND ("giza*background \\\ngiza*background: b", "xwindows", "b"));
  CHECK (BACKGROUND ("! a comment \\\ngiza*background: b", "xwindows", "b"));
  CHECK (BACKGROUND ("  !giza*background: a\n\n \t \ngiza*background: b\n\n", "xwindows", "b"));
  CHECK (BACKGROUND ("#ifdef COLOR\ngiza*background: b\n#endif\n", "xwindows", "b"));
  CHECK (BACKGROUND (": a\n*: a\n.:\ngiza*background: b\n:\n", "xwindows", "b"));
  CHECK (BACKGROUND ("giza*background: b\n#include \"no such file\"\n#include \"", "xwindows",
                     "b"));
  /* the next line is part of the value */
  CHECK (BACKGROUND ("xterm*title: a\\\ngiza*background: b", "xwindows", NULL));
  CHECK (BACKGROUND ("giza *title: a\\\ngiza*background: b", "xwindows", NULL));
  /* blanks are only ignored before and after the whole name */
  CHECK (BACKGROUND ("giza *background: a", "xwindows", NULL));
  CHECK (BACKGROUND ("giza* background: a", "xwindows", NULL));

  CHECK (BACKGROUND ("giza*background:", "xwindows", ""));
  CHECK (BACKGROUND ("giza*background:a:b ! c", "xwindows", "a:b ! c"));
  CHECK (BACKGROUND ("giza*background: a \t\n", "xwindows", "a \t"));
  CHECK (BACKGROUND ("giza*background: \\\n \t\\\n\t a", "xwindows", "a"));
  CHECK (BACKGROUND ("giza*background: \\ a", "xwindows", " a"));
  CHECK (BACKGROUND ("giza*background: \\\ta", "xwindows", "\ta"));
  CHECK (BACKGROUND ("giza*background: a\\nb\\\\nc\\d", "xwindows", "a\nb\\ncd"));
  CHECK (BACKGROUND ("giza*background: \\101\\1012\\10\\18\\1", "xwindows", "AA210181"));
  CHECK (BACKGROUND ("giza*background: a\\000b", "xwindows", "a"));
  CHECK (BACKGROUND ("giza*background: a\\", "xwindows", "a"));
  CHECK (BACKGROUND ("giza*background: a\\\\\nb", "xwindows", "a\\"));
  CHECK (BACKGROUND ("giza*background: \xe9\r\n", "xwindows", "\xe9\r"));
}

/*************************************************************
 *
 *  What a window gets
 *
 *************************************************************/

/* Writes a file in the home directory */
static void
write_home (const char *name, const char *text)
{
  FILE *file = fopen (name, "w");

  CHECK (file && fputs (text, file) >= 0 && fclose (file) == 0);
}

/* What a program asks for if it has chosen nothing. The colors are those of the environment. */
static giza_screen_make_t
usual (const char *name)
{
  giza_screen_make_t make;

  memset (&make, 0, sizeof (make));
  snprintf (make.window.name, sizeof (make.window.name), "%s", name);
  make.window.width = 780;
  make.window.height = 512;
  make.window.background[2] = 0.5;
  make.window.foreground[0] = 0.5;
  return make;
}

/* What such a window gets from a file with some lines, after which "said" has what was written to
 * the error output */
static char *said;

static giza_screen_make_t
apply_to (giza_screen_make_t make)
{
  free (said);
  catch_messages ();
  _giza_apply_window_defaults (&make);
  said = caught_messages ();
  CHECK (said && strcmp (said, _giza_unusable_defaults ()) == 0);
  return make;
}

static giza_screen_make_t
apply (const char *text)
{
  write_home (DEFAULTS, text);
  return apply_to (usual ("xwindows"));
}

static int
has_said (const char *text)
{
  if (said && strcmp (said, text) == 0)
    return 1;
  fprintf (stderr, "it has written: %s\n", said ? said : "nothing");
  return 0;
}

/* Whether that is a line about a value which cannot be used */
static int
complains (const char *property, const char *value)
{
  char line[400];

  snprintf (line, sizeof (line), "giza-window: The value \"%s\" of %s in %s/" DEFAULTS
            " cannot be used\n", value, property, home);
  return has_said (line);
}

static int
is_colour (const double colour[3], int red, int green, int blue)
{
  if (fabs (255. * colour[0] - red) < 1.e-3 && fabs (255. * colour[1] - green) < 1.e-3
      && fabs (255. * colour[2] - blue) < 1.e-3)
    return 1;
  fprintf (stderr, "the color is %g %g %g\n", 255. * colour[0], 255. * colour[1],
           255. * colour[2]);
  return 0;
}

/* All properties, and those that were chosen */
static void
check_properties (void)
{
  static const char all[] = "giza*geometry: 600x450+30-0\ngiza*background: Yellow\n"
    "giza*foreground: #336699\ngiza*title: A \\\ntitle\ngiza*iconic: True\n";
  giza_screen_make_t make = apply (all);

  CHECK (make.window.width == 600 && make.window.height == 450 && !make.has_position);
  CHECK (is_colour (make.window.background, 255, 255, 0));
  CHECK (is_colour (make.window.foreground, 0x33, 0x66, 0x99));
  CHECK (strcmp (make.window.title, "A title") == 0);
  CHECK (make.is_iconic);
  CHECK (has_said (""));

  make = usual ("xwindows");
  make.window.chosen = GIZA_CHOSEN_WIDTH | GIZA_CHOSEN_FOREGROUND;
  strcpy (make.window.title, "Mine");
  make = apply_to (make);
  CHECK (make.window.width == 780 && make.window.height == 450);
  CHECK (is_colour (make.window.background, 255, 255, 0));
  CHECK (make.window.foreground[0] == 0.5 && strcmp (make.window.title, "Mine") == 0);
  make = usual ("xwindows");
  make.window.chosen = GIZA_CHOSEN_HEIGHT | GIZA_CHOSEN_BACKGROUND;
  make = apply_to (make);
  CHECK (make.window.width == 600 && make.window.height == 512);
  CHECK (make.window.background[2] == 0.5);
  CHECK (is_colour (make.window.foreground, 0x33, 0x66, 0x99));

  /* nothing for this window */
  make = apply ("giza*xwindows2*geometry: 600x450\nxterm*background: yellow\n"
                "giza*borderWidth: 3\n");
  CHECK (make.window.width == 780 && make.window.height == 512 && !make.has_position);
  CHECK (make.window.background[2] == 0.5 && make.window.foreground[0] == 0.5);
  CHECK (make.window.title[0] == '\0' && !make.is_iconic);
  CHECK (has_said (""));
}

/* A file that has served for many programs. Only the lines for all of them, and those for giza,
 * count. */
static void
check_other_programs (void)
{
  static const char lines[] = "! my defaults\n"
    "*background:\tgrey\n*geometry: 80x24\n*font: 9x15\n"
    "XTerm*VT100.translations: #override \\n\\\n"
    "  <Key>F1: string(\"giza*background: red\") \\n\\\n"
    "  <Key>F2: insert()\n"
    "xterm*background: black\nxterm*geometry: 80x50+0+0\nxterm*title: a terminal\n"
    "Emacs.geometry: 100x60\nemacs*iconic: true\nxclock*geometry: -0+0\n"
    "#ifdef COLOR\n*customization: -color\n#endif\n"
    "NoColon giza*background red\n: red\n\n"
    "Netscape*foreground: \\\n    blue\n";
  giza_screen_make_t make = apply (lines);
  double grey[3];

  CHECK (_giza_read_window_colour ("grey", grey) == 0);
  CHECK (memcmp (make.window.background, grey, sizeof (grey)) == 0);
  CHECK (make.window.width == 80 && make.window.height == 24 && !make.has_position);
  CHECK (make.window.foreground[0] == 0.5 && make.window.foreground[1] == 0.);
  CHECK (make.window.title[0] == '\0' && !make.is_iconic);
  CHECK (has_said (""));
}

/* A geometry, as xmake of Starlink reads it. What it leaves out is that of 800x600+0+0. */
static void
check_geometry (void)
{
  static const struct { const char *text; int width, height, has_place, x, y; } places[] = {
    { "600x450", 600, 450, 0, 0, 0 },
    { "=600X450+10+20", 600, 450, 1, 10, 20 },
    { "+10+20", 800, 600, 1, 10, 20 },
    { "+10", 800, 600, 1, 10, 0 },
    { "600", 600, 600, 0, 0, 0 },
    { "x450", 800, 450, 0, 0, 0 },
    { "x450+7+8", 800, 450, 1, 7, 8 },
    { "600+7+8", 600, 600, 1, 7, 8 },
    { "600x450+-10++20", 600, 450, 1, -10, 20 },
    { "600x450+0+-3", 600, 450, 1, 0, -3 },
    { "600x450-0+0", 600, 450, 0, 0, 0 },
    { "600x450+5-7", 600, 450, 0, 0, 0 },
    { "600x450--5-+7", 600, 450, 0, 0, 0 },
    { "-5", 800, 600, 0, 0, 0 },
    { "", 800, 600, 0, 0, 0 }
  };
  static const char *const wrong[] = {
    "80x99999999", "99999999999999999999x80", "0x0", "600x", "600xa", "600x450+", "600x450+10+",
    "600x450+10+20+30", "600x450 ", "600x-450", "600*450", "large", "16000x16000", "600x450+a+b"
  };
  giza_screen_make_t make;
  char text[100];
  size_t i;

  for (i = 0; i < sizeof (places) / sizeof (places[0]); i++)
    {
      snprintf (text, sizeof (text), "giza*geometry:%s\n", places[i].text);
      make = apply (text);
      if (make.window.width != places[i].width || make.window.height != places[i].height
          || make.has_position != places[i].has_place || make.x != places[i].x
          || make.y != places[i].y || !has_said (""))
        {
          fprintf (stderr, "%s gives %dx%d, %d: %d %d\n", places[i].text, make.window.width,
                   make.window.height, make.has_position, make.x, make.y);
          failures++;
        }
    }
  for (i = 0; i < sizeof (wrong) / sizeof (wrong[0]); i++)
    {
      snprintf (text, sizeof (text), "giza*geometry:%s\n", wrong[i]);
      make = apply (text);
      CHECK (make.window.width == 780 && make.window.height == 512 && !make.has_position);
      CHECK (complains ("geometry", wrong[i]));
    }

  /* a side that was chosen is not that of the file, whatever this has */
  write_home (DEFAULTS, "giza*geometry: 99999999x450+1+2\n");
  make = usual ("xwindows");
  make.window.chosen = GIZA_CHOSEN_WIDTH;
  make = apply_to (make);
  CHECK (make.window.width == 780 && make.window.height == 450 && make.has_position);
  make.window.width = GIZA_MAX_SCREEN_SIDE;
  make.window.height = 512;
  make.window.chosen = GIZA_CHOSEN_WIDTH;
  write_home (DEFAULTS, "giza*geometry: 100x16000\n");
  make = apply_to (make);
  CHECK (make.window.width == GIZA_MAX_SCREEN_SIDE && make.window.height == 512);
  CHECK (complains ("geometry", "100x16000"));

  /* a place that was chosen */
  write_home (DEFAULTS, "giza*geometry: 600x450+1+2\n");
  make = usual ("xwindows");
  make.has_position = 1;
  make.x = 50;
  make = apply_to (make);
  CHECK (make.window.width == 600 && make.x == 50 && make.y == 0);
  /* nothing of the value is needed */
  write_home (DEFAULTS, "giza*geometry: wrong\n");
  make.window.chosen = GIZA_CHOSEN_WIDTH | GIZA_CHOSEN_HEIGHT;
  apply_to (make);
  CHECK (has_said (""));
}

/* Colors, as XParseColor reads them. With # the digits are the highest ones of 16 bits, and with
 * rgb: they are a fraction. A screen shows 8 bits. */
static void
check_colours (void)
{
  static const struct { const char *text; int red, green, blue; } colours[] = {
    { "white", 255, 255, 255 }, { "Cyan", 0, 255, 255 },
    { "#336699", 0x33, 0x66, 0x99 }, { "#FFFFFF", 255, 255, 255 }, { "#fff", 240, 240, 240 },
    { "#3a7", 0x30, 0xa0, 0x70 }, { "#123456789", 0x12, 0x45, 0x78 },
    { "#123456789abc", 0x12, 0x56, 0x9a }, { "rgb:f/8/0", 255, 0x88, 0 },
    { "RGB:Ff/80/01", 255, 0x80, 1 }, { "rgb:fff/800/001", 255, 0x80, 0 },
    { "rgb:ffff/8000/1", 255, 0x80, 0x11 }
  };
  static const char *const wrong[] = {
    "no such color", "", "#", "#ff", "#fffff", "#33669g", "#1234567890123", "#0x1234",
    "rgb:f/f", "rgb:f/f/", "rgb:f/f/f/f", "rgb:12345/0/0", "rgb://", "rgb:g/0/0", "rgb:f f f",
    "rgbi:1/1/1"
  };
  giza_screen_make_t make;
  char text[100];
  size_t i;

  for (i = 0; i < sizeof (colours) / sizeof (colours[0]); i++)
    {
      snprintf (text, sizeof (text), "giza*foreground: %s\n", colours[i].text);
      make = apply (text);
      if (!is_colour (make.window.foreground, colours[i].red, colours[i].green, colours[i].blue)
          || !has_said (""))
        {
          fprintf (stderr, "that is %s\n", colours[i].text);
          failures++;
        }
    }
  for (i = 0; i < sizeof (wrong) / sizeof (wrong[0]); i++)
    {
      snprintf (text, sizeof (text), "giza*background: %s\n", wrong[i]);
      make = apply (text);
      CHECK (make.window.background[2] == 0.5 && make.window.background[0] == 0.);
      CHECK (complains ("background", wrong[i]));
    }
}

/* The words that the X toolkit takes for a Boolean, and what is written about other values */
static void
check_words (void)
{
  static const struct { const char *text; int is_iconic; } words[] = {
    { "true", 1 }, { "Yes", 1 }, { "ON", 1 }, { "1", 1 }, { "false", 0 }, { "No", 0 },
    { "oFF", 0 }, { "0", 0 }
  };
  char text[2000], *line;
  size_t i;

  for (i = 0; i < sizeof (words) / sizeof (words[0]); i++)
    {
      snprintf (text, sizeof (text), "giza*iconic: %s\n", words[i].text);
      CHECK (apply (text).is_iconic == words[i].is_iconic && has_said (""));
    }
  CHECK (!apply ("giza*iconic: 2\n").is_iconic && complains ("iconic", "2"));

  /* one line for each, whatever is in the value */
  CHECK (!apply ("giza*iconic: a\\nb\\033[1m\n").is_iconic && complains ("iconic", "a?b?[1m"));
  apply ("giza*iconic: a\ngiza*background: b\ngiza*foreground: c\ngiza*geometry: d\n");
  CHECK (count (said, "\n") == 4 && count (said, "cannot be used\n") == 4);
  memset (text, 'a', sizeof (text));
  memcpy (text, "giza*iconic:", 12);
  text[sizeof (text) - 1] = '\0';
  apply (text);
  line = strchr (said, '\n');
  CHECK (line && line[1] == '\0' && strlen (said) < 300 && strstr (said, "aaa...\" of iconic"));

  /* a title that is too long loses its end */
  memcpy (text, "giza*title: ", 12);
  CHECK (strlen (apply (text).window.title) == GIZA_MAX_DEVSTRING - 1 && has_said (""));
}

/*************************************************************
 *
 *  Which files are read
 *
 *************************************************************/

static int
has_width (int width)
{
  const giza_screen_make_t make = apply_to (usual ("xwindows"));

  if (make.window.width == width && has_said (""))
    return 1;
  fprintf (stderr, "the width is %d and not %d\n", make.window.width, width);
  return 0;
}

static void
check_files (void)
{
  static const char line[] = "giza*geometry: 300x200\n";
  const size_t most = 1048576, half = most / 2;
  char name[100], text[100], *large = malloc (most + 2);
  int i;

  /* the second file counts only without the first one */
  unlink (DEFAULTS);
  CHECK (has_width (780));
  write_home (RESOURCES, "giza*geometry: 400x300\n");
  CHECK (has_width (400));
  write_home (DEFAULTS, "");
  CHECK (has_width (780));
  write_home (DEFAULTS, line);
  CHECK (has_width (300));
  unlink (RESOURCES);

  /* others are included in the place of the line, and are found from the file that has it */
  CHECK (mkdir ("more", 0700) == 0);
  write_home ("more/a", "giza*geometry: 401x300\n#include \"b\"");
  write_home ("more/b", "giza*geometry: 402x300");
  write_home (DEFAULTS, "giza*geometry: 400x300\n # include \t \"more/a\" and more\n");
  CHECK (has_width (402));
  write_home (DEFAULTS, "#include \"more/a\"\ngiza*geometry: 400x300\n");
  CHECK (has_width (400));
  snprintf (text, sizeof (text), "#include \"%s/more/b\"\n", home);
  write_home (DEFAULTS, text);
  CHECK (has_width (402));
  write_home (DEFAULTS, "giza*geometry: 300x200\n#include \"b\"\n#include \"more\"\n"
              "#include \"\"\n#include \"more/a\n#include more/a\n#includes \"more/a\"\n");
  CHECK (has_width (300));
  write_home ("more/b", "giza*geometry: wrong");
  apply_to (usual ("xwindows"));
  snprintf (text, sizeof (text), "in %s/more/b cannot be used\n", home);
  CHECK (strstr (said, text) == NULL);
  write_home (DEFAULTS, "#include \"more/b\"\n");
  apply_to (usual ("xwindows"));
  CHECK (strstr (said, text) != NULL);

  /* eight deep, and with an end if a file includes itself */
  for (i = 1; i <= 9; i++)
    {
      snprintf (name, sizeof (name), "more/%d", i);
      snprintf (text, sizeof (text), "giza*geometry: %dx300\n#include \"%d\"\n", 400 + i, i + 1);
      write_home (name, text);
    }
  write_home (DEFAULTS, "#include \"more/1\"\n");
  CHECK (has_width (408));
  write_home (DEFAULTS, "#include \".Xdefaults\"\n#include \".Xdefaults\"\n"
              "#include \".Xdefaults\"\n#include \".Xdefaults\"\n"
              "giza*geometry: 300x200\n");
  CHECK (has_width (300));

  /* what is no regular file, or a large one */
  unlink (DEFAULTS);
  CHECK (mkfifo (DEFAULTS, 0600) == 0);
  CHECK (has_width (780));
  unlink (DEFAULTS);
  CHECK (large != NULL);
  if (large)
    {
      memset (large, '\n', most + 1);
      large[most + 1] = '\0';
      memcpy (large, line, strlen (line));
      write_home (DEFAULTS, large);
      CHECK (has_width (780));
      large[most] = '\0';
      write_home (DEFAULTS, large);
      CHECK (has_width (300));

      /* all files together, one that is included twice for each time */
      write_home (DEFAULTS, "#include \"more/a\"\ngiza*geometry: 400x300\n#include \"more/a\"\n");
      large[half] = '\0';
      write_home ("more/a", large);
      CHECK (has_width (400));
      large[half - 100] = '\0';
      write_home ("more/a", large);
      CHECK (has_width (300));
    }
  free (large);

  /* the system says that there is no home */
  unsetenv ("HOME");
  CHECK (has_width (780));
  setenv ("HOME", home, 1);
}

/* Leaves nothing in the home directory */
static void
clean_up (void)
{
  static const char *const names[] = { DEFAULTS, "messages.txt", "more/a", "more/b" };
  char name[20];
  size_t i;

  for (i = 0; i < sizeof (names) / sizeof (names[0]); i++)
    unlink (names[i]);
  for (i = 1; i <= 9; i++)
    {
      snprintf (name, sizeof (name), "more/%d", (int) i);
      unlink (name);
    }
  rmdir ("more");
  CHECK (chdir ("/") == 0 && rmdir (home) == 0);
}

int
main (void)
{
  if (!mkdtemp (home) || chdir (home) != 0)
    {
      perror (home);
      return 1;
    }
  setenv ("HOME", home, 1);
  check_matching ();
  check_gwm ();
  check_syntax ();
  check_properties ();
  check_other_programs ();
  check_geometry ();
  check_colours ();
  check_words ();
  check_files ();
  free (said);
  clean_up ();
  return failures;
}
