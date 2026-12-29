/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test the variables of PGPLOT that give what a program leaves open: PGPLOT_DEV and
 * PGPLOT_TYPE for the device, and PGPLOT_ENVOPT for the box of cpgenv */
#include <unistd.h>
#include <cpgplot.h>
#include <giza.h>

#include "giza-private.h"
#include "check.h"

#define FILE_1 "test-pgplot-defaults-1.png"
#define FILE_2 "test-pgplot-defaults-2.png"
/* one whose name gives no type, and is not that of the program */
#define FILE_3 "test-pgplot-defaults-3"
#define ANSWERS "test-pgplot-defaults.in"
#define MESSAGES "test-pgplot-defaults.txt"

/* Set a variable, or remove it if there is no value */
static void
set_variable (const char *name, const char *value)
{
  if (value)
    setenv (name, value, 1);
  else
    unsetenv (name);
}

/* The type that a specification gives with a value of PGPLOT_TYPE */
static const struct
{
  const char *value, *text;
  const char *file, *type;    /* no type if the specification is refused */
  int extension;              /* the length of an ending that gives the type */
} types[] = {
  { NULL,     "plot",          "plot",          NULL, 0 },
  { "PNG",    "plot",          "plot",          "PNG", 0 },
  { "vcps",   "plot",          "plot",          "VCPS", 0 },
  { "VCP  ",  "plot",          "plot",          "VCPS", 0 },
  { "  ",     "plot",          "plot",          NULL, 0 },
  { "PNG",    "\"plot\"",      "plot",          "PNG", 0 },
  { "PNG",    "plot/APPEND",   "plot",          "PNG", 0 },
  /* an ending that gives no type is a part of the name */
  { "PNG",    "plot.v2",       "plot.v2",       "PNG", 0 },
  { "PNG",    "dir/plot.v2",   "dir/plot.v2",   "PNG", 0 },
  /* the name gives the type */
  { "PNG",    "plot/PS",       "plot",          "PS", 0 },
  { "PNG",    "plot.svg",      "plot.svg",      "SVG", 4 },
  { "PNG",    "plot/nosuch",   "plot",          NULL, 0 },
  { "PNG",    "plot/",         "plot",          NULL, 0 },
  /* the variable gives none */
  { "nosuch", "plot",          "plot",          NULL, 0 },
  { "V",      "plot",          "plot",          NULL, 0 },
  { "nosuch", "plot/PNG",      "plot",          "PNG", 0 },
  { "nosuch", "plot.png",      "plot.png",      "PNG", 4 }
};

static void
check_types (void)
{
  char name[300];
  giza_device_spec_t spec;
  size_t i;

  for (i = 0; i < sizeof (types) / sizeof (types[0]); i++)
    {
      int status;

      set_variable ("PGPLOT_TYPE", types[i].value);
      status = _giza_parse_device (types[i].text, &spec);
      if ((status == 0) != (types[i].type != NULL)
          || (spec.kind != NULL) != (types[i].type != NULL)
          || (spec.kind && strcmp (spec.kind->name, types[i].type) != 0)
          || strcmp (spec.file, types[i].file) != 0
          || spec.extension != types[i].extension)
        {
          fprintf (stderr, "'%s' with '%s': status %d, file '%s', type %s\n",
                   types[i].text, types[i].value ? types[i].value : "", status,
                   spec.file, spec.kind ? spec.kind->name : "none");
          failures++;
        }
    }

  /* the name is held whole or refused */
  set_variable ("PGPLOT_TYPE", "PNG");
  memset (name, 'a', sizeof (name));
  name[255] = '\0';
  CHECK (_giza_parse_device (name, &spec) == 0 && strcmp (spec.file, name) == 0);
  name[255] = 'a';
  name[256] = '\0';
  CHECK (_giza_parse_device (name, &spec) == GIZA_DEVSPEC_TOO_LONG && !spec.kind);
  memcpy (name + 252, ".xyz", 5);
  CHECK (_giza_parse_device (name, &spec) == GIZA_DEVSPEC_TOO_LONG && !spec.kind);
  set_variable ("PGPLOT_TYPE", NULL);
}

/* The device that is open: its name and type, or an empty string */
static const char *
open_device (const char *device)
{
  static char name[300];
  int length = sizeof (name);

  name[0] = '\0';
  if (cpgopen (device) > 0)
    {
      cpgqinf ("DEV/TYPE", name, &length);
      cpgclos ();
    }
  return name;
}

static int
opens (const char *device, const char *expected)
{
  const char *name = open_device (device);

  if (strcmp (name, expected) != 0)
    fprintf (stderr, "'%s' opens '%s', not '%s'\n", device, name, expected);
  return strcmp (name, expected) == 0;
}

