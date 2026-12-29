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
#include <objc/message.h>
#include <objc/runtime.h>

/* What the program is: 0 for one with an icon in the Dock, and 1 for one without, whose
 * windows are not among those of the programs that Command-Tab shows */
#define ACTIVATION_POLICY 1

void _giza_set_activation_policy (void);

/**
 * Sets the policy, after SDL has started, which has a policy of its own
 */
void
_giza_set_activation_policy (void)
{
  const id program = ((id (*) (Class, SEL)) objc_msgSend) (objc_getClass ("NSApplication"),
                                                           sel_registerName
                                                           ("sharedApplication"));

  ((BOOL (*) (id, SEL, long)) objc_msgSend) (program,
                                             sel_registerName ("setActivationPolicy:"),
                                             ACTIVATION_POLICY);
}
#else
typedef int giza_nothing_for_macos_t;     /* C has no empty files */
#endif
