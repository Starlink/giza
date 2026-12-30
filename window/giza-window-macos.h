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
 * What the window program tells macOS itself, without SDL. Elsewhere, and with a driver of SDL
 * that does not show windows on the screen, none of this does anything.
 */

#ifndef GIZA_WINDOW_MACOS_H
#define GIZA_WINDOW_MACOS_H

#ifdef __APPLE__
void _giza_macos_set_policy (void);      /* before SDL starts, if it uses the screen */
void _giza_macos_start (void);           /* after that. The others do nothing before. */
void _giza_macos_unhide (void);          /* before a window is shown or raised */
void _giza_macos_put_in_front (void *window);    /* an NSWindow, or NULL */
void _giza_macos_do_not_fade (void *window);     /* the same, before it is taken away */
void _giza_macos_remember_front (void);  /* the program that has the keyboard, if another one */
int  _giza_macos_give_back (void);       /* the keyboard to that one. 0 if there is nothing to do */
int  _giza_macos_is_given_back (void);   /* 0 if the user has given it to another one since then */
void _giza_macos_end_giving_back (void); /* it has had the time for that */
int  _giza_macos_hide (void);            /* no window is left. 0 if there is nothing to do */
void _giza_macos_stay_awake (int is_used);       /* whether another program can wait for this one */
#else
static inline void _giza_macos_set_policy (void) {}
static inline void _giza_macos_start (void) {}
static inline void _giza_macos_unhide (void) {}
static inline void _giza_macos_put_in_front (void *window) { (void) window; }
static inline void _giza_macos_do_not_fade (void *window) { (void) window; }
static inline void _giza_macos_remember_front (void) {}
static inline int  _giza_macos_give_back (void) { return 0; }
static inline int  _giza_macos_is_given_back (void) { return 0; }
static inline void _giza_macos_end_giving_back (void) {}
static inline int  _giza_macos_hide (void) { return 0; }
static inline void _giza_macos_stay_awake (int is_used) { (void) is_used; }
#endif

#endif
