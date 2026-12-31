/* giza - a scientific plotting library built on cairo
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
 * What a new window is like if the program that asks for it does not say so: the lines for it in
 * the user's X defaults file.
 *
 * The file is read as the X library reads it, without that library, as there does not have to be an
 * X server. Its syntax, and which of several lines counts, are in the chapter "Resource Manager
 * Functions" of the description of Xlib. A property of a window has the name that it would have in
 * a program "giza" of the class "Giza" that uses the X toolkit, such as giza.xwindows.background,
 * and the class Giza.xwindows.Background.
 *
 * Lines for GWM, a window manager of Starlink whose windows have the same properties, count too. It
 * has the name "gwm" and the class "Gwm".
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-colour-private.h"
#include "giza-window-defaults.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define PROGRAM "giza-window"

/* How deep files can include others, and what is read for one window: the bytes of all files, and
 * the number of files. One that is included twice counts twice. All windows wait for this, and it
 * would have no end with a file that includes itself many times. */
#define MOST_DEPTH 8
#define MOST_BYTES 1048576
#define MOST_FILES 100
#define MAX_PATH 1024

/* The size that a geometry leaves out */
#define GEOMETRY_WIDTH 800
#define GEOMETRY_HEIGHT 600

#define BLANKS " \t"
#define HEXADECIMAL "0123456789abcdefABCDEF"

/* The levels of a name: the program, the window, and the property */
#define NLEVELS 3

/* The names that the program can have */
#define NPROGRAMS 2

/* What X prefers at a level, the best first. A part of a line that has "*" before it comes after
 * the same one without that. The last is a level that has no part, as "*" stands for it. */
#define RANK_NAME 0
#define RANK_CLASS 2
#define RANK_ANY 4
#define RANK_NOTHING 6
#define NRANKS 7
#define NO_MATCH INT_MAX

typedef struct
{
  const char *name, *class;
} giza_level_t;

/* A part of the name of a line */
typedef struct
{
  const char *text;
  size_t length;
  int is_loose;                /* "*" is before it, which stands for any number of levels */
} giza_part_t;

/* The name of a line, which has more parts than are here if it is for something else */
typedef struct
{
  giza_part_t parts[NLEVELS];
  int nparts;
} giza_line_name_t;

/* A property that is looked for, and the best line for it so far */
typedef struct
{
  giza_level_t property;
  int rank;                    /* the lower the better, or NO_MATCH */
  char *value;
  char path[MAX_PATH];         /* of the file that has the line */
} giza_default_t;

typedef struct
{
  const char *window;
  giza_default_t *wanted;
  size_t nwanted;
  int nfiles;                  /* that have been read */
  size_t nbytes;               /* of these files */
} giza_search_t;

/*************************************************************
 *
 *  Which line counts
 *
 *************************************************************/

static int
_giza_is_part (const giza_part_t *part, const char *text)
{
  return strlen (text) == part->length && strncmp (part->text, text, part->length) == 0;
}

/* How well some parts match some levels, or NO_MATCH. The first level at which two lines are not
 * the same decides, so that the ranks are the digits of a number. */
static int
_giza_match (const giza_part_t *part, int nparts, const giza_level_t *level, int nlevels)
{
  int rank = NO_MATCH, best = NO_MATCH, weight = 1, rest, i;

  if (nparts == 0 || nlevels == 0)
    return nparts == nlevels ? 0 : NO_MATCH;
  for (i = 1; i < nlevels; i++)
    weight *= NRANKS;

  if (_giza_is_part (part, level->name))
    rank = RANK_NAME;
  else if (_giza_is_part (part, level->class))
    rank = RANK_CLASS;
  /* a property has to have its name or its class */
  else if (nlevels > 1 && _giza_is_part (part, "?"))
    rank = RANK_ANY;
  if (rank != NO_MATCH)
    {
      rest = _giza_match (part + 1, nparts - 1, level + 1, nlevels - 1);
      if (rest != NO_MATCH)
        best = weight * (rank + part->is_loose) + rest;
    }
  if (part->is_loose)
    {
      rest = _giza_match (part, nparts, level + 1, nlevels - 1);
      if (rest != NO_MATCH)
        best = MIN (best, weight * RANK_NOTHING + rest);
    }
  return best;
}

