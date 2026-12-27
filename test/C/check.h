/* giza - a scientific plotting library built on cairo
 *
 * Helpers shared by the C tests. A test's main() returns `failures'.
 */
#ifndef GIZA_TEST_CHECK_H
#define GIZA_TEST_CHECK_H

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;

/* Report the location and condition of a failed check and carry on */
#define CHECK(condition)                                                \
  do                                                                    \
    {                                                                   \
      if (!(condition))                                                 \
        {                                                               \
          fprintf (stderr, "%s:%d: check failed: %s\n",                 \
                   __FILE__, __LINE__, #condition);                     \
          failures++;                                                   \
        }                                                               \
    }                                                                   \
  while (0)

/* The whole of a file as a string which the caller frees, or NULL if it
 * cannot be read */
static inline char *
slurp (const char *path)
{
  FILE *fp = fopen (path, "rb");
  char *text = NULL;
  long size;

  if (!fp)
    return NULL;

  if (fseek (fp, 0, SEEK_END) == 0 && (size = ftell (fp)) >= 0
      && fseek (fp, 0, SEEK_SET) == 0)
    {
      text = malloc ((size_t) size + 1);
      if (text && fread (text, 1, (size_t) size, fp) == (size_t) size)
        text[size] = '\0';
      else
        {
          free (text);
          text = NULL;
        }
    }

  fclose (fp);
  return text;
}

/* The number of times word occurs in text, without overlaps */
static inline int
count (const char *text, const char *word)
{
  int n = 0;
  const size_t length = strlen (word);

  if (!text || length == 0)
    return 0;

  for (text = strstr (text, word); text; text = strstr (text + length, word))
    n++;

  return n;
}

/* Between these two calls what is written to stderr goes to a file in the
 * current directory, whose text the caller of the second one frees */
static int check_stderr;

static inline void
catch_messages (void)
{
  const int fd = open ("messages.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);

  fflush (stderr);
  check_stderr = dup (STDERR_FILENO);
  dup2 (fd, STDERR_FILENO);
  close (fd);
}

static inline char *
caught_messages (void)
{
  fflush (stderr);
  dup2 (check_stderr, STDERR_FILENO);
  close (check_stderr);
  return slurp ("messages.txt");
}

#endif
