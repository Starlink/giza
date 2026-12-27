/* giza - a scientific plotting library built on cairo
 *
 * Device specifications: PGPLOT's device names, abbreviations and /APPEND,
 * the list of available devices, and the names of the files written.
 */
#include "giza-private.h"
#include "giza-drivers-private.h"
#include "giza-driver-xw-private.h"
#include "check.h"

#include <cpgplot.h>
#include <giza.h>
#include <sys/stat.h>
#include <unistd.h>

#define DIR_NAME "test-device names.v2"

typedef struct
{
  const char *text;
  const char *file;
  const char *name;   /* NULL if no type is expected */
  int append;
  int status;
} parse_case_t;

static const parse_case_t cases[] = {
  { "x.ps/VCPS",              "x.ps",              "VCPS", 0, 0 },
  { "x.ps/vcps/APPEND",       "x.ps",              "VCPS", 1, 0 },
  { "/ps",                    "",                  "PS",   0, 0 },
  { "/VCP",                   "",                  "VCPS", 0, 0 },
  { "/P",                     "",                  NULL,   0, GIZA_DEVSPEC_AMBIGUOUS },
  { "x/GIF",                  "x",                 NULL,   0, GIZA_DEVSPEC_UNKNOWN },
  { "/APPEND",                "",                  NULL,   1, GIZA_DEVSPEC_NO_TYPE },
  { "out.v2/my plot.ps/cps",  "out.v2/my plot.ps", "CPS",  0, 0 },
  { "\"a/b.ps\"/PS",          "a/b.ps",            "PS",   0, 0 },
  { "dir/plot.svg",           "dir/plot.svg",      "SVG",  0, 0 },
  { "  x.png/tpng  ",         "x.png",             "TPNG", 0, 0 },
  /* the file extension gives the type, and the name is kept whole */
  { "Plot.PNG",               "Plot.PNG",          "PNG",  0, 0 },
  { "x.ps/APPEND",            "x.ps",              "CPS",  1, 0 },
  /* a .ps file is in color unless PS is named */
  { "plot.ps",                "plot.ps",           "CPS",  0, 0 },
  { "plot.ps/PS",             "plot.ps",           "PS",   0, 0 },
  /* blanks before /APPEND are not part of the type or the name */
  { "x.ps/PS /APPEND",        "x.ps",              "PS",   1, 0 },
  { "x.ps /APPEND",           "x.ps",              "CPS",  1, 0 },
  { "x.gif",                  "x.gif",             NULL,   0, GIZA_DEVSPEC_UNKNOWN },
  { "png",                    "png",               NULL,   0, GIZA_DEVSPEC_NO_TYPE },
  { "x.ps/",                  "x.ps",              NULL,   0, GIZA_DEVSPEC_NO_TYPE },
  { "",                       "",                  NULL,   0, GIZA_DEVSPEC_NO_TYPE },
  /* abbreviations */
  { "/vs",                    "",                  "VSVG", 0, 0 },
  { "/S",                     "",                  "SVG",  0, 0 },
  { "/t",                     "",                  "TPNG", 0, 0 },
  { "/V",                     "",                  NULL,   0, GIZA_DEVSPEC_AMBIGUOUS },
  { "/post",                  "",                  "PS",   0, 0 },
  { "/cairo",                 "",                  NULL,   0, GIZA_DEVSPEC_UNKNOWN },
#ifdef _GIZA_HAS_XW
  /* every name of the X window opens the same device */
  { "/X",                     "",                  "XWINDOW", 0, 0 },
  { "/xw",                    "",                  "XWINDOW", 0, 0 },
  { "/xwin",                  "",                  "XWINDOW", 0, 0 },
  { "/xs",                    "",                  "XSERVE",  0, 0 },
#else
  { "/xw",                    "",                  NULL,   0, GIZA_DEVSPEC_UNKNOWN },
  { "/xserve",                "",                  NULL,   0, GIZA_DEVSPEC_UNKNOWN },
#endif
};

