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
 * What the window program tells macOS itself, without SDL. This is a file of its own, as giza
 * and Objective-C both have a name "id".
 */

#ifdef __APPLE__
#include "giza-window-macos.h"
#include <objc/message.h>
#include <objc/runtime.h>
#include <stdint.h>
#include <sys/types.h>
#include <unistd.h>

/* What the program is: 0 for one with an icon in the Dock, and 1 for one without, whose
 * windows are not among those of the programs that Command-Tab shows */
#define ACTIVATION_POLICY 1

/* NSWindowAnimationBehaviorNone */
#define NO_ANIMATION 2

/* NSActivityUserInitiatedAllowingIdleSystemSleep */
#define USED_BY_USER UINT64_C (0x00EFFFFF)

static id application;            /* the NSApplication, if SDL uses the screen */
static id front;                  /* the NSRunningApplication that had the keyboard, or nil */
static pid_t receiver;            /* the program that the keyboard was given back to, or 0 if
                                     macOS chooses one */
static int is_on_its_way;         /* the keyboard went there, no other program than this one has
                                     been seen to have it since then, and the time that it takes
                                     is not over */

/*************************************************************
 *
 *  Messages to objects
 *
 *************************************************************/

/* The function that sends all messages. It has to be called as one of the type of the method, which
 * is not its own. A compiler does not take that for a mistake if it comes from here. */
typedef void (*sender_t) (void);

static sender_t
sender (void)
{
  return (sender_t) objc_msgSend;
}

static id
get (id object, const char *message)
{
  return ((id (*) (id, SEL)) sender ()) (object, sel_registerName (message));
}

static id
get_of_class (const char *name, const char *message)
{
  return get ((id) objc_getClass (name), message);
}

static void
tell (id object, const char *message)
{
  ((void (*) (id, SEL)) sender ()) (object, sel_registerName (message));
}

static void
tell_with (id object, const char *message, id argument)
{
  ((void (*) (id, SEL, id)) sender ()) (object, sel_registerName (message), argument);
}

static int
is_true (id object, const char *message)
{
  return ((BOOL (*) (id, SEL)) sender ()) (object, sel_registerName (message)) != NO;
}

static int
has (id object, const char *message)
{
  return ((BOOL (*) (id, SEL, SEL)) sender ())
    (object, sel_registerName ("respondsToSelector:"), sel_registerName (message)) != NO;
}

/* Objects that others return are freed when this is told to "drain" */
static id
start_pool (void)
{
  return get (get_of_class ("NSAutoreleasePool", "alloc"), "init");
}

static pid_t
process_of (id program)
{
  return ((pid_t (*) (id, SEL)) sender ()) (program, sel_registerName ("processIdentifier"));
}

/* The NSRunningApplication that has the keyboard, or nil */
static id
get_front (void)
{
  return get (get_of_class ("NSWorkspace", "sharedWorkspace"), "frontmostApplication");
}

/* The NSRunningApplication of a process, or nil if that has ended */
static id
get_program (pid_t process)
{
  return ((id (*) (id, SEL, pid_t)) sender ())
    ((id) objc_getClass ("NSRunningApplication"),
     sel_registerName ("runningApplicationWithProcessIdentifier:"), process);
}

static void
forget_front (void)
{
  if (front)
    tell (front, "release");
  front = nil;
}

/*************************************************************
 *
 *  What the window program needs
 *
 *************************************************************/

/**
 * Sets the policy, which SDL leaves as it is
 */
void
_giza_macos_set_policy (void)
{
  ((BOOL (*) (id, SEL, long)) sender ())
    (get_of_class ("NSApplication", "sharedApplication"),
     sel_registerName ("setActivationPolicy:"), ACTIVATION_POLICY);
}

/**
 * SDL shows windows on the screen
 */
void
_giza_macos_start (void)
{
  _giza_macos_set_policy ();
  application = get_of_class ("NSApplication", "sharedApplication");
}

/**
 * A window can be shown again after _giza_macos_hide, or after the user has hidden the program
 */
void
_giza_macos_unhide (void)
{
  if (application)
    tell (application, "unhideWithoutActivation");
}

/**
 * Puts a window before those of all programs, but does not give it the keyboard
 */
void
_giza_macos_put_in_front (void *window)
{
  if (application && window)
    tell ((id) window, "orderFrontRegardless");
}

/**
 * Lets a window go from the screen at the next look for events. Otherwise macOS fades it out for
 * 0.3 seconds, and it goes only if there is a look after that.
 */