/* The same for a line and a property of a window. Of two lines that match equally well, one for
 * each name of the program, that for the first name is better. */
static int
_giza_match_line (const giza_line_name_t *name, const char *window, const giza_level_t *property)
{
  static const giza_level_t programs[NPROGRAMS] = { { "giza", "Giza" }, { "gwm", "Gwm" } };
  int best = NO_MATCH, rank, i;

  if (name->nparts > NLEVELS)
    return NO_MATCH;
  for (i = 0; i < NPROGRAMS; i++)
    {
      const giza_level_t levels[NLEVELS] = { programs[i], { window, window }, *property };

      rank = _giza_match (name->parts, name->nparts, levels, NLEVELS);
      if (rank != NO_MATCH)
        best = MIN (best, NPROGRAMS * rank + i);
    }
  return best;
}

/*************************************************************
 *
 *  The lines of a file
 *
 *************************************************************/

/* Reads the name of a line. Returns what follows it, which is a colon, or the end of the line if
 * this says nothing. */
static const char *
_giza_read_name (const char *text, giza_line_name_t *name)
{
  int has_gap = 0;

  name->nparts = 0;
  do
    {
      giza_part_t part = { NULL, 0, 0 };

      for (; *text == '.' || *text == '*'; text++)
        part.is_loose |= *text == '*';
      part.text = text;
      text += strcspn (text, ".*:\n");
      part.length = (size_t) (text - part.text);
      while (part.length > 0 && strchr (BLANKS, part.text[part.length - 1]))
        part.length--;
      has_gap |= (*text == '.' || *text == '*') && part.text + part.length != text;
      if (name->nparts < NLEVELS)
        name->parts[name->nparts] = part;
      name->nparts++;
    }
  while (*text == '.' || *text == '*');

  /* X makes one part of two with a blank between them, which is no name that is looked for */
  if (has_gap)
    name->nparts = 0;
  return text;
}

/* Reads a value, and writes it if there is room for it, which is not more than it has in the file.
 * Returns the end of its last line. */
static const char *
_giza_read_value (const char *text, char *value)
{
  while (*text == ' ' || *text == '\t' || (text[0] == '\\' && text[1] == '\n'))
    text += *text == '\\' ? 2 : 1;

  while (*text && *text != '\n')
    {
      char c = *text++;

      if (c == '\\')
        {
          if (*text == '\n')
            {
              text++;
              continue;
            }
          if (strspn (text, "01234567") >= 3)
            {
              c = (char) (unsigned char) ((text[0] - '0') * 64 + (text[1] - '0') * 8
                                          + (text[2] - '0'));
              text += 3;
            }
          else if (*text)
            {
              c = *text == 'n' ? '\n' : *text;
              text++;
            }
          else
            break;
        }
      if (value)
        *value++ = c;
    }
  if (value)
    *value = '\0';
  return text;
}

/* Keeps the value of a line for the properties for which none was better. Returns the end of the
 * value. */
static const char *
_giza_use_line (giza_search_t *search, const giza_line_name_t *name, const char *text,
                const char *path)
{
  const char *end = _giza_read_value (text, NULL);
  size_t i;

  for (i = 0; i < search->nwanted; i++)
    {
      giza_default_t *wanted = &search->wanted[i];
      const int rank = _giza_match_line (name, search->window, &wanted->property);
      char *value;

      if (rank == NO_MATCH || rank > wanted->rank)
        continue;
      value = malloc ((size_t) (end - text) + 1);
      if (!value)
        continue;
      _giza_read_value (text, value);
      free (wanted->value);
      wanted->value = value;
      wanted->rank = rank;
      snprintf (wanted->path, sizeof (wanted->path), "%s", path ? path : "");
    }
  return end;
}