static void
check_parsing (void)
{
  size_t i;

  for (i = 0; i < sizeof (cases) / sizeof (cases[0]); i++)
    {
      const parse_case_t *c = &cases[i];
      giza_device_spec_t spec;
      const int status = _giza_parse_device (c->text, &spec);
      const char *name = spec.kind ? spec.kind->name : NULL;
      const int ok = status == c->status && spec.append == c->append
        && strcmp (spec.file, c->file) == 0
        && (name && c->name ? strcmp (name, c->name) == 0 : name == c->name);

      if (!ok)
        fprintf (stderr, "\"%s\": status %d file \"%s\" name %s append %d\n",
                 c->text, status, spec.file, name ? name : "(null)", spec.append);
      CHECK (ok);
    }
}

/* Every device in the list can be opened by the name given */
static void
check_listing (void)
{
  int ndev, i, j;
  int found_vcps = 0, found_xw = 0;
  char seen[64][16];

  cpgqndt (&ndev);
  CHECK (ndev > 0 && ndev < 64);

  for (i = 1; i <= ndev && i < 64; i++)
    {
      char type[16], descr[64], spec_text[32];
      int tlen, dlen, inter;
      giza_device_spec_t spec;

      tlen = sizeof (type);
      dlen = sizeof (descr);
      cpgqdt (i, type, &tlen, descr, &dlen, &inter);
      CHECK (type[0] == '/');
      CHECK (tlen == (int) strlen (type));
      CHECK (dlen == (int) strlen (descr) && descr[0] == '(');
      CHECK (inter == 0 || inter == 1);

      snprintf (spec_text, sizeof (spec_text), "file%s", type);
      CHECK (_giza_parse_device (spec_text, &spec) == 0);
      CHECK (spec.kind && strcmp (spec.kind->name, type + 1) == 0);

      strcpy (seen[i], type);
      for (j = 1; j < i; j++)
        CHECK (strcmp (seen[j], type) != 0);
      found_vcps += strcmp (type, "/VCPS") == 0;
      found_xw += strcmp (type, "/XWINDOW") == 0;
      /* aliases are not listed */
      CHECK (strcmp (type, "/XSERVE") != 0 && strcmp (type, "/POSTSCRIPT") != 0);
    }
  CHECK (found_vcps == 1);
#ifdef _GIZA_HAS_XW
  CHECK (found_xw == 1);
#else
  CHECK (found_xw == 0);
#endif

  /* out of range, as pgqdt.f */
  {
    char type[16], descr[64];
    int tlen = sizeof (type), dlen = sizeof (descr), inter = -1;

    cpgqdt (ndev + 1, type, &tlen, descr, &dlen, &inter);
    CHECK (tlen == 0 && dlen == 0 && inter == 1);
    CHECK (type[0] == '\0' && descr[0] == '\0');
  }

  /* short buffers are not overrun: the strings are cut to fit */
  for (i = 1; i <= ndev; i++)
    {
      char type[9], descr[9];
      int tlen = 4, dlen = 6, inter;

      memset (type, '#', sizeof (type));
      memset (descr, '#', sizeof (descr));
      cpgqdt (i, type, &tlen, descr, &dlen, &inter);
      CHECK (tlen == 3 && type[3] == '\0' && type[4] == '#');
      CHECK (dlen == 5 && descr[5] == '\0' && descr[6] == '#');
    }
}

/* A name of the given number of letters, followed by the suffix */
static const char *
long_name (int letters, const char *suffix)
{
  static char name[600];

  memset (name, 'a', (size_t) letters);
  strcpy (name + letters, suffix);
  return name;
}

/* Names are refused, not cut short, when they are too long to hold.
 * The extension that gives the type does not count towards the length. */
static void
check_long_names (void)
{
  giza_device_spec_t spec;

  CHECK (_giza_parse_device (long_name (255, ".png"), &spec) == 0);
  CHECK (strcmp (spec.file, long_name (255, ".png")) == 0);
  CHECK (_giza_parse_device (long_name (256, ".png"), &spec)
         == GIZA_DEVSPEC_TOO_LONG);
  CHECK (spec.kind == NULL);
  CHECK (_giza_parse_device (long_name (255, "/png"), &spec) == 0);
  CHECK (_giza_parse_device (long_name (256, "/png"), &spec)
         == GIZA_DEVSPEC_TOO_LONG);
}

