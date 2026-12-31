AM_CPPFLAGS = -I$(top_srcdir)/src -I$(top_builddir)/src $(CAIRO_CFLAGS)

# what the tests share with the program
noinst_LTLIBRARIES = libsheet.la
libsheet_la_SOURCES = giza-window-sheet.c giza-window-sheet.h \
	giza-window-defaults.c giza-window-defaults.h

bin_PROGRAMS = giza-window
giza_window_SOURCES = giza-window.c giza-window-connections.c giza-window-connections.h \
	giza-window-cursor.c giza-window-cursor.h giza-window-macos.c giza-window-macos.h \
	giza-window-server.c giza-window-server.h giza-window-ssh.c giza-window-ssh.h
giza_window_CPPFLAGS = $(AM_CPPFLAGS) $(SDL3_CFLAGS)
giza_window_LDADD = libsheet.la ../src/libgiza.la $(SDL3_LIBS) $(CAIRO_LIBS) $(WINDOW_LIBS) -lm
