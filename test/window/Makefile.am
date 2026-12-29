AM_CFLAGS = $(WERROR_CFLAGS) $(WARN_CFLAGS)
AM_CPPFLAGS = -I$(top_srcdir)/src -I$(top_builddir)/src -I$(top_srcdir)/window \
	-I$(top_srcdir)/test/C $(CAIRO_CFLAGS)
AM_LDFLAGS = -no-install -lm

CLEANFILES = *.pdf

TESTS = test-window-sheet test-window-server
check_PROGRAMS = $(TESTS)

test_window_sheet_LDADD = ../../window/libsheet.la ../../src/libcpgplot.la \
	../../src/libgiza.la $(CAIRO_LIBS)

test_window_server_CPPFLAGS = $(AM_CPPFLAGS) \
	-DWINDOW_PROGRAM='"$(abs_top_builddir)/window/giza-window"'
test_window_server_LDADD = ../../src/libgiza.la $(CAIRO_LIBS)
