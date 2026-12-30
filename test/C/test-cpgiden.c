/* giza - a scientific plotting library built on cairo
 *
 * The place, the color and the font of what PGIDEN writes on PGPLOT's pages, and the date in
 * it, which is that of PGQINF in all languages.
 */
#include "check.h"
#include "drawn-lines.h"

#include <cpgplot.h>
#include <giza.h>
#include <langinfo.h>
#include <locale.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* The files are written in a directory of their own */
#define DIR_NAME "test-cpgiden.dir"

/* The last text on the page */
static const giza_step_t *
last_text (void)
{
  int i;

  for (i = Dev[id].drawing->nsteps - 1; i >= 0; i--)
    if (Dev[id].drawing->steps[i].kind == GIZA_STEP_TEXT)
      return &Dev[id].drawing->steps[i];
  return NULL;
}

/* The family, the slant and the weight of the last text */
static void
get_font (char *font, size_t size)
{
  const giza_step_t *text = last_text ();

  snprintf (font, size, "%s %d %d", text ? text->font->family : "", text ? text->font->slant : 0,
            text ? text->font->weight : 0);
}

static void
check_text (const char *device)
{
  const giza_step_t *text;
  char first[100], third[100], used[100];
  float height, x1, x2, y1, y2;
  int color, font, width;

  CHECK (cpgopen (device) > 0);
  cpgtext (0.5, 0.5, "in the first font");
  get_font (first, sizeof (first));
  cpgsci (3);
  cpgscf (3);
  cpgtext (0.5, 0.7, "in the third font");
  get_font (third, sizeof (third));
  CHECK (strcmp (first, third) != 0);

  cpgsch (2.);
  cpgslw (7);
  cpgiden ();
  text = last_text ();
  CHECK (text != NULL && text->npieces > 0);
  if (text)
    {
      const double inch = Dev[id].deviceUnitsPermm * 25.4;

      CHECK (text->pen->colour_index == 1);
      get_font (used, sizeof (used));
      CHECK (strcmp (used, first) == 0);
      /* 1/130 of the height above the bottom, and at the right edge */
      cpgqvsz (1, &x1, &x2, &y1, &y2);
      CHECK (fabs ((Dev[id].height - text->pieces[0].y) / inch - y2 / 130. - 0.002) < 0.001);
      CHECK (fabs ((Dev[id].width - Dev[id].drawing->text_x) / inch - 0.002) < 0.001);
    }

  /* the settings stay */
  cpgqci (&color);
  cpgqcf (&font);
  cpgqch (&height);
  cpgqlw (&width);
  CHECK (color == 3 && font == 3 && height == 2.f && width == 7);
  cpgclos ();
}

/* Takes a language in which the current month has another name than in English, if there is one
 * on this machine */
static void
set_language (void)
{
  static const char *const languages[] = {
    "ru_RU.UTF-8", "ja_JP.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8", "es_ES.UTF-8"
  };
  static const nl_item months[] = {
    ABMON_1, ABMON_2, ABMON_3, ABMON_4, ABMON_5, ABMON_6, ABMON_7, ABMON_8, ABMON_9, ABMON_10,
    ABMON_11, ABMON_12
  };
  const time_t now = time (NULL);
  const nl_item month = months[localtime (&now)->tm_mon];
  char english[20];
  int i;

  snprintf (english, sizeof (english), "%s", nl_langinfo (month));
  for (i = 0; i < (int) (sizeof (languages) / sizeof (languages[0])); i++)
    if (setlocale (LC_ALL, languages[i]) && strcmp (nl_langinfo (month), english) != 0)
      return;
  setlocale (LC_ALL, "C");
  fprintf (stderr, "There is no language with another name for the month\n");
}

static void
check_date (void)
{
  char user[80], before[80], after[80], text[200], expected[200];
  int length = sizeof (user), step, same;

  set_language ();
  CHECK (cpgopen ("c.svg/SVG") > 0);
  cpgqinf ("USER", user, &length);
  /* a blank says that the name is not known, as in a container */
  if (strcmp (user, " ") == 0)
    user[0] = '\0';
  length = sizeof (before);
  cpgqinf ("NOW", before, &length);
  step = Dev[id].drawing->nsteps;
  cpgiden ();
  length = sizeof (after);
  cpgqinf ("NOW", after, &length);
  get_text (step, text, sizeof (text));

  /* the minute can change between them */
  snprintf (expected, sizeof (expected), "%s %s", user, before);
  same = strcmp (text, expected) == 0;
  snprintf (expected, sizeof (expected), "%s %s", user, after);
  same |= strcmp (text, expected) == 0;
  CHECK (same);
  if (!same)
    fprintf (stderr, "%s, not %s\n", text, expected);
  cpgclos ();
  setlocale (LC_ALL, "C");
}

int
main (void)
{
  mkdir (DIR_NAME, 0777);
  if (chdir (DIR_NAME) != 0)
    {
      perror (DIR_NAME);
      return 1;
    }

  CHECK (giza_set_page_style (GIZA_PAGE_STYLE_PGPLOT) == 0);
  check_text ("a.svg/SVG");
  check_text ("b.ps/VCPS");
  check_date ();
  return failures != 0;
}
