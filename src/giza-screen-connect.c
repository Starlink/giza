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
 * Finding the program that shows a window, starting it, and drawing in the window.
 *
 * Programs meet at a socket in a directory that only their user can look into. A window can
 * have a program of its own, which is there under the name of the window. All others belong to
 * the window program, giza-window, of which there is one for each user, machine and display, or
 * on macOS for each user and machine.
 *
 * The first program that needs the window program starts it. It goes on after that program has
 * ended, so it gets nothing of it: a session of its own, and none of its open files, as a
 * script that reads the output of a command waits until nobody has that open. Only a program
 * that has a lock may start it. The others that need it wait for the lock, and then find it.
 *
 * The window program can end at any time. A program that has just connected to one that is
 * about to end sees the end of the connection before the answer to its first message, and
 * goes on as if nobody had been there.
 *
 * GIZA_WINDOW_SOCKET is set in a session of "giza-window ssh". It names a socket which leads to the
 * window program of the machine that the user has logged in from, and then there is no other place
 * where a window can be: nothing else is looked for, and nothing is started.
 */

/* for dladdr and close_range */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "giza-private.h"
#include "giza-screen-connect-private.h"
#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define PROGRAM "giza-window"

/* The longest path of the program that is looked for */
#define MAX_PATH 1024

/* Seconds that a program has to answer the first message, and to get ready after its start, which
 * takes longer in a session of ssh: there it can have a display on another machine, which it waits
 * for more than a hundred times. Another program that is starting it gets some seconds more. */
#define ANSWER_SECONDS 10.
#define START_SECONDS 10.
#define REMOTE_START_SECONDS 60.
#define MORE_LOCK_SECONDS 5.

/* Seconds that it has at the end for an answer for which the program did not want to wait before */
#define LAST_SECONDS 5.

/* Nanoseconds between two attempts to get something */
#define PAUSE 10000000

/* How many descriptors more than there are the window program closes, in case that another
 * thread opens some while it is started. Without a list of those that are open it closes up to
 * the second number. */
#define MORE_DESCRIPTORS 256
#define MOST_DESCRIPTORS 65536

#define MAX_REASON (MAX_PATH + 512)

struct giza_screen
{
  int fd;
  volatile sig_atomic_t awaited;       /* the type of the answer that is to come, NOTHING, or
                                          REST_OF_MESSAGE */
  char reason[MAX_REASON];     /* why nothing more can be sent, or "" */
};

/* Not the type of an answer: a message is being sent or read, and any part of it may have been */
#define REST_OF_MESSAGE 1

/* Why the last function failed. Its address is also one that is inside of this library. */
static char reason[MAX_REASON];

/* How _giza_greet looks for a window program, besides the GIZA_SCREEN_ values that
 * _giza_screen_connect can have: it is that of another machine */
#define IS_FAR 4

/* What the functions return that send a message, besides 0 */
#define REFUSED 1              /* the connection is as before */
#define OVER 2                 /* nothing more can be sent, or understood */

/* In place of the type of an answer: there is none */
#define NOTHING 0

/**
 * The reason why the last function of this file failed, as a sentence without its full stop
 */
const char *
_giza_screen_error (void)
{
  return reason;
}

/* Keeps a reason, and returns 1 */
static int
_giza_fail_with (const char *format, ...)
{
  va_list arguments;

  va_start (arguments, format);
  vsnprintf (reason, sizeof (reason), format, arguments);
  va_end (arguments);
  return 1;
}

static void
_giza_pause (void)
{
  const struct timespec pause = { 0, PAUSE };

  nanosleep (&pause, NULL);
}

/*************************************************************
 *
 *  Places
 *
 *************************************************************/

/* Whether a path is that of a directory which belongs to this user */
static int
_giza_is_own_directory (const char *path)
{
  struct stat info;

  return path && path[0] == '/' && stat (path, &info) == 0 && S_ISDIR (info.st_mode)
    && info.st_uid == geteuid ();
}

/* Writes the name of the directory for the sockets, which may be cut if it is too long, and
 * returns its length, or -1 if it is not a whole path */
static int
_giza_name_directory (char *path, size_t size)
{
  const char *chosen = _giza_environment ("GIZA_WINDOW_DIR");
  const char *runtime = getenv ("XDG_RUNTIME_DIR");
#ifdef _CS_DARWIN_USER_TEMP_DIR
  char temporary[MAX_PATH];
  size_t length;
#endif

  if (chosen)
    return chosen[0] == '/' ? snprintf (path, size, "%s", chosen) : -1;

  /* it can be left from another user, after a change of that */
  if (_giza_is_own_directory (runtime))
    return snprintf (path, size, "%s/giza", runtime);

#ifdef _CS_DARWIN_USER_TEMP_DIR
  length = confstr (_CS_DARWIN_USER_TEMP_DIR, temporary, sizeof (temporary));
  if (length > 0 && length <= sizeof (temporary))
    return snprintf (path, size, "%s%sgiza", temporary,
                     temporary[strlen (temporary) - 1] == '/' ? "" : "/");
#endif
  return snprintf (path, size, "/tmp/giza-%lu", (unsigned long) geteuid ());
}

