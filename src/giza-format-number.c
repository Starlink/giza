/* giza - a scientific plotting library built on cairo
 *
 * Copyright (c) 2010      James Wetter and Daniel Price
 * Copyright (c) 2010-2012 Daniel Price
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
 * The Original code is the giza plotting library.
 *
 * Contributor(s):
 *      James Wetter <wetter.j@gmail.com>
 *      Daniel Price <daniel.price@monash.edu> (main contact)
 */

#include "giza-io-private.h"
#include "giza-private.h"
#include "giza-pgplot-text-private.h"
#include "giza-tick-private.h"
#include <giza.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/*static void _giza_tidy_expo (char *from, int n, char *to); */

/**
 * Utility: giza_format_number
 *
 * Synopsis: Formats a floating point number to a string. str should be of length 16 + number of digits.
 *
 * input:
 *  -mantissa :- The mantissa of the number
 *  -power    :- The power of the number
 *  -form     :- Determine which form to use, see below
 *  -string   :- Gets set to the string
 *  -maxchar  :- The amount of available characters in string
 *
 * Forms:
 *  -GIZA_NUMBER_FORMAT_AUTO :- giza decides
 *  -GIZA_NUMBER_FORMAT_DEC  :- don't use an exponent, unless there are more than ten signifigant figures
 *  -GIZA_NUMBER_FORMAT_EXP  :- Use an exponent
 *
 * An exponent is written as text that the current device draws as a superscript: as PGPLOT
 * does, 1.2\x10\u6\d, on one with GIZA_PAGE_STYLE_PGPLOT, and otherwise 1.2\times10^{6}.
 * If the current device is not open it is for the next one to be opened.
 *
 * A negative number starts with a hyphen, which is one byte that a program can read. The axes
 * of giza have the minus sign U+2212 in its place.
 */
void
giza_format_number (int mantissa, int power, int form, char *string, int maxchar)
{
  int       minus, numDigits, digitsBeforePoint;
  char      tmp[100];
  const int nChar = (maxchar - 1);

  if( nChar < 1 ) {
      _giza_error("giza_format_number", "caller allocated a buffer of only %d characters", maxchar);
      return;
  }

  /* return "0" */
  if (mantissa == 0)
    {
      strcpy (string, "0");
      return;
    }

  /* Check if mantissa is negative, and make it positive */
  minus = mantissa < 0;
  mantissa = abs (mantissa);

  /* Convert the mantissa to a string, and count the number of digits */
  snprintf (tmp, sizeof(tmp), "%i", mantissa);
  numDigits = strlen (tmp);

  /* Remove zeros on the right increasing power as needed */
  while (numDigits > 0 && tmp[numDigits - 1] == '0')
    {
      --numDigits;
      tmp[numDigits] = '\0';
      ++power;
    }
  /* Work out how many digits before the decimal */
  digitsBeforePoint = numDigits + MIN (power, 0);

  /* Integers of four or less digits (or forced integers) */
  if ((power >= 0) && ((form == GIZA_NUMBER_FORMAT_AUTO && (power + numDigits) <= 4) || (form == GIZA_NUMBER_FORMAT_DEC && power + numDigits <= 10)))
    {
      for (; power > 0 && numDigits < (int) (sizeof(tmp)-1); --power)
        {
         tmp[numDigits] = '0';
         ++numDigits;
       }
    }
  /* Decimal without a power */
  else if (form != GIZA_NUMBER_FORMAT_EXP && digitsBeforePoint >= 1 && digitsBeforePoint <= 4 && digitsBeforePoint < numDigits)
    {
      int i;
      for (i = numDigits; i >= digitsBeforePoint ; --i)
        {
         tmp[i+1] = tmp[i];
       }
      tmp[i+1] = '.';
      ++numDigits;
      power = 0;
    }
  /* Otherwise the point goes after first digit and adjust power */
  else
    {
      power = power + numDigits - 1;
      if (form != GIZA_NUMBER_FORMAT_EXP && power == -1)
        {
         int i;
         for (i = numDigits; i >= 0; --i)
           {
             tmp[i+1] = tmp[i];
           }
         tmp[0] = '0';
         power = 0;
         ++numDigits;
       }
      else if (form != GIZA_NUMBER_FORMAT_EXP && power == -2)
        {
         int i;
         for (i = numDigits; i >= 0; --i)
           {
             tmp[i+2] = tmp[i];
           }
         tmp[0] = '0';
         tmp[1] = '0';
         power = 0;
         numDigits += 2;
       }
      if (numDigits > 1)
        {
         int i;
         for (i = numDigits; i > 0; --i)
           {
             tmp[i+1] = tmp[i];
           }
         tmp[1] = '.';
         ++numDigits;
       }
    }
  /* Put in a null character */
  tmp[numDigits] = '\0';

  /* Add in the exponent */
  if (power != 0 && _giza_text_is_pgplot ())
    {
      /* pgnumb.f leaves out a mantissa of 1 */
      if (strcmp (tmp, "1") == 0)
        numDigits = 0;
      snprintf (&tmp[numDigits], sizeof(tmp)-numDigits, "%s10\\u%i\\d",
                numDigits > 0 ? "\\x" : "", power);
    }
  else if (power != 0)
    {
      snprintf (&tmp[numDigits], sizeof(tmp)-numDigits, "\\times10^{%i}", power);
    }

  /* Add leading minus sign if necessary and copy the result to output.
   * According to PGNUMB() description, if the target string is not
   * long enough the hold the result the string should be set to '*'
   * and NC=1. So we do that too.
   * Note: some implementations of snprintf(3) return -1 if truncated,
   * apparently.. */
  const int nprint = snprintf(string, maxchar, (minus ? "%2$c%1$s" : "%1$s"), tmp, '-');
  if( nprint==-1 || nprint>=maxchar )
      strncpy(string, "*", maxchar);
}