/* Let the standard input have some answers */
static void
set_answers (const char *answers)
{
  FILE *fp = fopen (ANSWERS, "w");

  CHECK (fp != NULL);
  if (fp)
    {
      fputs (answers, fp);
      fclose (fp);
    }
  CHECK (freopen (ANSWERS, "r", stdin) != NULL);
}

/* The device that is open after some answers to "?", which must be all read */
static int
answers_open (const char *answers, const char *expected)
{
  int same;

  set_answers (answers);
  same = opens ("?", expected);
  return same && getchar () == EOF;
}

static void
check_devices (void)
{
  set_variable ("PGPLOT_DEV", FILE_1 "/TPNG");
  CHECK (opens ("", FILE_1 "/TPNG"));
  CHECK (opens ("   ", FILE_1 "/TPNG"));
  CHECK (opens (FILE_2 "/PNG", FILE_2 "/PNG"));
  CHECK (opens (FILE_2, FILE_2 "/PNG"));
  CHECK (giza_open_device (NULL, "unused") <= 0);

  /* an empty answer stands for it too */
  CHECK (answers_open ("\n", FILE_1 "/TPNG"));
  CHECK (answers_open ("  \n", FILE_1 "/TPNG"));
  CHECK (answers_open ("?\n\n", FILE_1 "/TPNG"));
  CHECK (answers_open (FILE_2 "/PNG\n", FILE_2 "/PNG"));

  /* the type can come from the other variable */
  set_variable ("PGPLOT_DEV", FILE_3);
  CHECK (opens ("", ""));
  set_variable ("PGPLOT_TYPE", "VCPS");
  CHECK (opens ("", FILE_3 "/VCPS"));
  CHECK (answers_open ("\n", FILE_3 "/VCPS"));
  CHECK (answers_open (FILE_3 "\n", FILE_3 "/VCPS"));

  /* it is a device and not a question */
  set_variable ("PGPLOT_TYPE", NULL);
  set_variable ("PGPLOT_DEV", "?");
  CHECK (answers_open ("", ""));
  CHECK (opens ("", ""));
  set_variable ("PGPLOT_DEV", "x/nosuch");
  CHECK (opens ("", ""));
  CHECK (answers_open ("\n" FILE_2 "/PNG\n", FILE_2 "/PNG"));

  /* without the variable a device has to be named, whatever the type is */
  set_variable ("PGPLOT_DEV", NULL);
  set_variable ("PGPLOT_TYPE", "PNG");
  CHECK (opens ("", ""));
  CHECK (opens ("  ", ""));
  set_variable ("PGPLOT_TYPE", NULL);
}

/* An answer that starts with a question mark asks for the list and names no device, also
 * if a type for it is set. The device after it is drawn on, and has the only file. */
static void
check_list (void)
{
  static const char *const answers[] = {
    "?\n" FILE_2 "/PNG\n", "??\n" FILE_2 "/PNG\n", "?/PNG\n" FILE_2 "/PNG\n",
    "? " FILE_1 "/PNG\n" FILE_2 "/PNG\n"
  };
  static const char *const wrong[] = { "?", "??", "?.png", "??.png", "? " FILE_1 };
  size_t i, j;

  set_variable ("PGPLOT_TYPE", "PNG");
  for (i = 0; i < sizeof (answers) / sizeof (answers[0]); i++)
    {
      const int saved = dup (STDOUT_FILENO);
      char *text;
      int opened;

      remove (FILE_1);
      remove (FILE_2);
      set_answers (answers[i]);
      fflush (stdout);
      CHECK (freopen (MESSAGES, "w", stdout) != NULL);
      opened = cpgopen ("?");
      cpgenv (0.f, 1.f, 0.f, 1.f, 0, 0);
      cpgclos ();
      fflush (stdout);
      dup2 (saved, STDOUT_FILENO);
      close (saved);

      CHECK (opened > 0 && access (FILE_2, F_OK) == 0);
      text = slurp (MESSAGES);
      if (count (text, "/PNG ") != 1 || count (text, "Graphics device/type") != 2)
        {
          fprintf (stderr, "answers '%s': the list is shown %d times\n", answers[i],
                   count (text, "/PNG "));
          failures++;
        }
      free (text);
      for (j = 0; j < sizeof (wrong) / sizeof (wrong[0]); j++)
        if (remove (wrong[j]) == 0)
          {
            fprintf (stderr, "answers '%s': there is a file '%s'\n", answers[i], wrong[j]);
            failures++;
          }
      CHECK (access (FILE_1, F_OK) != 0);
    }
  set_variable ("PGPLOT_TYPE", NULL);
}