/**
 * The directory for the sockets, which is created if there is none. It has to belong to this
 * user, and nobody else may look into it.
 */
int
_giza_screen_directory (char *path, size_t size)
{
  const int length = _giza_name_directory (path, size);
  struct stat info;
  size_t end;

  if (length < 0)
    return _giza_fail_with ("GIZA_WINDOW_DIR has to be a path that starts with /");
  if ((size_t) length >= size)
    return _giza_fail_with ("The path of the directory %s is too long for a window", path);

  /* a slash at the end would hide that it is a link */
  for (end = (size_t) length; end > 1 && path[end - 1] == '/'; end--)
    path[end - 1] = '\0';

  if (mkdir (path, 0700) != 0 && errno != EEXIST)
    return _giza_fail_with ("The directory %s for windows cannot be created: %s", path,
                            strerror (errno));
  if (lstat (path, &info) != 0)
    return _giza_fail_with ("The directory %s for windows cannot be used: %s", path,
                            strerror (errno));
  if (!S_ISDIR (info.st_mode))
    return _giza_fail_with ("%s, which is the directory for windows, %s", path,
                            S_ISLNK (info.st_mode) ? "is a link" : "is not a directory");
  if (info.st_uid != geteuid ())
    return _giza_fail_with ("The directory %s for windows belongs to somebody else", path);
  if (info.st_mode & (S_IRWXG | S_IRWXO))
    return _giza_fail_with ("The directory %s for windows is open to others: "
                            "it needs the mode 700", path);
  return 0;
}

static unsigned long
_giza_hash (const char *text, size_t length)
{
  return _giza_checksum (GIZA_CHECKSUM_START, (const unsigned char *) text, length);
}

/**
 * The length of the name of an X display without the number of its screen, if that is 0, as it is
 * without a number. Another screen has its own windows.
 */
size_t
_giza_display_length (const char *display)
{
  const char *number = strrchr (display, ':');
  const size_t digits = number ? strspn (number + 1, "0123456789") : 0;

  if (digits > 0 && strcmp (number + 1 + digits, ".0") == 0)
    return (size_t) (number + 1 + digits - display);
  return strlen (display);
}

/* What is different for two displays of this machine. The windows of macOS are all on the one
 * screen of the user, and DISPLAY is that of an X server beside it. */
static unsigned long
_giza_hash_display (void)
{
#ifdef __APPLE__
  return _giza_hash ("", 0);
#else
  const char *wayland = _giza_environment ("WAYLAND_DISPLAY");
  const char *x11 = _giza_environment ("DISPLAY");

  if (wayland)
    return _giza_hash (wayland, strlen (wayland));
  return _giza_hash (x11 ? x11 : "", x11 ? _giza_display_length (x11) : 0);
#endif
}

/**
 * The path of the socket for the program that has a window, or with NULL for the window
 * program. The directory is created if there is none.
 */
int
_giza_screen_socket (const char *window, char *path, size_t size)
{
  char directory[MAX_PATH];
  int length;

  if (_giza_screen_directory (directory, sizeof (directory)) != 0)
    return 1;
  if (window)
    length = snprintf (path, size, "%s/giza-%08lx-%08lx", directory,
                       _giza_hash_display (), _giza_hash (window, strlen (window)));
  else
    length = snprintf (path, size, "%s/giza-%08lx", directory, _giza_hash_display ());
  if (length < 0 || (size_t) length >= MIN (size, GIZA_MAX_SOCKET_PATH))
    return _giza_fail_with ("The path of the directory %s is too long for a window", directory);
  return 0;
}

/**
 * Locks a file that has the path of a socket and a name after it. The lock is that of this
 * process, and does not go to those that it starts.
 */
int
_giza_screen_lock (const char *socket_path, const char *name, double seconds)
{
  const double until = _giza_seconds () + seconds;
  char path[MAX_PATH];
  struct flock lock;
  int fd, error;

  snprintf (path, sizeof (path), "%s%s", socket_path, name);
  fd = open (path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fd < 0)
    return -1;

  memset (&lock, 0, sizeof (lock));
  lock.l_type = F_WRLCK;
  lock.l_whence = SEEK_SET;
  while (fcntl (fd, F_SETLK, &lock) != 0)
    {
      error = errno == EACCES ? EAGAIN : errno;
      if (error == EINTR)
        continue;
      if (error != EAGAIN || _giza_seconds () >= until)
        {
          close (fd);
          errno = error;
          return -1;
        }
      _giza_pause ();
    }
  return fd;
}

/*************************************************************
 *
 *  Starting the window program
 *
 *************************************************************/