/**
 * Puts the minus sign U+2212 in the place of each hyphen of a label that giza has made from a
 * number, where a hyphen can be nothing else. It is as long as the plus sign, and the hyphen of
 * most fonts is much shorter. All labels of axes go through this. The sign has three bytes, and
 * a hyphen stays if size, that of the array, has no room for them.
 */
void
_giza_put_minus_signs (char *label, int size)
{
  static const char sign[] = "\u2212";
  const int longer = (int) sizeof (sign) - 2; /* than a hyphen */
  int left = size - (int) strlen (label) - 1;
  char *hyphen;

  for (hyphen = strchr (label, '-'); hyphen && left >= longer; hyphen = strchr (hyphen, '-'))
    {
      memmove (hyphen + 1 + longer, hyphen + 1, strlen (hyphen));
      memcpy (hyphen, sign, sizeof (sign) - 1);
      left -= longer;
    }
}

/**
 * Writes a number of an axis as giza_format_number does, but with a minus sign if it is negative,
 * and before a negative power of ten.
 */
void
_giza_format_label (int mantissa, int power, int form, char *string, int maxchar)
{
  giza_format_number (mantissa, power, form, string, maxchar);
  _giza_put_minus_signs (string, maxchar);
}

/**
 * Writes the number beside the major tick of an axis that is i intervals from zero.
 */
void
_giza_format_tick (int i, double interval, int form, char *string, int maxchar)
{
  int power;
  double mantissa;

  if (!_giza_text_is_pgplot ())
    {
      power = (int) floor (log10 (fabs (interval)));
      _giza_format_label (i * _giza_nint (interval / pow (10., power)), power,
                          form, string, maxchar);
      return;
    }

  /* pgbox.f gives the interval four more digits, so that 0.25 is written in full */
  power = (int) log10 (fabs (interval)) - 4;
  mantissa = (double) i * _giza_nint (interval / pow (10., power));
  /* where that is more than an integer holds, which pgbox.f does not check, the
   * last digits are left out */
  while (fabs (mantissa) >= INT_MAX)
    {
      mantissa /= 10.;
      ++power;
    }
  _giza_format_label (_giza_nint (mantissa), power, form, string, maxchar);
}

/**
 * Writes a power of ten beside a tick of a logarithmic axis.
 */
void
_giza_format_log_tick (int power, int form, char *string, int maxchar)
{
  /* pgbox.f and pgaxlg.f write it as any other number */
  if (_giza_text_is_pgplot ())
    _giza_format_label (1, power, form, string, maxchar);
  else if (power == 1)
    snprintf (string, maxchar, "10");
  else if (power == 0)
    snprintf (string, maxchar, "1");
  else
    {
      snprintf (string, maxchar, "10^{%i}", power);
      _giza_put_minus_signs (string, maxchar);
    }
}

/**
 * Formats a floating point number to a string, in a fasion for log ticks
 */
/*
void
giza_format_number_log (double power, char *str)
{
  if (fabs (power) < GIZA_ZERO_DOUBLE)
    {
       strcpy (str, "1");
       return;
    }

  if (fabs (power1.) )
    {
      char tmp[100];
      sprintf (tmp, "%s%1f%s", "10^{", power, "}");
      strcpy (str, "tmp");
      return;
    }
}
*/

void giza_set_number_format(int fmt) {
  if (!_giza_check_device_ready ("giza_set_number_format"))
    return;
  if (fmt > GIZA_NUMBER_FORMAT_EXP) {
    _giza_error("giza_set_number_format", "Bad format number");
    return;
  }
  Dev[id].number_format = fmt;
}