/* A name that is refused gives one message, however long it is */
static void
check_refused_names (void)
{
  const char *const endings[] = { ".png", "/png", ".xyz", "" };
  size_t i;
  int length;

  for (i = 0; i < sizeof (endings) / sizeof (endings[0]); i++)
    for (length = 250; length <= 270; length++)
      {
        const int saved = dup (STDERR_FILENO);
        char *messages;
        int opened;

        fflush (stderr);
        CHECK (freopen ("test-device-names.txt", "w", stderr) != NULL);
        opened = i >= 2 || length > 255
          ? giza_open_device (long_name (length, endings[i]), "unused") : 0;
        fflush (stderr);
        dup2 (saved, STDERR_FILENO);
        close (saved);

        messages = slurp ("test-device-names.txt");
        if (opened > 0 || count (messages, "\n") != (opened != 0))
          {
            fprintf (stderr, "%d characters and '%s': %s\n", length, endings[i],
                     messages);
            failures++;
          }
        free (messages);
      }
  remove ("test-device-names.txt");
}

/* The file, longer than a path component allows, that check_long_file writes in
 * a directory of its own */
static void
long_file (char dir[101], char name[300])
{
  memset (dir, 'd', 100);
  dir[100] = '\0';
  snprintf (name, 300, "%s/%s.svg", dir, long_name (152, ""));
}

/* Remove the files and directories that a run which failed has left, with the
 * names of either style of page */
static void
remove_leftovers (void)
{
  static const char *const files[] = {
    DIR_NAME "/my plot_0000.svg", DIR_NAME "/my plot_0001.svg",
    DIR_NAME "/my plot.svg", DIR_NAME "/my plot.svg_2",
    DIR_NAME "/my plot_0000.png", DIR_NAME "/my plot_0001.png",
    DIR_NAME "/my plot.png", DIR_NAME "/my plot.png_2",
    DIR_NAME "/Upper.PDF", DIR_NAME "/quoted.ps",
    "test-device-names-v.svg", "test-device-names-default.svg",
    "test-device-names-m.png", "test-device-names-m_0000.png",
    "test-device-names-m_0001.png", "test-device-names-c.ps",
    "test-device-names-p.ps", "test-device-names.in"
  };
  char dir[101], name[300];
  size_t i;

  for (i = 0; i < sizeof (files) / sizeof (files[0]); i++)
    remove (files[i]);
  rmdir (DIR_NAME);

  long_file (dir, name);
  remove (name);
  rmdir (dir);
}

static int
exists (const char *path)
{
  struct stat info;

  return stat (path, &info) == 0 && info.st_size > 0;
}

static void
check_type (const char *expected)
{
  char value[32];
  int length = sizeof (value);

  giza_query_device ("pgplot type", value, &length);
  CHECK (strcmp (value, expected) == 0);
}

/* Draw two pages on the device named */
static void
two_pages (const char *device)
{
  CHECK (giza_open_device (device, "unused") > 0);
  giza_move (0., 0.);
  giza_draw (1., 1.);
  giza_change_page ();
  giza_move (0., 1.);
  giza_draw (1., 0.);
  giza_close_device ();
}