/* Whether a file can be run */
static int
_giza_is_program (const char *path)
{
  struct stat info;

  if (stat (path, &info) != 0 || access (path, X_OK) != 0)
    return 0;
  if (S_ISREG (info.st_mode))
    return 1;
  errno = EACCES;
  return 0;
}

/* Writes a path from its start and its end, with the current directory before it if it does not
 * start with a slash. Returns whether it is that of a program. */
static int
_giza_try_program (char *path, size_t size, const char *start, int length, const char *end)
{
  char here[MAX_PATH] = "";
  int n;

  if (length > 0 && start[0] != '/' && !getcwd (here, sizeof (here)))
    return 0;
  n = snprintf (path, size, "%s%s%.*s%s", here, here[0] ? "/" : "", length, start, end);
  if (n < 0 || (size_t) n >= size)
    {
      errno = ENAMETOOLONG;
      return 0;
    }
  return _giza_is_program (path);
}

/* Finds the window program: by GIZA_WINDOW_PROGRAM, beside this library, where it is
 * installed, and in PATH */
static int
_giza_find_program (char *path, size_t size)
{
  const char *named = _giza_environment ("GIZA_WINDOW_PROGRAM");
  const char *place = getenv ("PATH");
  Dl_info library;

  if (named)
    {
      if (_giza_try_program (path, size, named, (int) strlen (named), ""))
        return 0;
      return _giza_fail_with ("The window program %s, which GIZA_WINDOW_PROGRAM names, "
                              "cannot be run: %s", named, strerror (errno));
    }

  if (dladdr (reason, &library) != 0 && library.dli_fname)
    {
      const char *slash = strrchr (library.dli_fname, '/');

      if (slash && _giza_try_program (path, size, library.dli_fname,
                                      (int) (slash - library.dli_fname), "/../bin/" PROGRAM))
        return 0;
    }

  if (_giza_try_program (path, size, GIZA_BINDIR, (int) strlen (GIZA_BINDIR), "/" PROGRAM))
    return 0;

  while (place && *place)
    {
      const int length = (int) strcspn (place, ":");

      if (place[0] == '/' && _giza_try_program (path, size, place, length, "/" PROGRAM))
        return 0;
      place += length;
      place += *place == ':';
    }
  return _giza_fail_with ("The window program " PROGRAM " was not found: "
                          "GIZA_WINDOW_PROGRAM can be set to its path");
}

/* The number after that of the last descriptor that can be open */
static int
_giza_end_of_descriptors (void)
{
  DIR *list = opendir ("/dev/fd");
  const struct dirent *entry;
  int last = -1;
  long most;

  while (list && (entry = readdir (list)))
    if (isdigit ((unsigned char) entry->d_name[0]))
      last = MAX (last, atoi (entry->d_name));
  if (list)
    closedir (list);
  if (last >= 0)
    return last + 1 + MORE_DESCRIPTORS;

  most = sysconf (_SC_OPEN_MAX);
  return most > 0 && most < MOST_DESCRIPTORS ? (int) most : MOST_DESCRIPTORS;
}

/* Between fork and exec there can only be functions that a signal handler can call too, as
 * another thread of the program may have had a lock of the system library. */

static void
_giza_close_from (int first, int end)
{
  int fd;

#ifdef HAVE_CLOSE_RANGE
  if (close_range ((unsigned int) first, ~0U, 0) == 0)
    return;
#endif
  for (fd = first; fd < end; fd++)
    close (fd);
}

/* What the program does with signals is not for the window program */
static void
_giza_reset_signals (void)
{
  struct sigaction action;
  sigset_t none;
  int i;

  memset (&action, 0, sizeof (action));
  action.sa_handler = SIG_DFL;
  for (i = 1; i < NSIG; i++)
    sigaction (i, &action, NULL);
  sigemptyset (&none);
  sigprocmask (SIG_SETMASK, &none, NULL);
}

/* Goes on as the window program, which belongs to nobody: a process between it and the program
 * that starts it ends at once. The window program is not the first process of its session, so
 * that it never gets a terminal. */
static void
_giza_become_program (const char *program, int out, int end)
{
  char name[] = GIZA_SCREEN_SERVE;
  char *arguments[] = { (char *) program, name, NULL };
  unsigned char message[1 + sizeof (int)] = { GIZA_SCREEN_IS_MISSING };
  /* above those that get their numbers below */
  int report = fcntl (out, F_DUPFD, GIZA_SCREEN_PIPE + 1);
  int null, error;
  pid_t child;

  setsid ();
  child = fork ();
  if (child > 0)
    _exit (0);

  if (child == 0 && report >= 0)
    {
      _giza_reset_signals ();
      null = open ("/dev/null", O_RDWR);
      if (chdir ("/") == 0 && null >= 0 && dup2 (null, STDIN_FILENO) >= 0
          && dup2 (null, STDOUT_FILENO) >= 0 && dup2 (null, STDERR_FILENO) >= 0
          && dup2 (report, GIZA_SCREEN_PIPE) >= 0)
        {
          report = GIZA_SCREEN_PIPE;
          _giza_close_from (GIZA_SCREEN_PIPE + 1, end);
          execv (program, arguments);
        }
    }
  error = errno;
  memcpy (message + 1, &error, sizeof (error));
  if (write (report, message, sizeof (message)) < 0)
    _exit (2);
  _exit (1);
}

