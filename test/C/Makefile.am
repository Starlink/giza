AM_CFLAGS = $(WERROR_CFLAGS) $(WARN_CFLAGS)
AM_CPPFLAGS = -I../../src -I../../include $(CAIRO_CFLAGS) $(X11_CFLAGS)
AM_LDFLAGS = -no-install -lm
LDADD = ../../src/libgiza.la

CPGPLOT_LDADD = ../../src/libcpgplot.la ../../src/libgiza.la

CLEANFILES = *.png *.pdf *.svg test-device-names-p.ps \
	test-device-names-c.ps test-device-names.in

clean-local:
	-rm -rf test-page-pgplot.dir test-png-pgplot.dir test-sizes-pgplot.dir \
		test-text-pgplot.dir test-print-colours.dir test-print-render.dir \
		test-ps-font.dir test-box-axes.dir test-first-text.dir \
		test-cpgvsiz.dir test-output-files.dir test-write-error.dir \
		test-equal-levels.dir test-drawing-steps.dir \
		test-line-pieces.dir test-drawing-holes.dir test-drawing-file.dir \
		test-cpgwedg.dir test-image-levels.dir test-append.dir \
		test-spare-colours.dir test-gray-text.dir test-pen-position.dir \
		test-page-panel.dir test-svg-images.dir test-invalid-arguments.dir \
		test-cpgarro.dir test-hatching.dir test-cpgpixl.dir \
		test-cpgqinf.dir test-cpghist.dir \
		test-cpghi2d-lines.dir test-small-numbers.dir test-cpgiden.dir test-star-fill.dir

if HAVE_OSXCOCOA
LDADD += ../../src/libgiza-osxcocoa-main.la
endif

# Tests that run non-interactively (file-based devices only)
auto_ctests = test-format-number test-giza-round test-glyph-fallback test-pdf test-png test-svg test-unicode test-cairo-device \
	test-cpgpnts test-cpgconb test-cpgconf test-cpgconl test-cpgconx test-cpghi2d test-cpgscrl test-pggray \
	test-page-semantics test-streamplot test-mirrored-window test-viewport-clip \
	test-qtext-extent test-cpglen test-no-window-device test-contour-lines test-cpgcons test-device-names \
	test-page-pgplot test-select-device test-png-pgplot test-sizes-pgplot test-text-pgplot \
	test-print-colours test-print-render test-ps-font test-box-axes test-cpgbin \
	test-first-text test-cpgvsiz test-output-files test-colour-limits \
	test-histogram test-axis-ends test-save-full test-save-devices \
	test-query-user test-trim test-cpgshls test-long-prefix \
	test-pgplot-defaults test-write-error test-equal-levels test-drawing-steps \
	test-line-pieces test-drawing-holes test-drawing-file test-cpgwedg \
	test-image-levels test-array-places test-append test-spare-colours \
	test-gray-text test-cpgcurs test-pen-position test-page-panel test-cpgpnts-symbols \
	test-cpghist-arguments test-svg-images test-invalid-arguments \
	test-cpgarro test-hatching test-cpgpixl test-cpgqinf \
	test-cpghist test-cpghi2d-lines test-small-numbers test-cpgiden test-star-fill

noinst_HEADERS = check.h drawn-lines.h every-step.h

# Tests that need an X display (use /xw or "?" which defaults to /xw)
interactive_ctests = test-arrow test-box test-change-page \
	test-circle test-colour-index \
	test-environment \
	test-error-bars test-giza-xw test-line-cap \
	test-line-style test-openclose test-points \
	test-qtext test-rectangle test-set-line-width \
	test-vector test-window test-contour test-render \
	test-band

if HAVE_CAIRO_XLIB
interactive_ctests += test-cairo-xw
endif

if HAVE_X11
interactive_ctests += test-XOpenDisplay
endif

# runs automatically but skips itself when no X display is available
if HAVE_CAIRO_XLIB
auto_ctests += test-xw-render-shm
endif

TESTS = $(auto_ctests)

if HAVE_SCREEN
# no test shows a window, or uses the user's window program
LOG_COMPILER = $(SHELL) $(top_srcdir)/test/run-test.sh $(abs_top_builddir)/window/giza-window
endif
check_PROGRAMS = $(auto_ctests) $(interactive_ctests)

test_svg_images_LDADD = $(CPGPLOT_LDADD)
test_append_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_small_numbers_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_cpgiden_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_star_fill_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_spare_colours_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_gray_text_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_array_places_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_box_axes_LDADD = $(CPGPLOT_LDADD)
test_cpgarro_LDADD = $(CPGPLOT_LDADD)
test_cpgbin_LDADD = $(CPGPLOT_LDADD)
test_cpgcurs_LDADD = $(CPGPLOT_LDADD)
test_cpglen_LDADD = $(CPGPLOT_LDADD)
test_cpgpixl_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_cpgpnts_LDADD = $(CPGPLOT_LDADD)
test_cpgpnts_symbols_LDADD = $(CPGPLOT_LDADD)
test_cpghist_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_cpghist_arguments_LDADD = $(CPGPLOT_LDADD)
test_cpgconb_LDADD = $(CPGPLOT_LDADD)
test_cpgconf_LDADD = $(CPGPLOT_LDADD)
test_cpgconl_LDADD = $(CPGPLOT_LDADD)
test_cpgcons_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_cpgconx_LDADD = $(CPGPLOT_LDADD)
test_cpghi2d_lines_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_cpghi2d_LDADD = $(CPGPLOT_LDADD)
test_cpgqinf_LDADD = $(CPGPLOT_LDADD)
test_cpgscrl_LDADD = $(CPGPLOT_LDADD)
test_cpgshls_LDADD = $(CPGPLOT_LDADD)
test_cpgwedg_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_device_names_LDADD = $(CPGPLOT_LDADD)
test_drawing_file_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_drawing_holes_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_drawing_steps_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_equal_levels_LDADD = $(CPGPLOT_LDADD)
test_hatching_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_image_levels_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_invalid_arguments_LDADD = $(CPGPLOT_LDADD)
test_line_pieces_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_cpgvsiz_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_first_text_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_output_files_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_colour_limits_LDADD = $(LDADD) $(CAIRO_LIBS)
test_page_panel_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_page_pgplot_LDADD = $(CPGPLOT_LDADD)
test_pen_position_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_pgplot_defaults_LDADD = $(CPGPLOT_LDADD)
test_pggray_LDADD = $(CPGPLOT_LDADD)
test_png_pgplot_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_print_colours_LDADD = $(CPGPLOT_LDADD)
test_print_render_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_ps_font_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_select_device_LDADD = $(CPGPLOT_LDADD)
test_sizes_pgplot_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_text_pgplot_LDADD = $(CPGPLOT_LDADD) $(CAIRO_LIBS)
test_write_error_LDADD = $(CPGPLOT_LDADD)

test_cairo_xw_LDADD = $(LDADD) $(CAIRO_LIBS) $(X11_LIBS)
test_cairo_device_LDADD = $(LDADD) $(CAIRO_LIBS)
test_mirrored_window_LDADD = $(LDADD) $(CAIRO_LIBS)
test_qtext_extent_LDADD = $(LDADD) $(CAIRO_LIBS)
test_viewport_clip_LDADD = $(LDADD) $(CAIRO_LIBS)
test_XOpenDisplay_LDADD = $(LDADD) $(X11_LIBS)
test_xw_render_shm_LDADD = $(LDADD) $(X11_LIBS)