static void _giza_search_file (giza_search_t *search, const char *path, int depth);

/* Reads what a line with # includes, if it does that. A path that does not start with a slash
 * begins at the directory of the file that has the line. */
static void
_giza_search_included (giza_search_t *search, const char *text, const char *path, int depth)
{
  static const char include[] = "include";
  const char *slash = strrchr (path, '/');
  char included[MAX_PATH];
  int directory, length, n;

  text += strspn (text, BLANKS);
  if (strncmp (text, include, strlen (include)) != 0)
    return;
  text += strlen (include);
  text += strspn (text, BLANKS);
  if (*text++ != '"')
    return;
  length = (int) strcspn (text, "\"\n");
  if (length == 0 || text[length] != '"')
    return;
  directory = slash && text[0] != '/' ? (int) (slash - path) + 1 : 0;
  n = snprintf (included, sizeof (included), "%.*s%.*s", directory, path, length, text);
  if (n > 0 && (size_t) n < sizeof (included))
    _giza_search_file (search, included, depth + 1);
}

/* Looks at all lines of a text, which is that of a file if it has a path */
static void
_giza_search_text (giza_search_t *search, const char *text, const char *path, int depth)
{
  giza_line_name_t name;

  while (*text)
    {
      text += strspn (text, BLANKS);
      if (*text == '!' || *text == '#')
        {
          if (*text == '#' && path)
            _giza_search_included (search, text + 1, path, depth);
          text += strcspn (text, "\n");
        }
      else
        {
          text = _giza_read_name (text, &name);
          if (*text == ':')
            text = _giza_use_line (search, &name, text + 1, path);
        }
      text += *text == '\n';
    }
}

/* The text of a regular file, to be freed, or NULL. A file with more bytes than are left is not
 * read. A home directory that does not answer, as on a network, stops all windows until it does. */