/* The seconds that the window program has to get ready */
static double
_giza_start_seconds (void)
{
  return _giza_environment ("SSH_CONNECTION") ? REMOTE_START_SECONDS : START_SECONDS;
}

/* Reads what the window program says until it is ready or closes the pipe, and returns the
 * number of bytes, or -1 if the time is over */
static int
_giza_read_report (int fd, char *report, size_t size)
{
  const double until = _giza_seconds () + _giza_start_seconds ();
  size_t length = 0;
  ssize_t n = 1;

  while (length < size && (length == 0 || report[0] != GIZA_SCREEN_IS_READY))
    {
      if (_giza_wait_for_socket (fd, POLLIN, until) == GIZA_SOCKET_SLOW)
        return -1;
      n = read (fd, report + length, size - length);
      if (n > 0)
        length += (size_t) n;
      else if (n == 0 || errno != EINTR)
        break;
    }
  return (int) length;
}

/* Waits until the window program is ready. If it says something else, or nothing for too long,
 * that is an error. It ends by itself if nobody waits for it any more. */
static int
_giza_wait_until_ready (int fd, const char *program)
{
  char report[512];
  const int length = _giza_read_report (fd, report, sizeof (report) - 1);
  int error;

  if (length < 0)
    return _giza_fail_with ("The window program %s was not ready after %g s", program,
                            _giza_start_seconds ());
  report[length] = '\0';
  if (report[0] == GIZA_SCREEN_IS_READY)
    return 0;
  if (report[0] == GIZA_SCREEN_IS_REFUSED && length > 1)
    return _giza_fail_with ("%s", report + 1);
  if (report[0] == GIZA_SCREEN_IS_MISSING && length == 1 + (int) sizeof (error))
    {
      memcpy (&error, report + 1, sizeof (error));
      return _giza_fail_with ("The window program %s cannot be run: %s", program,
                              strerror (error));
    }
  return _giza_fail_with ("The window program %s ended before it was ready", program);
}

/* Starts the window program and waits until it is ready */
static int
_giza_start_program (void)
{
  char program[MAX_PATH];
  sigset_t all, before;
  int ends[2], end, error, failed;
  pid_t child;

  if (_giza_find_program (program, sizeof (program)) != 0)
    return 1;
  if (pipe (ends) != 0)
    return _giza_fail_with ("The window program cannot be started: %s", strerror (errno));
  fcntl (ends[0], F_SETFD, FD_CLOEXEC);
  fcntl (ends[1], F_SETFD, FD_CLOEXEC);
  end = _giza_end_of_descriptors ();

  /* a handler of this program must not run in the new process */
  sigfillset (&all);
  sigprocmask (SIG_SETMASK, &all, &before);
  child = fork ();
  if (child == 0)
    _giza_become_program (program, ends[1], end);
  error = errno;
  sigprocmask (SIG_SETMASK, &before, NULL);
  close (ends[1]);
  if (child < 0)
    {
      close (ends[0]);
      return _giza_fail_with ("The window program cannot be started: %s", strerror (error));
    }

  while (waitpid (child, NULL, 0) < 0 && errno == EINTR)
    ;
  failed = _giza_wait_until_ready (ends[0], program);
  close (ends[0]);
  return failed;
}

/*************************************************************
 *
 *  Connecting
 *
 *************************************************************/

/* Waits for an answer, which has to have one type. With NOTHING every answer is an error,
 * whose reason is the one that the window program gives if there is one. Returns 0, REFUSED or
 * OVER. */
static int
_giza_get_answer (int fd, int wanted, giza_message_t *answer, double until)
{
  giza_message_t message;
  giza_reader_t contents;
  giza_socket_status_t status;
  int is_last, failed = OVER;

  memset (&message, 0, sizeof (message));
  status = _giza_message_receive (fd, &message, until);
  if (status == GIZA_SOCKET_FINE && message.type == (uint32_t) wanted)
    {
      if (answer)
        *answer = message;
      else
        _giza_message_free (&message);
      return 0;
    }

  if (status == GIZA_SOCKET_FINE && message.type == GIZA_MESSAGE_FAILED)
    {
      contents = _giza_message_contents (&message);
      _giza_read_text (&contents, reason, sizeof (reason));
      is_last = _giza_read_byte (&contents, 1);
      if (contents.error || reason[0] == '\0')
        status = GIZA_SOCKET_BAD;
      else
        failed = is_last ? OVER : REFUSED;
    }
  else if (status == GIZA_SOCKET_ENDED)
    _giza_fail_with ("The window program has stopped");
  else if (status == GIZA_SOCKET_SLOW)
    _giza_fail_with ("The window program does not answer");
  else if (status == GIZA_SOCKET_NO_MEMORY)
    _giza_fail_with ("There is not enough memory for what the window program sends");
  else
    status = GIZA_SOCKET_BAD;
  if (status == GIZA_SOCKET_BAD)
    _giza_fail_with ("The window program sent something that cannot be read");
  _giza_message_free (&message);
  return failed;
}