/* The message says which variable has a wrong value */
static void
check_messages (void)
{
  const int saved = dup (STDERR_FILENO);
  char *messages;

  fflush (stderr);
  CHECK (freopen (MESSAGES, "w", stderr) != NULL);
  set_variable ("PGPLOT_TYPE", "nosuch");
  cpgopen ("plot");
  set_variable ("PGPLOT_TYPE", NULL);
  fflush (stderr);
  dup2 (saved, STDERR_FILENO);
  close (saved);

  messages = slurp (MESSAGES);
  CHECK (count (messages, "\n") == 1 && count (messages, "PGPLOT_TYPE") == 1
         && count (messages, "nosuch") == 1 && count (messages, "\"plot\"") == 1);
  free (messages);
}

/* Draw a box in a file */
enum { WITH_CPGENV, WITH_GIZA, WITH_CPGBOX };

static void
draw_box (const char *file, int routine, int axis, const char *options)
{
  char device[80];

  snprintf (device, sizeof (device), "%s/PNG", file);
  CHECK (cpgopen (device) > 0);
  if (routine == WITH_GIZA)
    giza_set_environment (-1., 3., -2., 5., 0, axis);
  else
    cpgenv (-1.f, 3.f, -2.f, 5.f, 0, axis);
  if (routine == WITH_CPGBOX)
    cpgbox (options, 0.f, 0, options, 0.f, 0);
  cpgclos ();
}

static int
same_pictures (void)
{
  FILE *a = fopen (FILE_1, "rb"), *b = fopen (FILE_2, "rb");
  int c = 0, d = a && b ? 0 : -1;

  while (c == d && c != EOF)
    {
      c = getc (a);
      d = getc (b);
    }
  if (a)
    fclose (a);
  if (b)
    fclose (b);
  return c == d;
}

/* The box of cpgenv with a value of PGPLOT_ENVOPT is that of cpgbox with some options */
static int
box_has (int routine, int axis, const char *value, const char *options)
{
  set_variable ("PGPLOT_ENVOPT", value);
  draw_box (FILE_1, routine, axis, NULL);
  set_variable ("PGPLOT_ENVOPT", NULL);
  draw_box (FILE_2, WITH_CPGBOX, -2, options);
  return same_pictures ();
}

static void
check_boxes (void)
{
  CHECK (box_has (WITH_CPGENV, 0, NULL, "BCNST"));
  CHECK (!box_has (WITH_CPGENV, 0, NULL, "BCNSTI"));
  CHECK (box_has (WITH_CPGENV, 0, "I", "BCNSTI"));
  CHECK (box_has (WITH_CPGENV, 0, "p", "BCNSTP"));
  CHECK (box_has (WITH_CPGENV, 0, "IV", "BCNSTIV"));
  CHECK (box_has (WITH_CPGENV, 0, "  ", "BCNST"));
  CHECK (box_has (WITH_CPGENV, 1, "G", "ABCNSTG"));
  CHECK (box_has (WITH_CPGENV, 2, "IV", "ABCGNSTIV"));
  CHECK (box_has (WITH_CPGENV, 30, "IV", "BCNSTLIV"));
  /* a long value does not take the place of the usual options */
  CHECK (box_has (WITH_CPGENV, 0, "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII"
                  "IIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIIII",
                  "BCNSTI"));
  /* a box without numbers has none of them */
  CHECK (box_has (WITH_CPGENV, -1, "ING", "BC"));
  CHECK (box_has (WITH_CPGENV, -2, "BCI", ""));
  /* the variable is PGPLOT's: giza's own routine does as it is told */
  CHECK (box_has (WITH_GIZA, 0, "IV", "BCNST"));
}

int
main (void)
{
  const char *const files[] = {
    FILE_1, FILE_2, FILE_3, FILE_3 ".ps", ANSWERS, MESSAGES
  };
  int style;
  size_t i;

  set_variable ("PGPLOT_DEV", NULL);
  set_variable ("PGPLOT_TYPE", NULL);
  set_variable ("PGPLOT_ENVOPT", NULL);

  /* the signal ends a program that asks for ever */
  alarm (100);
  check_types ();
  for (style = 0; style < 2; style++)
    {
      giza_set_page_style (style ? GIZA_PAGE_STYLE_PGPLOT : GIZA_PAGE_STYLE_GIZA);
      check_devices ();
      check_list ();
      check_boxes ();
    }
  check_messages ();

  for (i = 0; i < sizeof (files) / sizeof (files[0]); i++)
    remove (files[i]);
  return failures;
}
