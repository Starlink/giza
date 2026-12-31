AM_FCFLAGS = $(WERROR_CFLAGS) $(WARN_CFLAGS) -I../../src
AM_LDFLAGS = -no-install
LDADD = ../../src/libpgplot.la ../../src/libgiza.la

CLEANFILES = *.png *.pdf *.ps *.svg

# Tests that run non-interactively (file-based devices only)
auto_ftests = test-2D test-fortran test-unicode \
	test-pgpnts test-pgconb test-pgconf test-pgconl test-pgconx test-pghi2d test-pgscrl \
	test-pglen test-pgqvp test-pgcont-large test-pgcons test-pgbeg test-page-style \
	test-pgbin test-pgshls test-pgdefaults test-pgqinf test-pgwedg test-array-places \
	test-pgcurs test-pgqpos test-pgpnts-symbols test-pghist-arguments test-pgrnd test-pgfunctions \
	test-pgtbox

# Tests that need an X display
interactive_ftests = test-pgaxis

if HAVE_SCREEN
auto_ftests += test-pgwindow
endif

TESTS = $(auto_ftests)

if HAVE_SCREEN
# no test shows a window, or uses the user's window program
LOG_COMPILER = $(SHELL) $(top_srcdir)/test/run-test.sh $(abs_top_builddir)/window/giza-window
endif
check_PROGRAMS = $(auto_ftests) $(interactive_ftests)
AM_DEFAULT_SOURCE_EXT = .f90

test_array_places_LDADD = $(LDADD) $(CAIRO_LIBS)

test_output_files = giza-test.png giza-test-2D.png test-unicode-f90.png

# Custom target to check for the existence of expected output files from the Fortran tests
check-local: check-TESTS
	@echo "Checking for required png files..."
	@for i in $(test_output_files); do \
	    if [ ! -s $$i ]; then \
	        echo "ERROR: Required file $$i does not exist."; \
	        exit 1; \
	    else \
	        echo "$$i exists"; \
	    fi; \
	done
	@echo "All required png files exist."