/* Sends a message. If the other end is closed there can be a reason why, which comes after the
 * answer that is awaited from before, or NOTHING. It gives up at some time, unless that is 0.
 * Returns 0, or REFUSED if nothing was sent, or OVER. */
static int
_giza_send_message (int fd, giza_message_type_t type, const giza_bytes_t *contents, int awaited,
                    double until)
{
  switch (_giza_message_send (fd, type, contents, until))
    {
    case GIZA_SOCKET_FINE:
      return 0;
    case GIZA_SOCKET_NO_MEMORY:
      return _giza_fail_with ("There is not enough memory to draw in the window");
    case GIZA_SOCKET_BAD:
      return _giza_fail_with ("This is too much for a window");
    case GIZA_SOCKET_SLOW:
      _giza_fail_with ("The window program does not answer");
      return OVER;
    default:
      until = _giza_seconds () + 1.;
      if (_giza_get_answer (fd, awaited, NULL, until) == 0)
        _giza_get_answer (fd, NOTHING, NULL, until);
      return OVER;
    }
}

/**
 * Sends a message and waits for the answer
 */
int
_giza_screen_ask (int fd, giza_message_type_t type, const giza_bytes_t *contents,
                  giza_message_type_t wanted, giza_message_t *answer)
{
  const int failed = _giza_send_message (fd, type, contents, NOTHING, 0.);

  return failed ? failed : _giza_get_answer (fd, wanted, answer, 0.);
}

/* Connects to a socket. Returns the descriptor, -1 after an error, or GIZA_SCREEN_NOBODY if no
 * program listens there. */
static int
_giza_connect_socket (const char *path, double until)
{
  struct sockaddr_un address;
  int fd, error;

  memset (&address, 0, sizeof (address));
  address.sun_family = AF_UNIX;
  snprintf (address.sun_path, sizeof (address.sun_path), "%s", path);

  for (;;)
    {
      fd = socket (AF_UNIX, SOCK_STREAM, 0);
      if (fd >= 0 && _giza_prepare_socket (fd) == 0
          && connect (fd, (const struct sockaddr *) &address, sizeof (address)) == 0)
        return fd;
      error = errno;
      if (fd >= 0)
        close (fd);
      if (error == ENOENT || error == ECONNREFUSED || error == ECONNRESET)
        return GIZA_SCREEN_NOBODY;
      /* there can be no room at present for one more that waits */
      if ((error != EAGAIN && error != EINPROGRESS && error != EINTR)
          || _giza_seconds () >= until)
        {
          _giza_fail_with ("The window program cannot be reached through %s: %s", path,
                           strerror (error));
          return -1;
        }
      _giza_pause ();
    }
}

/* Connects to a program and learns its version. The result is that of _giza_screen_connect. If ssh
 * cannot reach the window program of another machine it closes the connection, and if it has lost
 * that machine there is no answer, so that both are the same as if nobody was there. */
static int
_giza_greet (const char *path, int how)
{
  const double until = _giza_seconds () + ANSWER_SECONDS;
  giza_bytes_t version = { NULL, 0, 0, 0 };
  giza_message_t answer;
  giza_socket_status_t status;
  const int fd = _giza_connect_socket (path, until);
  int is_same_user, is_welcome;
  uint32_t other;

  if (fd < 0)
    return fd;

  is_same_user = _giza_is_same_user (fd);
  if (is_same_user == 0)
    {
      close (fd);
      _giza_fail_with ("The program that shows windows belongs to somebody else");
      return -1;
    }

  memset (&answer, 0, sizeof (answer));
  _giza_put_32 (&version, GIZA_SCREEN_PROTOCOL);
  status = is_same_user < 0 ? GIZA_SOCKET_ENDED
    : _giza_message_send (fd, GIZA_MESSAGE_HELLO, &version, until);
  free (version.data);
  if (status == GIZA_SOCKET_FINE)
    status = _giza_message_receive (fd, &answer, until);
  if (status == GIZA_SOCKET_ENDED || (status == GIZA_SOCKET_SLOW && (how & IS_FAR)))
    {
      close (fd);
      return GIZA_SCREEN_NOBODY;
    }

  is_welcome = status == GIZA_SOCKET_FINE && answer.type == GIZA_MESSAGE_WELCOME
    && answer.length >= 4;
  other = is_welcome ? _giza_get_32 (answer.contents.data) : 0;
  _giza_message_free (&answer);
  if (is_welcome && (other == GIZA_SCREEN_PROTOCOL || (how & GIZA_SCREEN_ANY_VERSION)))
    return fd;

  close (fd);
  if (status == GIZA_SOCKET_SLOW)
    _giza_fail_with ("The window program does not answer");
  else if (status == GIZA_SOCKET_NO_MEMORY)
    _giza_fail_with ("There is not enough memory to draw in a window");
  else if (is_welcome && (how & IS_FAR))
    _giza_fail_with ("giza-window on the machine that you logged in from is %s than this giza: "
                     "install the same release on both machines",
                     other < GIZA_SCREEN_PROTOCOL ? "older" : "newer");
  else
    _giza_fail_with (GIZA_OTHER_VERSION);
  return -1;
}