static void
check_files (void)
{
  static const char *const written[] = {
    DIR_NAME "/my plot_0000.svg", DIR_NAME "/my plot_0001.svg",
    DIR_NAME "/my plot_0000.png", DIR_NAME "/my plot_0001.png",
    DIR_NAME "/Upper.PDF", DIR_NAME "/quoted.ps",
  };
  size_t i;
  char value[64];
  int length;

  mkdir (DIR_NAME, 0777);

  /* a dot in a directory name does not end the file name */
  two_pages (DIR_NAME "/my plot.svg");
  two_pages (DIR_NAME "/my plot.png/PNG");

  CHECK (giza_open_device (DIR_NAME "/Upper.PDF", "unused") > 0);
  check_type ("PDF");
  length = sizeof (value);
  giza_query_device ("type", value, &length);
  CHECK (strcmp (value, "/pdf") == 0);
  giza_change_page ();
  giza_close_device ();

  CHECK (giza_open_device ("\"" DIR_NAME "/quoted.ps\"/vcps/append", "unused") > 0);
  check_type ("VCPS");
  CHECK (Dev[id].append == 1);
  CHECK (Dev[id].type == GIZA_DEVICE_VPS);
  giza_change_page ();
  giza_close_device ();

  for (i = 0; i < sizeof (written) / sizeof (written[0]); i++)
    {
      CHECK (exists (written[i]));
      remove (written[i]);
    }
  CHECK (rmdir (DIR_NAME) == 0);

  /* /VSVG is a portrait SVG page */
  CHECK (giza_open_device ("test-device-names-v.svg/vsvg", "unused") > 0);
  check_type ("VSVG");
  CHECK (Dev[id].height > Dev[id].width);
  length = sizeof (value);
  giza_query_device ("type", value, &length);
  CHECK (strcmp (value, "/vsvg") == 0);
  giza_change_page ();
  giza_close_device ();
  CHECK (exists ("test-device-names-v.svg"));

  /* without a file name, the default is used */
  CHECK (giza_open_device ("/null", "unused") > 0);
  length = sizeof (value);
  giza_query_device ("device", value, &length);
  CHECK (strcmp (value, "unused") == 0);
  check_type ("NULL");
  giza_close_device ();

  /* an extension on its own takes the default name */
  CHECK (giza_open_device (".svg", "test-device-names-default") > 0);
  giza_change_page ();
  giza_close_device ();
  CHECK (exists ("test-device-names-default.svg"));

  CHECK (giza_open_device ("x/nosuch", "unused") <= 0);
  CHECK (giza_open_device ("/p", "unused") <= 0);
}

/* A name longer than a path component allows, so it spans directories */
static void
check_long_file (void)
{
  char dir[101], name[300], value[300];
  int length = sizeof (value);

  long_file (dir, name);
  CHECK (strlen (name) == 257);
  mkdir (dir, 0777);

  CHECK (giza_open_device (name, "unused") > 0);
  giza_query_device ("file", value, &length);
  CHECK (strcmp (value, name) == 0);
  giza_change_page ();
  giza_close_device ();
  CHECK (exists (name));
  remove (name);
  CHECK (rmdir (dir) == 0);
}

/* The files written for a movie, when ffmpeg cannot be run: the frames are
 * named without the extension that gave the type */
static void
check_movie (const char *device, int pages, const char *const *frames)
{
  int i;

  CHECK (giza_open_device (device, "unused") > 0);
  for (i = 0; i < pages; i++)
    {
      if (i > 0)
        giza_change_page ();
      giza_move (0., 0.);
      giza_draw (1., 1.);
    }
  giza_close_device ();

  for (i = 0; i < pages; i++)
    {
      CHECK (exists (frames[i]));
      remove (frames[i]);
    }
}

static void
check_movies (void)
{
  static const char *const one[] = { "test-device-names-m.png" };
  static const char *const two[] = {
    "test-device-names-m_0000.png", "test-device-names-m_0001.png"
  };
  const char *path = getenv ("PATH");
  char *saved = path ? strdup (path) : NULL;

  setenv ("PATH", "/nonexistent", 1);
  check_movie ("test-device-names-m.mp4", 1, one);
  check_movie ("test-device-names-m.mp4", 2, two);
  check_movie ("test-device-names-m/MP4", 1, one);
  check_movie ("test-device-names-m/MP4", 2, two);
  if (saved)
    setenv ("PATH", saved, 1);
  free (saved);
}

/* The C interface: cpgbeg closes what is open and returns 1, and cpgqinf
 * gives PGPLOT's names */
