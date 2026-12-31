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
 * The command "giza-window ssh", which lets programs on another machine draw in the windows of this
 * one.
 *
 * ssh creates a socket on the other machine, for the same user only, and passes on what comes there
 * to the socket of the window program here. GIZA_WINDOW_SOCKET tells the programs there where it is.
 * They cannot start the window program. So this process has a connection to it until ssh ends, which
 * keeps it there while there is no window.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-screen-connect-private.h"
#include "giza-window-ssh.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define PROGRAM "giza-window"
#define NO_MEMORY "There is not enough memory"

/* The letters of the options that have a value, as ssh (1) lists them */
#define WITH_VALUE "BbcDEeFIiJLlmOoPpQRSWw"

/* Those with which programs on the other machine cannot use the windows of this one. After -f ssh goes
 * on in the background, and with the others it runs no command there. */
#define IN_BACKGROUND 'f'
#define REFUSED "fNOQsW"

/* The start of the path of the socket on the other machine, and the number of random bytes after it,
 * which are written as two hexadecimal digits each. Nobody there can know it before. */
#define FAR_SOCKET "/tmp/giza-"
#define RANDOM_BYTES 16

/* The status after arguments that are wrong, or if a program cannot be run, and what a shell adds to
 * the number of the signal that has ended one */
#define WRONG_ARGUMENTS 2
#define CANNOT_RUN 127
#define ENDED_BY_SIGNAL 128

/* What sh does on the other machine. Its arguments are the lines of the command, which it gives to
 * the shell of the user as sshd does it. Without them that shell is one for a login. sh goes on after
 * a signal such as that of Control-C, which is for the command, as it has to remove the socket at the
 * end. Without SHLVL bash is the first shell, which reads ~/.bashrc for a command that comes from
 * ssh. The chmod is first, as sshd can let others use the socket: that is up to its
 * StreamLocalBindMask. */
static const char far_script[] =
  "chmod 600 \"$GIZA_WINDOW_SOCKET\"; "
  "trap : 1 2 3 15; unset SHLVL; "
  "if test $# -gt 0; "
  "then c=$(printf \"%s\\n\" \"$@\"); \"${SHELL:-/bin/sh}\" -c \"$c\"; "
  "else \"${SHELL:-/bin/sh}\" -l; fi; "
  "s=$?; rm -f \"$GIZA_WINDOW_SOCKET\"; exit $s";

/* Says why nothing is done, and returns the status for that */
static int
complain (const char *reason)
{
  fprintf (stderr, PROGRAM ": %s\n", reason);
  return 1;
}

/*************************************************************
 *
 *  The arguments of ssh
 *
 *************************************************************/

/* What the arguments are */
typedef struct
{
  int before;                  /* how many there are before the command: the options and the machine */
  int has_host;
  int is_end;                  /* "--" was there, after which there are no options */
  int is_help;                 /* -h or --help was there in place of an option of ssh */
  char refused;                /* the first option that cannot be used, or 0 */
} giza_ssh_line_t;

/* Goes on over options of ssh and their values */
static void
skip_options (giza_ssh_line_t *line, int n, char **arguments)
{
  while (line->before < n && !line->is_end && arguments[line->before][0] == '-'
         && arguments[line->before][1])
    {
      const char *letters = arguments[line->before++] + 1;
      /* the first letter with a value has the rest of the argument for that, or the next one */
      const size_t last = strcspn (letters, WITH_VALUE), refused = strcspn (letters, REFUSED);

      line->is_end = strcmp (letters, "-") == 0;
      if (!line->has_host && (strcmp (letters, "h") == 0 || strcmp (letters, "-help") == 0))
        line->is_help = 1;
      if (!line->refused && refused <= last)
        line->refused = letters[refused];
      if (letters[last] && !letters[last + 1])
        line->before++;
    }
  line->before = MIN (line->before, n);
}

/* Finds the machine and the command. As in ssh there can also be options after the machine. */
static giza_ssh_line_t
read_line (int n, char **arguments)
{
  giza_ssh_line_t line = { 0, 0, 0, 0, 0 };

  skip_options (&line, n, arguments);
  if (line.before < n)
    {
      line.has_host = 1;
      line.before++;
      skip_options (&line, n, arguments);
    }
  return line;
}

/* Says why an option cannot be used, and returns the status for that */
static int
refuse (char option)
{
  fprintf (stderr, PROGRAM ": ssh cannot have the option -%c here, as %s\n", option,
           option == IN_BACKGROUND
           ? "it would go on in the background, and the windows are only there until this "
             "command ends"
           : "it runs no command on the other machine with that");
  return WRONG_ARGUMENTS;
}

static void
put_string (giza_bytes_t *bytes, const char *text)
{
  _giza_put_bytes (bytes, text, strlen (text));
}