/* Starts the window program, unless another program does it at the same time, and connects */
static int
_giza_start_and_greet (const char *path)
{
  const int lock = _giza_screen_lock (path, GIZA_SCREEN_START,
                                      _giza_start_seconds () + MORE_LOCK_SECONDS);
  int fd;

  if (lock < 0)
    {
      if (errno == EAGAIN)
        _giza_fail_with ("Another program is starting the window program, and has not finished");
      else
        _giza_fail_with ("The file %s%s cannot be locked: %s", path, GIZA_SCREEN_START,
                         strerror (errno));
      return -1;
    }

  fd = _giza_greet (path, 0);
  if (fd == GIZA_SCREEN_NOBODY)
    {
      fd = _giza_start_program () == 0 ? _giza_greet (path, 0) : -1;
      if (fd == GIZA_SCREEN_NOBODY)
        {
          _giza_fail_with ("The window program has stopped");
          fd = -1;
        }
    }
  close (lock);
  return fd;
}

/* Connects to the window program of the machine that the user has logged in from. Returns -1 also
 * if nobody is there. */
static int
_giza_greet_far (const char *path, int how)
{
  int fd;

  if (path[0] != '/')
    {
      _giza_fail_with ("GIZA_WINDOW_SOCKET has to be a path that starts with /");
      return -1;
    }
  if (strlen (path) >= GIZA_MAX_SOCKET_PATH)
    {
      _giza_fail_with ("The path %s in GIZA_WINDOW_SOCKET is too long", path);
      return -1;
    }
  fd = _giza_greet (path, how | IS_FAR);
  if (fd == GIZA_SCREEN_NOBODY)
    {
      _giza_fail_with ("The windows of the machine that you logged in from cannot be reached: "
                       "the session to which GIZA_WINDOW_SOCKET belongs may have ended");
      fd = -1;
    }
  return fd;
}

/**
 * Connects to the program that shows a window: one that has only this window, or else the
 * window program, which can be started. With GIZA_WINDOW_SOCKET it is the window program of
 * another machine, and no other one. Returns the descriptor of the socket, -1, or
 * GIZA_SCREEN_NOBODY.
 */
int
_giza_screen_connect (const char *window, int how)
{
  const char *far = _giza_environment ("GIZA_WINDOW_SOCKET");
  char path[GIZA_MAX_SOCKET_PATH];
  int fd = GIZA_SCREEN_NOBODY;

  if (far)
    return _giza_greet_far (far, how);

  if (window)
    {
      if (_giza_screen_socket (window, path, sizeof (path)) != 0)
        return -1;
      fd = _giza_greet (path, how);
    }
  if (fd != GIZA_SCREEN_NOBODY)
    return fd;

  if (_giza_screen_socket (NULL, path, sizeof (path)) != 0)
    return -1;
  fd = _giza_greet (path, how);
  if (fd == GIZA_SCREEN_NOBODY && (how & GIZA_SCREEN_MAY_START))
    fd = _giza_start_and_greet (path);
  if (fd == GIZA_SCREEN_NOBODY)
    _giza_fail_with ("The window program is not running");
  return fd;
}

/*************************************************************
 *
 *  Drawing in a window
 *
 *************************************************************/

/* Keeps the reason if the connection is over. Returns nonzero if anything has failed. */
static int
_giza_keep_reason (giza_screen_t *screen, int failed)
{
  if (failed == OVER)
    strcpy (screen->reason, reason);
  return failed != 0;
}

/* Sends a message to a screen, after which it awaits an answer of some type, or NOTHING. It gives up
 * at some time, unless that is 0. */
static int
_giza_tell (giza_screen_t *screen, giza_message_type_t type, const giza_bytes_t *contents,
            int awaited, double until)
{
  const int before = screen->awaited;
  int failed;

  screen->awaited = REST_OF_MESSAGE;
  failed = _giza_send_message (screen->fd, type, contents, before, until);
  if (failed != OVER)
    screen->awaited = failed ? before : awaited;
  return failed;
}

/* Waits for the answer that a screen awaits, but not after some time, unless that is 0 */
static int
_giza_hear (giza_screen_t *screen, giza_message_t *answer, double until)
{
  const int awaited = screen->awaited;
  int failed;

  _giza_wait_for_socket (screen->fd, POLLIN, until);
  screen->awaited = REST_OF_MESSAGE;
  failed = _giza_get_answer (screen->fd, awaited, answer, until);
  if (failed != OVER)
    screen->awaited = NOTHING;
  return failed;
}

