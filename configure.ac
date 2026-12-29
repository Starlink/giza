AC_PREREQ(2.61)
m4_define(giza_version_major,2)
m4_define(giza_version_minor,0)
m4_define(giza_version_micro,2)
AC_INIT([giza],
        [giza_version_major.giza_version_minor.giza_version_micro],
        [daniel.price@monash.edu],[],
        [http://danieljprice.github.io/giza])
AC_CONFIG_AUX_DIR([build])
AM_INIT_AUTOMAKE([1.11 -Wall -Werror -Wno-extra-portability])
m4_ifdef([AM_SILENT_RULES],[AM_SILENT_RULES([yes])])
AC_CONFIG_MACRO_DIRS([m4])
AM_MAINTAINER_MODE([disable])
AC_CANONICAL_HOST
AC_PROG_CC

# ObjC support for macOS driver
# AC_PROG_OBJC looks for gobjc which does not exist on macOS/Xcode;
# force OBJC=clang before calling it so automake gets a working compiler.
case "$host_os" in
  darwin*)
    if test -z "$OBJC"; then
      OBJC="clang"
      OBJCFLAGS="-fobjc-arc"
    fi
    ;;
esac
AC_PROG_OBJC

AC_PROG_FC
AC_CONFIG_HEADERS([config.h])
#
# conditional on whether Fortran compiler found,
# skip compilation of libpgplot.a otherwise
#
AM_CONDITIONAL([HAVE_FC], [test "x$FC" != "x"])
#
# set giza version
#
AC_SUBST(GIZA_VERSION_MAJOR,giza_version_major)
AC_SUBST(GIZA_VERSION_MINOR,giza_version_minor)
AC_SUBST(GIZA_VERSION_MICRO,giza_version_micro)
#
# The following specify the interface version numbers for giza.
# LT_CURRENT is the current interface number
# LT_REVISION is the implementation number of the current interface
# LT_AGE is the difference between the newest and oldest interface implemented
#
# Rules are:
# 1) update LT_REVISION for every public giza release
# 2) update LT_CURRENT if giza interface updated and set LT_REVISION to 0
# 3) increment LT_AGE if interface is backwards compatible
# 4) set LT_AGE to 0 if interface is not backwards compatible
#
AC_SUBST(LT_CURRENT, 3)
AC_SUBST(LT_REVISION, 0)
AC_SUBST(LT_AGE, 1)
LT_INIT([shared])

# macOS: install_name is based on  @rpath , not hard-coding to avoid including exsiting /usr/local/lib 
case "$host_os" in
  darwin*)
    hardcode_into_libs=no
    ;;
esac

#
# cairo and X11 libraries. Use pkg-config if available but provide fallback options if not (OS/X)
#
x11_libs="-L/usr/X11/lib -lX11"
x11_cflags_osx="-I/usr/X11/include"
cairo_libs_osx="-L/usr/X11/lib -lcairo"
cairo_cflags_osx="-I/usr/X11/include"
ft_libs_osx="-L/usr/X11/lib -lfreetype"
ft_cflags_osx="-I/usr/X11/include/freetype2/"
fc_libs_osx="-L/usr/X11/lib -lfontconfig"
fc_cflags_osx="-I/usr/X11/include/fontconfig/"
#
# for cairo have to be careful to return the /usr/X11/include not /usr/X11/include/cairo
# because in the code we always write "include <cairo/cairo.h>" not "include <cairo.h>"
#
PKG_CHECK_MODULES([CAIRO], [cairo],
    [
        CAIRO_INCLUDEDIR=`$PKG_CONFIG --variable=includedir cairo`
        CAIRO_LIBS=`$PKG_CONFIG --libs cairo`
        CAIRO_CFLAGS="-I$CAIRO_INCLUDEDIR"
    ],
    [
        AC_SUBST(CAIRO_LIBS,$cairo_libs_osx)
        AC_SUBST(CAIRO_CFLAGS,$cairo_cflags_osx)
    ])

