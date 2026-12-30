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
 * one
 */

#ifndef GIZA_WINDOW_SSH_H
#define GIZA_WINDOW_SSH_H

/* Runs ssh with some arguments, and returns its status. That is 1 after a message if the windows
 * cannot be used, and 2 after one if there is an option with which that makes no sense. There is no
 * message if the arguments name no machine, or have -h or --help before its name. */
int _giza_window_ssh (int argc, char **argv);
#define GIZA_SSH_NO_HOST -1
#define GIZA_SSH_HELP -2

#endif
