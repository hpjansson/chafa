AUTOMAKE_OPTIONS = subdir-objects

SUBDIRS = data

AM_CFLAGS = $(LIBCHAFA_CFLAGS) $(GLIB_CFLAGS)
LDADD = $(GLIB_LIBS) $(top_builddir)/chafa/libchafa-test.la

## --- Test driver ---

# Our custom test driver is based on Automake's, with the addition that
# it will print logs of failed tests to the console. This simplifies log
# perusal in build systems. Requires Automake 1.12+.

LOG_DRIVER = $(top_srcdir)/tests/test-driver.sh

## --- Backend tests ---

check_PROGRAMS = \
	byte-fifo-test \
	canvas-test \
	color-hash-test \
	color-test \
	file-mapping-test \
	loader-arithmetic-test \
	palette-test \
	stream-reader-test \
	term-info-test

byte_fifo_test_SOURCES = \
	byte-fifo-test.c

canvas_test_SOURCES = \
	canvas-test.c

color_hash_test_SOURCES = \
	color-hash-test.c

color_test_SOURCES = \
	color-test.c

file_mapping_test_SOURCES = \
	file-mapping-test.c \
	$(top_srcdir)/tools/chafa/chicle-file-mapping.c

loader_arithmetic_test_SOURCES = \
	loader-arithmetic-test.c \
	$(top_srcdir)/tools/chafa/chicle-util.c

palette_test_SOURCES = \
	palette-test.c

stream_reader_test_SOURCES = \
	stream-reader-test.c

term_info_test_SOURCES = \
	term-info-test.c

## --- Frontend tests ---

if WANT_TOOLS
TOOL_CHECKS = \
	chafa-tool-anim-test.sh \
	chafa-tool-bad-test.sh \
	chafa-tool-closed-test.sh \
	chafa-tool-cmode-test.sh \
	chafa-tool-format-test.sh \
	chafa-tool-grid-test.sh \
	chafa-tool-loader-test.sh \
	chafa-tool-options-test.sh \
	chafa-tool-pipe-test.sh \
	chafa-tool-retval-test.sh
else
TOOL_CHECKS =
endif

TESTS = \
	byte-fifo-test \
	canvas-test \
	color-hash-test \
	color-test \
	file-mapping-test \
	loader-arithmetic-test \
	palette-test \
	stream-reader-test \
	term-info-test \
	$(TOOL_CHECKS)

AM_TESTS_ENVIRONMENT = \
	export top_builddir=$(top_builddir) \
	export top_srcdir=$(top_srcdir) \
	;

## --- General ---

## Include $(top_builddir)/chafa to get generated chafaconfig.h.

AM_CPPFLAGS = \
	-I$(top_srcdir)/chafa \
	-I$(top_builddir)/chafa \
	-I$(top_srcdir)/tools/chafa

EXTRA_DIST = \
	$(TOOL_CHECKS) \
	loader-arithmetic-test.c \
	chafa-tool-gallery.sh \
	chafa-tool-test-common.sh \
	test-driver.sh