# cairo_surface_set_device_scale is new in cairo 1.14
AC_MSG_CHECKING([for cairo 1.14 or later])
giza_save_CPPFLAGS=$CPPFLAGS
CPPFLAGS="$CPPFLAGS $CAIRO_CFLAGS"
AC_COMPILE_IFELSE(
    [AC_LANG_SOURCE([[#include <cairo/cairo.h>
#if CAIRO_VERSION < CAIRO_VERSION_ENCODE(1, 14, 0)
#error cairo is too old
#endif]])],
    [AC_MSG_RESULT([yes])],
    [AC_MSG_RESULT([no])
     AC_MSG_ERROR([giza needs cairo 1.14 or later, whose header was not found with $CAIRO_CFLAGS])])
CPPFLAGS=$giza_save_CPPFLAGS

# --- X11 library support ---
# --without-x leaves out the /xw driver and everything that links with libX11
AC_ARG_WITH([x],
    [AS_HELP_STRING([--without-x], [build without X11 and the /xw device])],
    [], [with_x=yes])
AS_IF([test "x$with_x" != "xno"], [
  PKG_CHECK_MODULES([X11], [x11], [], [AC_SUBST(X11_LIBS,$x11_libs) AC_SUBST(X11_CFLAGS,$x11_cflags_osx)])

  AC_MSG_CHECKING([for X11])
  giza_save_CPPFLAGS=$CPPFLAGS
  giza_save_LIBS=$LIBS
  CPPFLAGS="$CPPFLAGS $X11_CFLAGS"
  LIBS="$X11_LIBS $LIBS"
  AC_LINK_IFELSE(
      [AC_LANG_PROGRAM([[#include <X11/Xlib.h>]],
                       [[Display *d = XOpenDisplay(NULL); (void)d;]])],
      [HAVE_X11=yes],
      [HAVE_X11=no])
  CPPFLAGS=$giza_save_CPPFLAGS
  LIBS=$giza_save_LIBS
  AC_MSG_RESULT([$HAVE_X11])
], [
  HAVE_X11=no
  X11_LIBS=
  X11_CFLAGS=-DGIZA_NO_X11
])
AC_SUBST([X11_CFLAGS])
AC_SUBST([X11_LIBS])
AM_CONDITIONAL([HAVE_X11],[test "x$HAVE_X11" = "xyes"])

PKG_CHECK_MODULES([FT], [freetype2], [], [AC_SUBST(FT_LIBS,$ft_libs_osx)  AC_SUBST(FT_CFLAGS,$ft_cflags_osx)])
PKG_CHECK_MODULES([FC], [fontconfig], [], [AC_SUBST(FC_LIBS,$fc_libs_osx) AC_SUBST(FC_CFLAGS,$fc_cflags_osx)])

# --- X window driver ---
AS_IF([test "x$with_x" != "xno"], [
  # Check for the Cairo X11 backend
  AC_MSG_CHECKING([for cairo xlib backend])
  giza_save_CPPFLAGS=$CPPFLAGS
  giza_save_LIBS=$LIBS
  CPPFLAGS="$CPPFLAGS $CAIRO_CFLAGS $X11_CFLAGS"
  LIBS="$CAIRO_LIBS $X11_LIBS $LIBS"
  AC_LINK_IFELSE(
      [AC_LANG_PROGRAM([[#include <cairo/cairo-xlib.h>
#include <X11/Xlib.h>]],
                       [[cairo_surface_t *s = cairo_xlib_surface_create (NULL, 0, NULL, 1, 1);
(void) s;]])],
      [HAVE_CAIRO_XLIB=yes],
      [HAVE_CAIRO_XLIB=no])
  CPPFLAGS=$giza_save_CPPFLAGS
  LIBS=$giza_save_LIBS
  AC_MSG_RESULT([$HAVE_CAIRO_XLIB])
], [
  HAVE_CAIRO_XLIB=no
])
AM_CONDITIONAL([HAVE_CAIRO_XLIB],[test "x$HAVE_CAIRO_XLIB" = "xyes"])

# --- macOS native Quartz window driver ---
OSXCOCOA_CFLAGS=""
OSXCOCOA_LIBS=""
AC_ARG_ENABLE([cocoa],
    [AS_HELP_STRING([--disable-cocoa], [build without the macOS native /osx device])],
    [], [enable_cocoa=yes])
AC_MSG_CHECKING([for Cocoa (macOS native driver)])
case "$enable_cocoa:$host_os" in
  no:*)
    HAVE_OSXCOCOA=no
    AC_MSG_RESULT([no (disabled)])
    ;;
  *:darwin*)
    if pkg-config --exists cairo 2>/dev/null; then
      OSXCOCOA_CFLAGS=$(pkg-config --cflags cairo)
      OSXCOCOA_LIBS="-framework Cocoa -framework CoreGraphics -framework ApplicationServices"
      AC_DEFINE([_GIZA_HAS_OSXCOCOA],[1],[macOS native Cocoa window driver])
      HAVE_OSXCOCOA=yes
      AC_MSG_RESULT([yes])
    else
      HAVE_OSXCOCOA=no
      AC_MSG_RESULT([no (cairo not found via pkg-config)])
    fi
    ;;
  *)
    HAVE_OSXCOCOA=no
    AC_MSG_RESULT([no (not macOS)])
    ;;
esac
AC_SUBST(OSXCOCOA_CFLAGS)
AC_SUBST(OSXCOCOA_LIBS)
AM_CONDITIONAL([HAVE_OSXCOCOA],[test "x$HAVE_OSXCOCOA" = "xyes"])

# --- pages of PostScript, PDF, SVG and PNG files ---
AC_ARG_ENABLE([pgplot-pages],
    [AS_HELP_STRING([--enable-pgplot-pages],
        [use the page size, position and file names of PGPLOT unless a program calls giza_set_page_style])],
    [], [enable_pgplot_pages=no])
AS_IF([test "x$enable_pgplot_pages" != "xno"],
    [AC_DEFINE([GIZA_PGPLOT_PAGES],[1],[Use PGPLOT's page style by default])])

# --- files that a device adds to ---
# without flock two programs that add to a file at the same time can lose what one of them draws
AC_CHECK_FUNCS([flock])

# --- windows that stay open, which belong to a program of their own ---
SCREEN_LIBS=""
WINDOW_LIBS=""
AC_ARG_WITH([window-program],
    [AS_HELP_STRING([--with-window-program],
        [build giza-window, which keeps windows open after the program that draws in them has ended (needs SDL 3.2 or later)])],
    [], [with_window_program=no])
AS_IF([test "x$with_window_program" != "xno"], [
  PKG_CHECK_MODULES([SDL3], [sdl3 >= 3.2.0], [],
      [AC_MSG_ERROR([--with-window-program needs SDL 3.2 or later, which pkg-config did not find: $SDL3_PKG_ERRORS])])

  # who is at the other end of a socket
  AC_CHECK_FUNCS([getpeereid])
  AC_CHECK_DECL([SO_PEERCRED], [have_peercred=yes], [have_peercred=no],
      [[#define _GNU_SOURCE
#include <sys/socket.h>]])
  AS_IF([test "x$ac_cv_func_getpeereid$have_peercred" = "xnono"],
      [AC_MSG_ERROR([--with-window-program needs getpeereid or SO_PEERCRED, so that nobody else can draw in a window])])

  AC_CHECK_FUNCS([close_range])
  giza_save_LIBS=$LIBS
  LIBS=
  AC_SEARCH_LIBS([dladdr], [dl], [],
      [AC_MSG_ERROR([--with-window-program needs dladdr])])
  SCREEN_LIBS=$LIBS
  LIBS=
  AC_SEARCH_LIBS([pthread_create], [pthread], [],
      [AC_MSG_ERROR([--with-window-program needs pthread_create])])
  WINDOW_LIBS=$LIBS
  LIBS=$giza_save_LIBS
  case "$host_os" in
    darwin*) WINDOW_LIBS="$WINDOW_LIBS -lobjc" ;;
  esac
  AC_DEFINE([_GIZA_HAS_SCREEN],[1],[Windows of the program giza-window])
  HAVE_SCREEN=yes
], [
  HAVE_SCREEN=no
])
AC_SUBST([SCREEN_LIBS])
AC_SUBST([WINDOW_LIBS])
AM_CONDITIONAL([HAVE_SCREEN],[test "x$HAVE_SCREEN" = "xyes"])

AC_CONFIG_FILES([
 Makefile
 src/Makefile
 src/cpgplot.pc
 src/giza.pc
 src/pgplot.pc
 src/giza-version.h
 test/Makefile
 test/C/Makefile
 test/F90/Makefile
 window/Makefile
 test/window/Makefile
])
AC_MSG_NOTICE([====== Compilation flags being used ======])
AC_MSG_NOTICE([CFLAGS = $CFLAGS])
AC_MSG_NOTICE([CPPFLAGS = $CPPFLAGS])
AC_MSG_NOTICE([CAIRO_CFLAGS = $CAIRO_CFLAGS])
AC_MSG_NOTICE([CAIRO_LIBS = $CAIRO_LIBS])
AC_MSG_NOTICE([X11_CFLAGS = $X11_CFLAGS])
AC_MSG_NOTICE([X11_LIBS = $X11_LIBS])
AC_MSG_NOTICE([FT_CFLAGS = $FT_CFLAGS])
AC_MSG_NOTICE([FT_LIBS = $FT_LIBS])
AC_MSG_NOTICE([FC_CFLAGS = $FC_CFLAGS])
AC_MSG_NOTICE([FC_LIBS = $FC_LIBS])
AC_MSG_NOTICE([OSXCOCOA_CFLAGS = $OSXCOCOA_CFLAGS])
AC_MSG_NOTICE([OSXCOCOA_LIBS = $OSXCOCOA_LIBS])
AC_MSG_NOTICE([SDL3_CFLAGS = $SDL3_CFLAGS])
AC_MSG_NOTICE([SDL3_LIBS = $SDL3_LIBS])
AC_MSG_NOTICE([PKG_CONFIG_PATH = $PKG_CONFIG_PATH])
AC_MSG_NOTICE([================================])
AS_IF([test "x$FC" = "x"],
    [AC_MSG_WARN([*** NO FORTRAN COMPILER FOUND: skipping compilation of libpglot and giza Fortran module *** ])])
AC_OUTPUT