void
_giza_macos_do_not_fade (void *window)
{
  if (application && window)
    ((void (*) (id, SEL, long)) sender ())
      ((id) window, sel_registerName ("setAnimationBehavior:"), NO_ANIMATION);
}

/**
 * Remembers which program has the keyboard, unless it is this one. While the keyboard goes back
 * macOS still says that this one has it, and then it is the program that gets it.
 */
void
_giza_macos_remember_front (void)
{
  id pool, now;

  if (!application)
    return;
  pool = start_pool ();
  now = get_front ();
  if (!now || process_of (now) == getpid ())
    now = is_on_its_way && receiver != 0 ? get_program (receiver) : nil;
  if (now)
    {
      get (now, "retain");
      forget_front ();
      front = now;
    }
  is_on_its_way = 0;
  tell (pool, "drain");
}

/**
 * Gives the keyboard back to the program that is remembered, unless that one has ended or the user
 * has given the keyboard to another one. Returns whether it does that, which takes some time.
 */
int
_giza_macos_give_back (void)
{
  const int is_given = application && front && is_true (application, "isActive")
    && !is_true (front, "isTerminated");
  id pool, own;

  if (is_given)
    {
      pool = start_pool ();
      receiver = process_of (front);
      is_on_its_way = 1;
      /* from macOS 14 on a program can only give away what it has */
      if (has (application, "yieldActivationToApplication:")
          && has (front, "activateFromApplication:options:"))
        {
          own = get_of_class ("NSRunningApplication", "currentApplication");
          tell_with (application, "yieldActivationToApplication:", front);
          ((BOOL (*) (id, SEL, id, unsigned long)) sender ())
            (front, sel_registerName ("activateFromApplication:options:"), own, 0);
        }
      else
        ((BOOL (*) (id, SEL, unsigned long)) sender ())
          (front, sel_registerName ("activateWithOptions:"), 0);
      tell (pool, "drain");
    }
  forget_front ();
  return is_given;
}

/**
 * Whether the keyboard is at the program that it was given back to, or still on the way there. If
 * not, the user has given it to another program, or to this one again.
 */
int
_giza_macos_is_given_back (void)
{
  id pool, now;
  pid_t process;

  if (!application)
    return 0;
  pool = start_pool ();
  now = get_front ();
  process = now ? process_of (now) : getpid ();
  tell (pool, "drain");
  if (process == getpid ())
    return is_on_its_way;
  if (receiver == 0)
    receiver = process;
  is_on_its_way = 0;
  return process == receiver;
}

/**
 * The time that the keyboard takes to get to another program is over. It is there, or it stays
 * here. If this program has it later, that is since the user gave it one.
 */
void
_giza_macos_end_giving_back (void)
{
  is_on_its_way = 0;
}

/**
 * The last window is gone, and another program gets the keyboard, if this one has it and does not
 * give it to one already. Returns whether it does that.
 */
int
_giza_macos_hide (void)
{
  const int is_active = application && !is_on_its_way && is_true (application, "isActive");

  if (is_active)
    {
      receiver = 0;
      is_on_its_way = 1;
      tell_with (application, "hide:", nil);
    }
  forget_front ();
  return is_active;
}

/**
 * Says whether the user or another program needs this one. macOS can let the timers of a program
 * wait and lower its priority while it is not in front, none of its windows is seen to change, and
 * it has not said that it does something for the user (App Nap). This says so, for the programs
 * that draw in its windows. The computer can still go to sleep.
 */
void
_giza_macos_stay_awake (int is_used)
{
  static id activity;
  id pool, process;

  if (!application || (activity != nil) == (is_used != 0))
    return;
  pool = start_pool ();
  process = get_of_class ("NSProcessInfo", "processInfo");
  if (is_used)
    {
      const id reason = ((id (*) (id, SEL, const char *)) sender ())
        ((id) objc_getClass ("NSString"), sel_registerName ("stringWithUTF8String:"),
         "Programs draw in its windows");

      activity = ((id (*) (id, SEL, uint64_t, id)) sender ())
        (process, sel_registerName ("beginActivityWithOptions:reason:"), USED_BY_USER, reason);
      get (activity, "retain");
    }
  else
    {
      tell_with (process, "endActivity:", activity);
      tell (activity, "release");
      activity = nil;
    }
  tell (pool, "drain");
}
#else
typedef int giza_nothing_for_macos_t;     /* C has no empty files */
#endif
