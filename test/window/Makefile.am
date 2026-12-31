AM_CFLAGS = $(WERROR_CFLAGS) $(WARN_CFLAGS)
AM_CPPFLAGS = -I$(top_srcdir)/src -I$(top_builddir)/src -I$(top_srcdir)/window \
	-I$(top_srcdir)/test/C $(CAIRO_CFLAGS)
AM_LDFLAGS = -no-install -lm

CLEANFILES = *.pdf

window_tests = test-window-sheet test-window-defaults test-window-server test-window-device \
	test-window-cursor test-window-minimized test-window-session
TESTS = $(window_tests) test-window-ssh test-window-x11 test-wrapper
check_PROGRAMS = $(window_tests)
dist_check_SCRIPTS = test-window-ssh test-window-x11 test-wrapper

test_window_sheet_LDADD = ../../window/libsheet.la ../../src/libcpgplot.la \
	../../src/libgiza.la $(CAIRO_LIBS)

test_window_defaults_LDADD = ../../window/libsheet.la ../../src/libgiza.la $(CAIRO_LIBS)

test_window_server_CPPFLAGS = $(AM_CPPFLAGS) \
	-DWINDOW_PROGRAM='"$(abs_top_builddir)/window/giza-window"'
test_window_server_LDADD = ../../src/libgiza.la $(CAIRO_LIBS)

test_window_device_CPPFLAGS = $(test_window_server_CPPFLAGS) $(X11_CFLAGS)
test_window_device_LDADD = ../../src/libcpgplot.la ../../src/libgiza.la $(CAIRO_LIBS)

test_window_cursor_CPPFLAGS = $(test_window_device_CPPFLAGS)
test_window_cursor_LDADD = $(test_window_device_LDADD)

test_window_session_CPPFLAGS = $(test_window_device_CPPFLAGS)
test_window_session_LDADD = ../../window/libsheet.la $(test_window_device_LDADD)

test_window_minimized_LDADD = ../../window/libsheet.la ../../src/libgiza.la $(CAIRO_LIBS)

noinst_HEADERS = window-programs.h

# no test shows a window, or uses the user's window program
LOG_COMPILER = $(SHELL) $(top_srcdir)/test/run-test.sh $(abs_top_builddir)/window/giza-window
