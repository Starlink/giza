giza - a scientific plotting library for C/Fortran
==================================================

About
-----
A 2D scientific plotting library built on cairo. Provides uniform output to pdf, ps, png and X-Windows. Written in C with no dependencies (other than cairo) as a direct replacement for PGPLOT.

Features
--------
- 2D plotting library
- Output to png, ps, eps, pdf, svg, mp4, X-window and macOS native Cocoa window (/osx)
- Interactivity via cursor calls (similar to PGCURS, PGBAND)
- Includes PGPLOT interface that compiles replacement versions of libpgplot and libcpgplot with many backwards compatible features
- most of PGPLOT API implemented
- Minimal dependencies: depends only on standard system libraries (cairo, png, X11)
- Written in standard C with a Fortran 90/95/2003 interface
- Compiles as a standalone library or can be incorporated into other codes
- Interface routines handle both float and double precision input
- Streamplot of 2D vector fields
- Easily called from Fortran/C/C++ code
- Originally written as a backend for SPLASH, in stable use now for more than 15 years

Status
------
![build](https://github.com/danieljprice/giza/workflows/build/badge.svg)

Install
-------
Type:
```
./configure
make install
```
You will need a C compiler, cairo (1.14 or later) and X11 development packages.
On macOS, the native Cocoa window driver (/osx) is built automatically.
To use it, rename your main() to giza_main() and link with -lgiza-osxcocoa-main
in addition to -lgiza. See src/giza-osxcocoa-main.h for details.
The device can also be opened as /osxcocoa, /cocoa, /mac or /macos.
If they are
ready to go the above should build giza using gcc,
and "make install" should install under a Linux or Mac operating system.

To install in a special location (e.g. your userspace), use:
```
./configure --prefix=${HOME}
make install
```

If you have X11 or cairo installed in a custom location, or you don't have pkg-config installed, specify the location with the following flags:
```
./configure X11_CFLAGS='-I/usr/X11/include' X11_LIBS='-L/usr/X11/lib -lX11'
            CAIRO_CFLAGS='-I/usr/X11/include/cairo' CAIRO_LIBS='-L/usr/X11/lib/cairo -lcairo'
make install
```
These options of ./configure choose what is built:

- `--without-x` leaves out the X window device, /xw.
  With the window program /xw is then a window of that.
- `--disable-cocoa` leaves out the native window of macOS, /osx.
- `--enable-pgplot-pages` gives PostScript, PDF, SVG and PNG files the page size, position and file names of PGPLOT unless a program chooses with `giza_set_page_style`.
  An SVG or PNG file has one page, and the second page of `plot.png` is `plot_2.png`, where PGPLOT has `plot.png_2`.
- `--with-window-program` builds `giza-window`, which is described below.
  It needs SDL 3.2 or later, which only this program is linked with.
  This also adds the devices /xserve and /gwm.

You can find out more configuration options using ./configure --help

The window program
------------------
`giza-window` keeps windows open after the program that draws in them has ended, on X11, Wayland and macOS.
The first program that needs a window starts it, and there is one for each user and display, or on macOS for each user.
These devices draw in its windows, whose page is PGPLOT's:

- `NAME/gwm` and `NAME/xserve` are a window that stays open, in which another program can draw later.
  Without a name it is `xwindows` or `xserve`.
  It is cleared when a program begins a new page, or draws or reads the cursor without one.
  If the device is opened with `/append` only the second new page clears it.
- `/xw` is a window that goes when the device is closed, if giza is built without its own X window.

A window that is closed keeps its drawing, and is shown again when a program opens it.
What is under something that was drawn later is forgotten.
If the rest takes too much memory, the older half becomes an image, which is not painted again in more detail when the window gets larger.
`giza-window` ends when no window has been open for an hour, and no program has been connected.
If it was started in a session of `ssh` this is a minute, as `ssh -X` and `ssh -Y` wait at the end of the session for all programs that use its display.
The session waits for a window that is open too, and `giza-window stop` closes all windows and ends at once.
In a session of `ssh` a program waits up to 60 seconds until `giza-window` is ready, in place of 10, as a display on another machine can be slow.
These commands are for its user:
```
giza-window make NAME --size 780x512 --position 100,100 --title TITLE --background white --foreground '#336699' --iconic
giza-window destroy NAME
giza-window list
giza-window stop
giza-window ssh HOST
giza-window help
```
`--width 780` and `--height 512` give one side of the size, and are stronger than `--size`.
The list has the name of a window on each line, and after a tab the word `closed` if the user has closed it.
`giza-window ssh` is described below.
On macOS Command-W closes a window, Command-M minimizes it, and Command-Q ends `giza-window` and all windows.
Programs find it through a socket, in a directory that only its user can look into.
These environment variables change how it is found and when it ends:

- `GIZA_WINDOW_PROGRAM` is the path of `giza-window`, if it is not where giza is installed.
- `GIZA_WINDOW_DIR` is the directory for the socket, which nobody else may have access to.
- `GIZA_WINDOW_IDLE` is the number of seconds after which it ends, in place of an hour, or of a minute in a session of `ssh`.
- `GIZA_WINDOW_MEMORY` is the number of megabytes that the drawing of one window can take, in place of 500.
  There is no limit for all windows together.

Defaults for new windows
------------------------
The file `.Xdefaults` in the home directory can say how large the windows are, where they are and which colors they have:
```
! all windows
giza*geometry: 600x450
giza*background: white
giza*foreground: #336699

! the window x2windows, which a second /gwm without a name opens
giza*x2windows*geometry: 1000x700+50+80
giza*x2windows*background: black
giza*x2windows*foreground: yellow
```
Without `.Xdefaults` the file `.Xresources` is read.
It is a file for programs of X, but `giza-window` reads it itself, also on Wayland and macOS.
What was loaded with `xrdb` does not count.
`giza-window` reads the file on the machine with the windows whenever it makes one, and a window that is there stays as it is.

These are the properties of a window:

- `geometry` is `WIDTHxHEIGHT+X+Y` in pixels, or a part of that.
  If there is only a place the size is 800x600.
  With `-` in place of a `+` the window system chooses the place.
- `background` and `foreground` are the name of a color, `#` with 3, 6, 9 or 12 digits, or `rgb:RR/GG/BB`.
  A light background needs a line for the foreground too, which is white without one.
- `title` is the title of the window.
- `iconic` is `true` if the window is minimized at first.

What a program or an option of `giza-window make` chooses is stronger than the file.
The file is stronger than `PGPLOT_BACKGROUND` and `PGPLOT_FOREGROUND`, and without any of these a window is white on black.
A value that cannot be used is left out.
`giza-window make NAME` writes which one that is, but a program that opens a device does not.

These names of colors are always known: `black`, `white`, `red`, `green`, `blue`, `cyan`, `magenta`, `yellow`, `orange`, `gray`, `darkgray`, `lightgray`, `brown`, `pink`, `purple`, `darkgreen` and `skyblue`, also with `grey` for `gray`.
All others, such as `wheat`, are known if there is a file `rgb.txt` with them.
PGPLOT's file is looked at first, and can have another color for a name above.
`PGPLOT_RGB` is its path, or `PGPLOT_DIR` its directory, and else it is in `/usr/local/pgplot`.
The file of X11 comes last, and is in `/usr/share/X11`, `/opt/X11/share/X11`, `/etc/X11` or `/usr/lib/X11`.
`giza-window` has these variables from the program that started it.
For its options `giza-window make` has them from its user, and also looks for `rgb.txt` in the current directory.

If several lines are for the same property, the one counts that X would choose.
The full name of a property is `giza.WINDOW.PROPERTY`, or `Giza.WINDOW.Property` with the class of the program and of the property in place of their names.
`*` stands for any number of parts, and `?` for one.
Thus `*background` is for the windows of giza and for all programs of X.
Lines for GWM, the window manager of Starlink, count too, such as `gwm*xwindows*geometry` or `Gwm*background`.
If a line for each is as good as the other, that of giza counts.
A private window of `/xw` has no name, and gets what is for all windows.

Windows for programs on another machine
---------------------------------------
`giza-window ssh HOST` logs in to another machine with `ssh`, and programs there draw in windows on this one.
Only what they draw goes over the network, and no X server is needed on either side.
`giza-window ssh HOST COMMAND` runs a command there and returns its status, and before `HOST` there can be options of `ssh`.
On both machines it needs OpenSSH 6.7 or later, and the same release of giza with `giza-window`.
`giza-window` runs the `ssh` that is found on `PATH`, with the terminal as it is, so that passwords and keys are only seen by `ssh`.
`giza-window ssh -v HOST` shows what `ssh` is told to run there, after `Sending command:`.
A login has a terminal there if the input here is one, and a command if the output is one too, unless `-T` or `-t` before `HOST` says something else.
The options `-f`, `-N`, `-O`, `-Q`, `-s` and `-W` are not possible, as `ssh` would go on in the background or run no command with them.

`ssh` ends at once if a forwarding is not possible, which includes those that `~/.ssh/config` has for the machine.
If there is a `LocalForward` or `RemoteForward`, its port is in use when a second session begins: another `Host` entry with the same `HostName`, and without these lines, is the remedy.
The other machine has to allow the forwarding of a socket, which it does unless `AllowStreamLocalForwarding` in its `sshd_config` says no.

`GIZA_WINDOW_SOCKET` is set in such a session, and names a socket that `ssh` connects with `giza-window` here.
Programs that have it use no other windows, and start no window program.
If the session or `giza-window` here has ended, they say that the windows cannot be reached.
A shell that outlives its session, as in `tmux` or `screen`, still has the name of the old socket.
After the next login its `GIZA_WINDOW_SOCKET` has to be set to the value that this variable has in the new session, or be unset to use windows on that machine again.

Programs on the other machine can draw in your windows and read your clicks and the keys that you type in them.
Use it only with machines that you trust.

Basic usage (using giza directly, not via pgplot interface)
-----------
For simple examples, you can try compiling some of the examples in the tests/ directory, e.g.
```
cd giza/tests/C/
make test-png
./test-png
%giza: test_0000.png created
%giza: test_0001.png created
%giza: test_0002.png created
%giza: test_0003.png created
%giza: test_0004.png created
%giza: test_0005.png created
%giza: test_0006.png created
%giza: test_0007.png created
%giza: test_0008.png created
%giza: test_0009.png created
```
Or for a Fortran equivalent:
```
cd giza/tests/F90/
make test-2D
./test-2D
```

PGPLOT replacement usage
------------------------
giza compiles a version of libpgplot that can be used as a drop-in replacement
for the original PGPLOT libraries

If you want to test a program that previously used PGPLOT, then first compile
and install giza as above (which by default will install libraries
to /usr/local/lib). Then on a Mac you would type:
 (assuming a Mac with giza libraries installed to /usr/local/lib), just type:
```
export DYLD_LIBRARY_PATH=/usr/local/lib:${DYLD_LIBRARY_PATH}
```
or in Linux
```
export LD_LIBRARY_PATH=/usr/local/lib:${LD_LIBRARY_PATH}
```
then run your PGPLOT-based program (you don't even need to recompile it).
That is, as long as giza's version of pgplot libraries are first in the shared
library path, they are the ones that will be used.

There are some basic examples of PGPLOT usage (mainly written for my own testing)
in the F90 dir:
```
cd giza/test/F90
make test-pgaxis test-pgncur
./test-pgaxis
./test-pgncur
```

On PGPLOT's pages, which `--enable-pgplot-pages` or `giza_set_page_style` chooses, text is read as PGPLOT reads it, but giza guesses which hyphens are minus signs.
PGPLOT's own fonts draw every `-` as a line that is as long as a minus sign.
In other fonts it is a short hyphen, which looks wrong in `-1`, so giza draws the character U+2212 where a `-` seems to be a minus sign.
This is a heuristic with the following rule.
A digit has to follow the `-`, or a point and a digit.
Directly before it there can be no letter, no digit, no graph marker and none of `._-)]}`, but the `E` or `e` of a number such as `1.5E-3` is allowed.
A character that is not ASCII counts as a letter, unless it is an arrow or a mathematical operator such as `×`.
The sequences `\u` and `\d`, which begin and end a superscript or subscript, allow a minus sign after them.
A sequence that draws nothing, such as `\fr`, is passed over, and what is before it counts.
So `x = -1`, `(-3,-4)` and `10\u-5\d` have minus signs, and `2026-12-31`, `10-20` and `NGC-1068` have hyphens.
If a hyphen is taken for a minus sign, as in the range `5 -10`, it is the long line that PGPLOT draws for every `-`.
If a minus sign is not found, as in `x-1`, it stays short.
A program can say what it wants: `\(2231)` or the character U+2212 in UTF-8 is always a minus sign, and `\m45` is always a hyphen.

License
-------
Copyright (c) 2010-2026 Daniel Price, James Wetter and the contributors listed in AUTHORS.

giza is free software licensed under the GNU Lesser General Public License
version 3 or later (LGPL-3.0+). See COPYING.LESSER for the full LGPL text;
COPYING contains the GNU General Public License, which applies to combined
works as specified in section 3 of the LGPL.
