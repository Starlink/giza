/* giza test program — see COPYING.LESSER in the top-level directory.
 * This library is free software; redistribute under the terms of the
 * GNU Lesser General Public License (LGPL, see COPYING.LESSER for details).
 */

/* Test that opening another device leaves the settings kept by giza_save */
#include <giza.h>

#include "check.h"

static int
open_null (void)
{
  const int device = giza_open_device ("/null", "unused");

  CHECK (device > 0);
  return device;
}

static double
height (void)
{
  double ch = 0.;

  giza_get_character_height (&ch);
  return ch;
}

int
main (void)
{
  int first;

  first = open_null ();
  giza_set_character_height (2.);
  giza_save ();
  giza_set_character_height (3.);
  giza_save ();
  giza_set_character_height (4.);

  open_null ();
  giza_close_device ();
  giza_select_device (first);
  giza_restore ();
  CHECK (height () == 3.);

  /* one that stays open */
  open_null ();
  giza_select_device (first);
  giza_restore ();
  CHECK (height () == 2.);

  /* nothing is left of a program that has closed all its devices */
  giza_save ();
  giza_close_devices ();
  first = open_null ();
  giza_set_character_height (5.);
  giza_restore ();
  CHECK (height () == 5.);
  giza_close_devices ();

  return failures;
}