static void
check_cpgplot (void)
{
  char value[64];
  int length, id;

  CHECK (cpgopen ("/null") > 0);
  CHECK (cpgopen ("/null") > 0);
  CHECK (cpgbeg (0, "test-device-names-c.ps/vcps", 1, 1) == 1);
  cpgqid (&id);
  CHECK (id == 1);

  length = sizeof (value);
  cpgqinf ("TYPE", value, &length);
  CHECK (strcmp (value, "VCPS") == 0 && length == 4);

  length = sizeof (value);
  cpgqinf ("dev/type", value, &length);
  CHECK (strcmp (value, "test-device-names-c.ps/VCPS") == 0);
  CHECK (length == (int) strlen (value));

  /* a short buffer is not overrun */
  length = 8;
  cpgqinf ("DEV/TYPE", value, &length);
  CHECK (strcmp (value, "test-de") == 0 && length == 7);

  /* a name with a directory is quoted, as by grqdt.f, and can be reused */
  CHECK (cpgbeg (0, "./test-device-names-c.ps/vcps", 1, 1) == 1);
  length = sizeof (value);
  cpgqinf ("DEV/TYPE", value, &length);
  CHECK (strcmp (value, "\"./test-device-names-c.ps\"/VCPS") == 0);
  {
    giza_device_spec_t spec;

    CHECK (_giza_parse_device (value, &spec) == 0);
    CHECK (strcmp (spec.file, "./test-device-names-c.ps") == 0);
    CHECK (spec.kind && strcmp (spec.kind->name, "VCPS") == 0);
  }

  /* a name whose extension gave the type is reported whole */
  CHECK (cpgbeg (0, "test-device-names-c.ps", 1, 1) == 1);
  length = sizeof (value);
  cpgqinf ("FILE", value, &length);
  CHECK (strcmp (value, "test-device-names-c.ps") == 0);
  length = sizeof (value);
  cpgqinf ("DEV/TYPE", value, &length);
  CHECK (strcmp (value, "test-device-names-c.ps/CPS") == 0);
  cpgend ();

  CHECK (cpgbeg (0, "x/nosuch", 1, 1) != 1);
  CHECK (cpgbeg (0, "/null", 1, 1) == 1);
  cpgend ();
  remove ("test-device-names-c.ps");
}

/* "?" asks for the device, and asks again if the answer is not understood */
static void
check_prompt (void)
{
  FILE *fp = fopen ("test-device-names.in", "w");

  CHECK (fp != NULL);
  if (!fp)
    return;
  fputs ("x/nosuch\n\"test-device-names-p.ps\"/cps\n", fp);
  fclose (fp);

  CHECK (freopen ("test-device-names.in", "r", stdin) != NULL);
  CHECK (giza_open_device ("?", "unused") > 0);
  check_type ("CPS");
  giza_change_page ();
  giza_close_device ();
  CHECK (exists ("test-device-names-p.ps"));

  /* at the end of the input there is no device to open, also after an answer
   * that is not understood. The signal ends a program that asks for ever. */
  alarm (10);
  CHECK (giza_open_device ("?", "unused") <= 0);
  fp = fopen ("test-device-names.in", "w");
  CHECK (fp != NULL);
  if (fp)
    {
      fputs ("x/nosuch\n", fp);
      fclose (fp);
      CHECK (freopen ("test-device-names.in", "r", stdin) != NULL);
      CHECK (giza_open_device ("?", "unused") <= 0);
    }
  alarm (0);
  remove ("test-device-names.in");
}

int
main (void)
{
  remove_leftovers ();
  /* the names of the files are those of Giza's own style of page */
  giza_set_page_style (GIZA_PAGE_STYLE_GIZA);
  /* what a specification leaves open is not that of the user */
  unsetenv ("PGPLOT_DEV");
  unsetenv ("PGPLOT_TYPE");

  check_parsing ();
  check_listing ();
  check_long_names ();
  check_refused_names ();
  check_long_file ();
  check_movies ();
  check_files ();
  check_cpgplot ();
  check_prompt ();
  return failures;
}