/* Has to come before each message to a screen. Returns nonzero if nothing more can be sent, which
 * has the same reason each time, as only the first function that fails can get it from the window
 * program.
 *
 * A program can leave any function of this file by a jump out of the handler of a signal, as some
 * do that go on after control-C. What it has left ends here. An answer that it has not read is
 * still to come, and that to CURSOR comes at once after CANCEL. It has until some time for that,
 * unless that is 0. If the program was in the middle of a message, nobody knows where the next one
 * starts. */
static int
_giza_get_ready (giza_screen_t *screen, double until)
{
  int failed;

  if (screen->reason[0])
    return _giza_fail_with ("%s", screen->reason);
  if (screen->awaited == NOTHING)
    return 0;
  if (screen->awaited == REST_OF_MESSAGE)
    {
      _giza_fail_with ("A signal has stopped the program in the middle of a message to the "
                       "window program");
      return _giza_keep_reason (screen, OVER);
    }
  failed = _giza_tell (screen, GIZA_MESSAGE_CANCEL, NULL, screen->awaited, until);
  if (!failed)
    failed = _giza_hear (screen, NULL, until);
  return failed == OVER && _giza_keep_reason (screen, failed);
}

/* Sends a message to a screen and waits for the answer */
static int
_giza_ask_screen (giza_screen_t *screen, giza_message_type_t type, const giza_bytes_t *contents,
                  giza_message_type_t wanted)
{
  const int failed = _giza_tell (screen, type, contents, wanted, 0.);

  return failed ? failed : _giza_hear (screen, NULL, 0.);
}

/**
 * Opens a window or finds the one of that name, and says what its page is. The window program
 * is started if it does not run. Returns NULL if there can be no window.
 */
giza_screen_t *
_giza_screen_open (const giza_screen_request_t *request, giza_screen_page_t *page)
{
  giza_screen_t *screen = calloc (1, sizeof (*screen));
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_message_t answer;
  giza_reader_t reader;
  int failed;

  if (!screen)
    {
      _giza_fail_with ("There is not enough memory to draw in a window");
      return NULL;
    }
  screen->fd = _giza_screen_connect (request->is_private ? NULL : request->name,
                                     GIZA_SCREEN_MAY_START);
  if (screen->fd < 0)
    {
      free (screen);
      return NULL;
    }

  _giza_put_screen_request (&contents, request);
  failed = _giza_screen_ask (screen->fd, GIZA_MESSAGE_OPEN, &contents, GIZA_MESSAGE_OPENED,
                             &answer);
  free (contents.data);
  if (!failed)
    {
      reader = _giza_message_contents (&answer);
      _giza_read_screen_page (&reader, page);
      _giza_message_free (&answer);
      if (reader.error)
        failed = _giza_fail_with ("The window program sent something that cannot be read");
    }
  if (!failed)
    return screen;

  close (screen->fd);
  free (screen);
  return NULL;
}

/**
 * Sends steps to be added to the page, whose size is in inches. They stay those of the caller.
 * There is no answer, so an error can be one of the steps that were sent before. Returns
 * GIZA_SCREEN_TOO_MUCH if none of them was sent for that reason.
 */
int
_giza_screen_send (giza_screen_t *screen, const giza_drawing_t *steps, double width,
                   double height)
{
  giza_saved_page_t page = { width, height, (giza_drawing_t *) steps };
  const giza_saved_file_t file = { 1, &page };
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  int failed;

  if (_giza_get_ready (screen, 0.) != 0)
    return 1;
  if (steps->nsteps == 0)
    return 0;

  switch (_giza_saved_encode (&file, &contents.data, &contents.length))
    {
    case 0:
      break;
    case GIZA_SAVED_TOO_MUCH:
      _giza_fail_with ("It could take too much to draw this in a window");
      return GIZA_SCREEN_TOO_MUCH;
    case GIZA_SAVED_FONT_FILE:
      return _giza_fail_with ("A window cannot have text in a font from a file");
    default:
      return _giza_fail_with ("There is not enough memory to draw in the window");
    }
  failed = _giza_tell (screen, GIZA_MESSAGE_STEPS, &contents, NOTHING, 0.);
  free (contents.data);
  return _giza_keep_reason (screen, failed);
}

/**
 * Clears the window and gives its page a size in its own units
 */
int
_giza_screen_change_page (giza_screen_t *screen, int width, int height)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  int failed;

  if (_giza_get_ready (screen, 0.) != 0)
    return 1;
  _giza_put_32 (&contents, (uint32_t) width);
  _giza_put_32 (&contents, (uint32_t) height);
  failed = _giza_ask_screen (screen, GIZA_MESSAGE_PAGE, &contents, GIZA_MESSAGE_DONE);
  free (contents.data);
  return _giza_keep_reason (screen, failed);
}