static char *
_giza_read_file (giza_search_t *search, const char *path)
{
  /* the opening of a pipe would wait for a program that writes */
  const int fd = open (path, O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
  struct stat info;
  size_t size = 0, length = 0;
  char *text = NULL;
  ssize_t n = 1;

  if (fd < 0)
    return NULL;
  if (fstat (fd, &info) == 0 && S_ISREG (info.st_mode)
      && info.st_size <= (off_t) (MOST_BYTES - search->nbytes))
    {
      size = (size_t) info.st_size;
      search->nbytes += size;
      text = malloc (size + 1);
    }
  while (text && length < size && n != 0)
    {
      n = read (fd, text + length, size - length);
      if (n > 0)
        length += (size_t) n;
      else if (n < 0 && errno != EINTR)
        {
          /* the last line that was read may have only a part of its value */
          free (text);
          text = NULL;
        }
    }
  close (fd);
  if (text)
    text[length] = '\0';
  return text;
}

static void
_giza_search_file (giza_search_t *search, const char *path, int depth)
{
  char *text;

  if (depth > MOST_DEPTH || search->nfiles >= MOST_FILES)
    return;
  search->nfiles++;
  text = _giza_read_file (search, path);
  if (text)
    _giza_search_text (search, text, path, depth);
  free (text);
}

char *
_giza_find_default (const char *text, const char *window, const char *property,
                    const char *property_class)
{
  giza_default_t wanted = { { property, property_class }, NO_MATCH, NULL, "" };
  giza_search_t search = { window, &wanted, 1, 0, 0 };

  _giza_search_text (&search, text, NULL, 0);
  return wanted.value;
}

/*************************************************************
 *
 *  What the values give a window
 *
 *************************************************************/

/* Reads a number without a sign. One that is too large for an int becomes the largest one. Returns
 * nonzero if there is none. */
static int
_giza_read_number (const char **text, int *number)
{
  if (!isdigit ((unsigned char) **text))
    return 1;
  for (*number = 0; isdigit ((unsigned char) **text); ++*text)
    *number = *number > (INT_MAX - 9) / 10 ? INT_MAX : 10 * *number + (**text - '0');
  return 0;
}

/* The following read the value of a property, unless that was chosen. They return nonzero if it
 * cannot be used, and leave the window as it is then. */

/* [=][WIDTH][xHEIGHT][{+-}X[{+-}Y]], as for XParseGeometry. As for the option of xmake, which makes
 * a window of Starlink, what is left out is that of 800x600+0+0, and the window system places a
 * window whose place counts from the right or the lower side of the screen. */
static int
_giza_use_geometry (const char *value, giza_screen_make_t *make)
{
  giza_screen_request_t *window = &make->window;
  int size[2] = { GEOMETRY_WIDTH, GEOMETRY_HEIGHT }, place[2] = { 0, 0 };
  int has_place, is_from_end = 0, i;

  if ((window->chosen & GIZA_CHOSEN_WIDTH) && (window->chosen & GIZA_CHOSEN_HEIGHT)
      && make->has_position)
    return 0;

  value += *value == '=';
  _giza_read_number (&value, &size[0]);
  if (*value == 'x' || *value == 'X')
    {
      value++;
      if (_giza_read_number (&value, &size[1]) != 0)
        return 1;
    }
  has_place = *value != '\0';
  for (i = 0; i < 2 && *value; i++)
    {
      int is_negative;

      if (*value != '+' && *value != '-')
        return 1;
      is_from_end |= *value++ == '-';
      /* the number can have a sign of its own */
      is_negative = *value == '-';
      value += *value == '+' || *value == '-';
      if (_giza_read_number (&value, &place[i]) != 0)
        return 1;
      if (is_negative)
        place[i] = -place[i];
    }
  if (*value)
    return 1;

  if (window->chosen & GIZA_CHOSEN_WIDTH)
    size[0] = window->width;
  if (window->chosen & GIZA_CHOSEN_HEIGHT)
    size[1] = window->height;
  if (!_giza_is_screen_size (size[0], size[1]))
    return 1;
  window->width = size[0];
  window->height = size[1];
  if (has_place && !is_from_end && !make->has_position)
    {
      make->has_position = 1;
      make->x = place[0];
      make->y = place[1];
    }
  return 0;
}

/* Reads the parts of a color that has no name, as 16 bits each. The digits after # are the highest
 * ones of these, and those after rgb: are a fraction. Returns nonzero if they are wrong. */
static int
_giza_read_parts (const char *text, unsigned long parts[3])
{
  const int is_scaled = strncasecmp (text, "rgb:", 4) == 0;
  size_t digits;
  char part[5];
  int i;

  if (!is_scaled && (text[0] != '#' || strlen (text + 1) % 3 != 0))
    return 1;
  text += is_scaled ? 4 : 1;
  digits = strlen (text) / 3;
  for (i = 0; i < 3; i++)
    {
      if (is_scaled)
        digits = strcspn (text, "/");
      if (digits < 1 || digits > 4)
        return 1;
      memcpy (part, text, digits);
      part[digits] = '\0';
      if (strspn (part, HEXADECIMAL) != digits)
        return 1;
      parts[i] = strtoul (part, NULL, 16);
      parts[i] = is_scaled ? parts[i] * 0xffff / ((1ul << 4 * digits) - 1)
        : parts[i] << (16 - 4 * digits);
      text += digits;
      if (is_scaled && i < 2 && *text++ != '/')
        return 1;
    }
  return *text != '\0';
}

int
_giza_read_window_colour (const char *text, double colour[3])
{
  unsigned long parts[3];
  float rgb[3];
  int i;

  if (_giza_read_parts (text, parts) == 0)
    /* what a screen with 8 bits for each part shows */
    for (i = 0; i < 3; i++)
      colour[i] = (double) (parts[i] >> 8) / 255.;
  else if (_giza_find_colour (text, 1, rgb, NULL) == 0)
    for (i = 0; i < 3; i++)
      colour[i] = rgb[i];
  else
    return 1;
  return 0;
}

static int
_giza_use_background (const char *value, giza_screen_make_t *make)
{
  return !(make->window.chosen & GIZA_CHOSEN_BACKGROUND)
    && _giza_read_window_colour (value, make->window.background) != 0;
}

static int
_giza_use_foreground (const char *value, giza_screen_make_t *make)
{
  return !(make->window.chosen & GIZA_CHOSEN_FOREGROUND)
    && _giza_read_window_colour (value, make->window.foreground) != 0;
}

static int
_giza_use_title (const char *value, giza_screen_make_t *make)
{
  if (!make->window.title[0])
    snprintf (make->window.title, sizeof (make->window.title), "%s", value);
  return 0;
}

/* The words are those of the X toolkit for a Boolean */
static int
_giza_use_iconic (const char *value, giza_screen_make_t *make)
{
  static const char *const words[2][4] = {
    { "false", "no", "off", "0" }, { "true", "yes", "on", "1" }
  };
  int is_iconic, i;

  if (make->is_iconic)
    return 0;
  for (is_iconic = 0; is_iconic < 2; is_iconic++)
    for (i = 0; i < 4; i++)
      if (strcasecmp (value, words[is_iconic][i]) == 0)
        {
          make->is_iconic = is_iconic;
          return 0;
        }
  return 1;
}

typedef struct
{
  giza_level_t level;
  int (*use) (const char *value, giza_screen_make_t *make);
} giza_property_t;

static const giza_property_t properties[] = {
  { { "geometry", "Geometry" }, _giza_use_geometry },
  { { "background", "Background" }, _giza_use_background },
  { { "foreground", "Foreground" }, _giza_use_foreground },
  { { "title", "Title" }, _giza_use_title },
  { { "iconic", "Iconic" }, _giza_use_iconic }
};

#define NPROPERTIES (sizeof (properties) / sizeof (properties[0]))

/* The lines about values that could not be used */
static char unusable[NPROPERTIES * (MAX_PATH + 200)];

/* Adds one of these lines, in which there is only the start of a long value */
static void
_giza_add_unusable (const giza_default_t *found)
{
  const size_t length = strlen (unusable);
  char *next = unusable + length;

  snprintf (next, sizeof (unusable) - length,
            PROGRAM ": The value \"%.100s%s\" of %s in %s cannot be used", found->value,
            strlen (found->value) > 100 ? "..." : "", found->property.name, found->path);
  for (; *next; next++)
    if ((unsigned char) *next < ' ' || *next == 0x7f)
      *next = '?';
  strcpy (next, "\n");
}

const char *
_giza_unusable_defaults (void)
{
  return unusable;
}

void
_giza_apply_window_defaults (giza_screen_make_t *make)
{
  const char *home = _giza_environment ("HOME");
  giza_default_t wanted[NPROPERTIES];
  giza_search_t search = { make->window.name, wanted, NPROPERTIES, 0, 0 };
  char path[MAX_PATH];
  size_t i;

  unusable[0] = '\0';
  if (!home || strlen (home) + sizeof ("/.Xresources") > sizeof (path))
    return;
  snprintf (path, sizeof (path), "%s/.Xdefaults", home);
  if (access (path, F_OK) != 0)
    snprintf (path, sizeof (path), "%s/.Xresources", home);

  for (i = 0; i < NPROPERTIES; i++)
    {
      wanted[i].property = properties[i].level;
      wanted[i].rank = NO_MATCH;
      wanted[i].value = NULL;
    }
  _giza_search_file (&search, path, 0);
  for (i = 0; i < NPROPERTIES; i++)
    {
      if (wanted[i].value && properties[i].use (wanted[i].value, make) != 0)
        _giza_add_unusable (&wanted[i]);
      free (wanted[i].value);
    }
  fputs (unusable, stderr);
}