/* Adds a word that sh, bash, zsh, tcsh and fish all read as the first bytes of a text, which cannot
 * be a newline. Most of it is between quotes. A quote ends them, tcsh replaces an exclamation mark
 * there, and fish a backslash, so that these three are outside, after a backslash. */
static void
put_word (giza_bytes_t *bytes, const char *text, size_t length)
{
  const char *end = text + length;

  put_string (bytes, length > 0 ? " " : " ''");
  while (text < end)
    {
      const size_t n = strcspn (text, "'\\!\n");

      if (n > 0)
        {
          _giza_put_byte (bytes, '\'');
          _giza_put_bytes (bytes, text, n);
          _giza_put_byte (bytes, '\'');
          text += n;
        }
      if (text < end)
        {
          _giza_put_byte (bytes, '\\');
          _giza_put_byte (bytes, *text++);
        }
    }
}

/* Writes what the login shell of the other machine is told, and returns whether there is a command. Its
 * arguments have blanks between them, as with ssh. tcsh cannot have a newline between quotes, so each
 * line is a word. */
static int
put_far_command (giza_bytes_t *bytes, const char *socket_path, int n, char **arguments)
{
  giza_bytes_t command = { NULL, 0, 0, 0 };
  int i, is_there;

  for (i = 0; i < n; i++)
    {
      if (i > 0)
        _giza_put_byte (&command, ' ');
      put_string (&command, arguments[i]);
    }
  _giza_put_byte (&command, '\0');

  put_string (bytes, "env GIZA_WINDOW_SOCKET=");
  put_string (bytes, socket_path);
  put_string (bytes, " sh -c");
  put_word (bytes, far_script, strlen (far_script));
  put_string (bytes, " sh");
  /* with an empty command ssh starts a shell for a login too */
  is_there = !command.failed && command.length > 1;
  if (is_there)
    {
      const char *line = (const char *) command.data, *end;

      do
        {
          end = line + strcspn (line, "\n");
          put_word (bytes, line, (size_t) (end - line));
          line = end + 1;
        }
      while (*end);
    }
  _giza_put_byte (bytes, '\0');
  bytes->failed |= command.failed;
  free (command.data);
  return is_there;
}

/* Newer versions of ssh replace what follows % and ${ in a path, and older ones do not, so that
 * nothing stands for these. Returns nonzero after a message if a path has one of them. */
static int
check_path (const char *path)
{
  if (!strchr (path, '%') && !strstr (path, "${"))
    return 0;
  fprintf (stderr, PROGRAM ": ssh cannot use the path %s, as it has %% or ${ in it: "
           "GIZA_WINDOW_DIR can be set to another directory\n", path);
  return 1;
}

/* Writes the value of -R, where a colon ends a path unless there is a backslash before it */
static void
put_forwarding (giza_bytes_t *bytes, const char *far_path, const char *path)
{
  put_string (bytes, far_path);
  _giza_put_byte (bytes, ':');
  for (; *path; path++)
    {
      if (*path == ':' || *path == '\\')
        _giza_put_byte (bytes, '\\');
      _giza_put_byte (bytes, *path);
    }
  _giza_put_byte (bytes, '\0');
}

/* Chooses the path of the socket on the other machine. Returns nonzero after a message if there are
 * no random numbers. */
static int
choose_far_path (char *path, size_t size)
{
  unsigned char bytes[RANDOM_BYTES];
  FILE *file = fopen ("/dev/urandom", "rb");
  const int is_read = file && fread (bytes, sizeof (bytes), 1, file) == 1;
  size_t i, length = strlen (FAR_SOCKET);

  if (file)
    fclose (file);
  if (!is_read)
    return complain ("/dev/urandom cannot be read");
  snprintf (path, size, "%s", FAR_SOCKET);
  for (i = 0; i < sizeof (bytes); i++, length += 2)
    snprintf (path + length, size - length, "%02x", bytes[i]);
  return 0;
}

/*************************************************************
 *
 *  Running ssh
 *
 *************************************************************/

/* So that the end of ssh can be waited for: the system can drop a signal that nobody handles */
static void
do_nothing (int signal_number)
{
  (void) signal_number;
}

/* Waits for the end of ssh, and returns its status. Of the signals that this process gets
 *
 * - those of the keyboard go to ssh too, which decides what follows from them,
 * - those that are to end this process end ssh, and so also this process, and
 * - if ssh stops, as after "~^Z", this process does too, so that the shell of the user goes on. */