/**
 * Asks how large a page of some size, in its own units, is on the screen, and the window with it.
 * The page can be one that the window does not have yet. This fails if the user has closed the
 * window.
 */
int
_giza_screen_measure (giza_screen_t *screen, int width, int height, giza_screen_size_t *size)
{
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_message_t answer;
  giza_reader_t reader;
  int failed;

  if (_giza_get_ready (screen, 0.) != 0)
    return 1;
  _giza_put_32 (&contents, (uint32_t) width);
  _giza_put_32 (&contents, (uint32_t) height);
  failed = _giza_tell (screen, GIZA_MESSAGE_MEASURE, &contents, GIZA_MESSAGE_MEASURED, 0.);
  free (contents.data);
  if (!failed)
    failed = _giza_hear (screen, &answer, 0.);
  if (failed)
    return _giza_keep_reason (screen, failed);

  reader = _giza_message_contents (&answer);
  _giza_read_screen_size (&reader, size);
  _giza_message_free (&answer);
  if (reader.error)
    return _giza_fail_with ("The window program sent something that cannot be read");
  return 0;
}

/* Lets the window program wait for the user, and returns what that has done. If something can be
 * read from fd first, which can be -1, that is over, and the key is 0. */
static int
_giza_wait_for_key (giza_screen_t *screen, const giza_cursor_request_t *request, int fd,
                    giza_screen_key_t *key)
{
  struct pollfd polled[2];
  giza_bytes_t contents = { NULL, 0, 0, 0 };
  giza_message_t answer;
  giza_reader_t reader;
  int is_cancelled = 0, failed;

  if (_giza_get_ready (screen, 0.) != 0)
    return 1;
  _giza_put_cursor_request (&contents, request);
  failed = _giza_tell (screen, GIZA_MESSAGE_CURSOR, &contents, GIZA_MESSAGE_KEY, 0.);
  free (contents.data);
  if (!failed && fd >= 0)
    {
      polled[0].fd = screen->fd;
      polled[1].fd = fd;
      polled[0].events = polled[1].events = POLLIN;
      polled[0].revents = 0;
      while (poll (polled, 2, -1) < 0 && errno == EINTR)
        ;
      is_cancelled = polled[0].revents == 0;
      if (is_cancelled)
        failed = _giza_tell (screen, GIZA_MESSAGE_CANCEL, NULL, GIZA_MESSAGE_KEY, 0.);
    }
  if (!failed)
    failed = _giza_hear (screen, &answer, 0.);
  if (failed)
    return _giza_keep_reason (screen, failed);

  reader = _giza_message_contents (&answer);
  _giza_read_screen_key (&reader, key);
  _giza_message_free (&answer);
  if (reader.error)
    return _giza_fail_with ("The window program sent something that cannot be read");
  return key->key == 0 && !is_cancelled ? GIZA_SCREEN_CLOSED : 0;
}

/**
 * Waits until the user has pressed a key or a button in a window, which is shown if it is not.
 * Returns the character and the place of the cursor on the page, but not after a failure, or if
 * the user has closed the window.
 */
int
_giza_screen_cursor (giza_screen_t *screen, const giza_cursor_request_t *request, double *x,
                     double *y, char *ch)
{
  giza_screen_key_t key;
  const int failed = _giza_wait_for_key (screen, request, -1, &key);

  if (failed)
    return failed;
  *x = key.x;
  *y = key.y;
  *ch = (char) key.key;
  return 0;
}

/**
 * Waits until the user has pressed a button in a window, which stays as it is, or until
 * something can be read from fd. Returns the character of the button, or 0.
 */
int
_giza_screen_click (giza_screen_t *screen, int fd, char *ch)
{
  giza_cursor_request_t request;
  giza_screen_key_t key;
  int failed;

  memset (&request, 0, sizeof (request));
  request.only_clicks = 1;
  failed = _giza_wait_for_key (screen, &request, fd, &key);
  if (!failed)
    *ch = (char) key.key;
  return failed;
}

/**
 * Has to come before the last steps are sent and the screen is closed. If the program has left a
 * wait by a jump, the user does not want to wait for that answer again, and a window program that
 * does not give it in some seconds is given up. What has been sent to it before still counts.
 */
void
_giza_screen_end_wait (giza_screen_t *screen)
{
  _giza_get_ready (screen, _giza_seconds () + LAST_SECONDS);
}

/**
 * Waits until everything is painted
 */
int
_giza_screen_finish (giza_screen_t *screen)
{
  if (_giza_get_ready (screen, 0.) != 0)
    return 1;
  return _giza_keep_reason (screen, _giza_ask_screen (screen, GIZA_MESSAGE_CLOSE, NULL,
                                                      GIZA_MESSAGE_DONE));
}

/**
 * Ends the connection and frees the screen, which can be NULL. This does not wait.
 */
void
_giza_screen_free (giza_screen_t *screen)
{
  if (!screen)
    return;
  close (screen->fd);
  free (screen);
}