static int
wait_for_end (pid_t ssh, const sigset_t *signals)
{
  int number, status;

  for (;;)
    {
      if (sigwait (signals, &number) != 0)
        continue;
      if (number == SIGTERM || number == SIGHUP)
        kill (ssh, number);
      if (number != SIGCHLD || waitpid (ssh, &status, WNOHANG | WUNTRACED) != ssh)
        continue;
      if (WIFEXITED (status))
        return WEXITSTATUS (status);
      if (WIFSIGNALED (status))
        return ENDED_BY_SIGNAL + WTERMSIG (status);
      /* whoever stops only ssh with SIGSTOP lets only ssh go on again */
      if (WSTOPSIG (status) != SIGSTOP)
        {
          raise (SIGSTOP);
          kill (ssh, SIGCONT);
        }
    }
}

/* Runs a program and returns its status. It has the signals as this process has got them. */
static int
run (const char **arguments)
{
  static const int numbers[] = { SIGCHLD, SIGTERM, SIGHUP, SIGINT, SIGQUIT };
  struct sigaction action;
  sigset_t signals, before;
  pid_t child;
  size_t i;

  memset (&action, 0, sizeof (action));
  action.sa_handler = do_nothing;
  sigaction (SIGCHLD, &action, NULL);
  sigemptyset (&signals);
  for (i = 0; i < sizeof (numbers) / sizeof (numbers[0]); i++)
    sigaddset (&signals, numbers[i]);
  sigprocmask (SIG_BLOCK, &signals, &before);

  child = fork ();
  if (child > 0)
    return wait_for_end (child, &signals);
  if (child == 0)
    {
      sigprocmask (SIG_SETMASK, &before, NULL);
      execvp (arguments[0], (char *const *) arguments);
    }
  fprintf (stderr, PROGRAM ": %s cannot be run: %s\n", arguments[0], strerror (errno));
  if (child == 0)
    _exit (CANNOT_RUN);
  return 1;
}

/* Runs ssh with its first arguments, and what the other machine is told. The command there can have a
 * terminal. */
static int
run_ssh (int n, char **first, const char *forwarding, const char *command, int has_terminal)
{
  /* those of this program come first, as ssh takes the first value that it gets for an option */
  const char *const own[] = {
    "ssh", "-o", "ExitOnForwardFailure=yes", "-o", "ClearAllForwardings=no",
    "-o", "ServerAliveInterval=15", "-R", forwarding, "-t"
  };
  const int nown = (int) (sizeof (own) / sizeof (own[0])) - !has_terminal;
  const char **arguments = calloc ((size_t) (nown + n) + 2, sizeof (*arguments));
  int i, status;

  if (!arguments)
    return complain (NO_MEMORY);
  for (i = 0; i < nown; i++)
    arguments[i] = own[i];
  for (i = 0; i < n; i++)
    arguments[nown + i] = first[i];
  arguments[nown + n] = command;
  status = run (arguments);
  free (arguments);
  return status;
}

/**
 * Runs ssh with some arguments, so that programs on the other machine draw in the windows of this
 * one, or of the one that the user has logged in from.
 */
int
_giza_window_ssh (int argc, char **argv)
{
  const giza_ssh_line_t line = read_line (argc, argv);
  const char *path = _giza_environment ("GIZA_WINDOW_SOCKET");
  giza_bytes_t forwarding = { NULL, 0, 0, 0 }, command = { NULL, 0, 0, 0 };
  char own_path[GIZA_MAX_SOCKET_PATH], far_path[sizeof (FAR_SOCKET) + 2 * RANDOM_BYTES];
  int connection, has_terminal, status = 1;

  if (line.is_help)
    return GIZA_SSH_HELP;
  if (line.refused)
    return refuse (line.refused);
  if (!line.has_host)
    return GIZA_SSH_NO_HOST;
  if (!path)
    {
      if (_giza_screen_socket (NULL, own_path, sizeof (own_path)) != 0)
        return complain (_giza_screen_error ());
      path = own_path;
    }
  if (choose_far_path (far_path, sizeof (far_path)) != 0 || check_path (path) != 0)
    return 1;

  put_forwarding (&forwarding, far_path, path);
  /* A login has a terminal there if the user can type, as with ssh alone. The output of a command stays
   * as it is if it goes to a file or a pipe: a terminal would change the ends of its lines, and mix the
   * errors into it. */
  has_terminal = isatty (STDIN_FILENO);
  if (put_far_command (&command, far_path, argc - line.before, argv + line.before))
    has_terminal = has_terminal && isatty (STDOUT_FILENO);
  if (forwarding.failed || command.failed)
    complain (NO_MEMORY);
  else if ((connection = _giza_screen_connect (NULL, GIZA_SCREEN_MAY_START)) < 0)
    complain (_giza_screen_error ());
  else
    {
      status = run_ssh (line.before, argv, (const char *) forwarding.data,
                        (const char *) command.data, has_terminal);
      close (connection);
    }
  free (forwarding.data);
  free (command.data);
  return status;
}
